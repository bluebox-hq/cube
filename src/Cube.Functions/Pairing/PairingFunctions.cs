using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Azure.Security.KeyVault.Secrets;
using Cube.Functions.Functions;
using Cube.Functions.Infrastructure;
using Cube.Functions.Sources;
using Microsoft.AspNetCore.Http;
using Microsoft.Azure.Devices;
using Microsoft.Azure.Devices.Common.Exceptions;
using Microsoft.AspNetCore.Mvc;
using Microsoft.Azure.Functions.Worker;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;

namespace Cube.Functions.Pairing;

/// <summary>
/// Pairing (ADR 0002, screens "Step 2/3"). The device never sees a token:
/// 1. A freshly provisioned cube reports in; the cloud puts a one-time code in its twin and the cube shows it.
/// 2. On the phone, the owner signs in (App Service authentication, Entra ID) and posts the code,
///    and, unless they are the install owner (then the install-time defaults apply), the GitHub App
///    installation id, the Bluebox access token and workspace. Secrets go to Key Vault.
/// 3. The cube's first state is written and the code is cleared.
/// </summary>
public sealed class PairingFunctions(DeviceStore store, TwinWriter twin, SecretClient secrets, SourceFactory sources, Refresh refresh, RegistryManager registry, IOptions<PairingOptions> options, IOptions<OwnerOptions> owner, ILogger<PairingFunctions> log)
{
    private static readonly JsonSerializerOptions Json = new(JsonSerializerDefaults.Web);

    /// <summary>Called by the cube after DPS provisioning (anonymous; the cube proves itself by owning the device id in IoT Hub).</summary>
    [Function("PairingStart")]
    public async Task<IActionResult> Start([HttpTrigger(AuthorizationLevel.Function, "post", Route = "pair/start/{deviceId}")] HttpRequest request, string deviceId, CancellationToken ct)
    {
        await store.EnsureCreatedAsync(ct);
        var device = await store.GetAsync(deviceId, ct) ?? new DeviceRecord { RowKey = deviceId };
        if (device.IsPaired)
        {
            return new ConflictObjectResult(new { error = "already paired; hold BOOT for 5 s to reset" });
        }

        device.PairingCode = NewCode();
        device.PairingCodeExpiresAt = DateTimeOffset.UtcNow + options.Value.CodeLifetime;
        await store.UpsertAsync(device, ct);
        await twin.WritePairingAsync(deviceId, device.PairingCode, device.PairingCodeExpiresAt, ct);
        return new OkObjectResult(new { code = device.PairingCode, expiresAt = device.PairingCodeExpiresAt });
    }

    /// <summary>Called from the pairing page on the phone, behind App Service authentication.</summary>
    [Function("PairingClaim")]
    public async Task<IActionResult> Claim([HttpTrigger(AuthorizationLevel.Anonymous, "post", Route = "pair/claim")] HttpRequest request, CancellationToken ct)
    {
        var principal = ClientPrincipal.From(request);
        if (principal is null || (options.Value.TenantId.Length > 0 && !string.Equals(principal.TenantId, options.Value.TenantId, StringComparison.OrdinalIgnoreCase)))
        {
            return new UnauthorizedResult();
        }

        ClaimRequest? claim;
        try
        {
            claim = await JsonSerializer.DeserializeAsync<ClaimRequest>(request.Body, Json, ct);
        }
        catch (JsonException)
        {
            // An empty body, broken JSON or text in a number field (the App ID pasted as the installation id).
            return new BadRequestObjectResult(new { error = "The request was not valid JSON. The installation id must be a number; reload the page and try again." });
        }

        if (claim is null || string.IsNullOrWhiteSpace(claim.Code))
        {
            return new BadRequestObjectResult(new { error = "Fill in the code from the cube." });
        }

        // The install-time defaults from scripts/deploy.sh (installation, login, workspace, and the install-level
        // Bluebox and Dynatrace secrets) are the install owner's. Only that account may pair with them; anyone
        // else in the tenant supplies their own installation and token and never touches the owner's data.
        var isOwner = owner.Value.IsOwner(principal.ObjectId);
        var defaults = isOwner ? owner.Value : new OwnerOptions();
        var installationId = claim.GitHubInstallationId is > 0 ? claim.GitHubInstallationId.Value : defaults.GitHubInstallationId;
        try
        {
            return await ClaimAsync(principal, claim, isOwner, defaults, installationId, ct);
        }
        catch (Exception e) when (!(e is OperationCanceledException && ct.IsCancellationRequested))
        {
            // Only the caller going away is a real cancellation; an HttpClient timeout also surfaces as
            // TaskCanceledException and deserves an answer.
            // The page shows one sentence the owner can act on; the exception itself goes to the log only.
            var (status, message) = PairingErrors.Describe(e, installationId);
            log.LogError(e, "Pairing claim failed with {Status}: {Reason}", status, message);
            return new ObjectResult(new { error = message }) { StatusCode = status };
        }
    }

    private async Task<IActionResult> ClaimAsync(ClientPrincipal principal, ClaimRequest claim, bool isOwner, OwnerOptions defaults, long installationId, CancellationToken ct)
    {
        var login = !string.IsNullOrWhiteSpace(claim.GitHubLogin) ? claim.GitHubLogin.Trim() : defaults.GitHubLogin;
        var hasToken = !string.IsNullOrWhiteSpace(claim.BlueboxToken);
        var why = isOwner ? "this cloud has no defaults" : "the cloud's defaults belong to the account that installed it";
        if (installationId <= 0 || login.Length == 0)
        {
            return new BadRequestObjectResult(new { error = $"gitHubInstallationId and gitHubLogin are required ({why})" });
        }

        if (!hasToken && !(isOwner && await sources.HasInstallBlueboxTokenAsync(ct)))
        {
            return new BadRequestObjectResult(new { error = $"blueboxToken is required ({why})" });
        }

        var device = await store.FindByPairingCodeAsync(claim.Code.Trim().ToUpperInvariant(), ct);
        if (device is null || device.PairingCodeExpiresAt < DateTimeOffset.UtcNow)
        {
            return new NotFoundObjectResult(new { error = "That code is not known or has expired. Use the code the cube shows now; it changes every ten minutes." });
        }

        // Verify the GitHub installation belongs to the signed-in user's login before trusting it.
        var auth = await sources.GitHubAuthAsync(ct);
        var gh = await auth.ForInstallationAsync(installationId, ct);
        var repos = await gh.GitHubApps.Installation.GetAllRepositoriesForCurrent();
        if (repos.TotalCount == 0)
        {
            return new BadRequestObjectResult(new { error = "The GitHub App has no repositories on that installation. Give it at least one repository on github.com/settings/installations, then pair again." });
        }

        if (device.PendingKeyHash is not null)
        {
            // Self-registered cube (DeviceHello): create or re-key it in IoT Hub with the key it generated.
            var key = (await secrets.GetSecretAsync(SecretNames.PendingDeviceKey(device.DeviceId), cancellationToken: ct)).Value.Value;
            var identity = new Device(device.DeviceId)
            {
                Authentication = new AuthenticationMechanism { SymmetricKey = new SymmetricKey { PrimaryKey = key, SecondaryKey = key } },
            };
            try
            {
                await registry.AddDeviceAsync(identity, ct);
            }
            catch (DeviceAlreadyExistsException)
            {
                await registry.UpdateDeviceAsync(identity, forceUpdate: true, ct);
            }

            device.HubRegistered = true;
            device.KeyHash = device.PendingKeyHash;
            device.PendingKeyHash = null;
            await store.UpsertAsync(device, ct);
            await secrets.StartDeleteSecretAsync(SecretNames.PendingDeviceKey(device.DeviceId), ct);
        }

        // A cube that changes hands must not carry the previous owner's per-device credentials
        // into the new owner's claim. Overrides supplied now are written below; the rest go.
        // Secrets that are about to be overwritten are not deleted first: Key Vault would still be
        // deleting them when they are written again a moment later, and refuse the write.
        var hasDynatrace = !string.IsNullOrWhiteSpace(claim.DynatraceUrl) && !string.IsNullOrWhiteSpace(claim.DynatraceCredential);
        var newOwner = device.OwnerId is not null && !string.Equals(device.OwnerId, principal.ObjectId, StringComparison.OrdinalIgnoreCase);
        if (newOwner)
        {
            if (!hasToken)
            {
                await ForgetSecretAsync(SecretNames.BlueboxToken(device.DeviceId), ct);
            }

            if (!hasDynatrace)
            {
                await ForgetSecretAsync(SecretNames.DynatraceUrl(device.DeviceId), ct);
                await ForgetSecretAsync(SecretNames.DynatraceCredential(device.DeviceId), ct);
            }

            device.DynatraceConnected = false;
            log.LogInformation("Device {DeviceId} changes owner; previous per-device credentials removed", device.DeviceId);
        }

        // A per-cube token overrides the cloud's; without one the cube uses the install-level secret.
        if (hasToken)
        {
            await VaultSecrets.SetAsync(secrets, SecretNames.BlueboxToken(device.DeviceId), claim.BlueboxToken!.Trim(), ct);
        }

        if (hasDynatrace)
        {
            await VaultSecrets.SetAsync(secrets, SecretNames.DynatraceUrl(device.DeviceId), claim.DynatraceUrl!.Trim(), ct);
            await VaultSecrets.SetAsync(secrets, SecretNames.DynatraceCredential(device.DeviceId), claim.DynatraceCredential!.Trim(), ct);
            device.DynatraceConnected = true;
        }

        device.OwnerId = principal.ObjectId;
        device.OwnerLogin = login;
        device.GitHubInstallationId = installationId;
        device.BlueboxWorkspaceId = Blank(claim.BlueboxWorkspaceId) ?? Blank(defaults.BlueboxWorkspaceId);
        device.BlueboxWorkspaceName = Blank(claim.BlueboxWorkspaceName) ?? Blank(defaults.BlueboxWorkspaceName);
        device.PairingCode = null;
        device.PairingCodeExpiresAt = null;
        device.AwaySince = DateTimeOffset.UtcNow;
        await store.UpsertAsync(device, ct);
        await twin.WritePairingAsync(device.DeviceId, null, null, ct);
        log.LogInformation("Paired {DeviceId} to {Owner}", device.DeviceId, device.OwnerLogin);

        // The cube is paired from here on. A first refresh that fails is retried by the poll timer
        // every minute, so it must not turn a finished pairing into an error page.
        string? warning = null;
        try
        {
            await refresh.RunAsync(device, ct);
        }
        catch (Exception e) when (!(e is OperationCanceledException && ct.IsCancellationRequested))
        {
            log.LogWarning(e, "First refresh after pairing failed for {DeviceId}", device.DeviceId);
            warning = "The first data refresh failed; the cloud tries again every minute.";
        }

        return new OkObjectResult(new { deviceId = device.DeviceId, dynatrace = device.DynatraceConnected, warning });
    }

    /// <summary>
    /// What this cloud already knows for the signed-in user, so the pairing page can mark fields optional.
    /// Only the install owner has defaults; everyone else gets none. No secret values.
    /// </summary>
    [Function("PairingDefaults")]
    public async Task<IActionResult> Defaults([HttpTrigger(AuthorizationLevel.Anonymous, "get", Route = "pair/defaults")] HttpRequest request, CancellationToken ct)
    {
        var principal = ClientPrincipal.From(request);
        if (principal is null || (options.Value.TenantId.Length > 0 && !string.Equals(principal.TenantId, options.Value.TenantId, StringComparison.OrdinalIgnoreCase)))
        {
            return new UnauthorizedResult();
        }

        var o = owner.Value;
        var isOwner = o.IsOwner(principal.ObjectId);
        return new OkObjectResult(new
        {
            blueboxToken = isOwner && await sources.HasInstallBlueboxTokenAsync(ct),
            gitHub = isOwner && o.HasGitHub,
            gitHubLogin = isOwner && o.HasGitHub ? o.GitHubLogin : null,
            workspaceName = isOwner ? Blank(o.BlueboxWorkspaceName) : null,
        });
    }

    private static string? Blank(string? value) => string.IsNullOrWhiteSpace(value) ? null : value.Trim();

    /// <summary>Deletes a per-device secret if it exists; a missing one is fine.</summary>
    private async Task ForgetSecretAsync(string name, CancellationToken ct)
    {
        try
        {
            await secrets.StartDeleteSecretAsync(name, ct);
        }
        catch (Azure.RequestFailedException e) when (e.Status == 404)
        {
        }
    }

    /// <summary>6 characters from an unambiguous alphabet, shown as XXX-XXX on the cube.</summary>
    public static string NewCode()
    {
        const string alphabet = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";
        var bytes = RandomNumberGenerator.GetBytes(6);
        var sb = new StringBuilder(7);
        for (var i = 0; i < 6; i++)
        {
            if (i == 3)
            {
                sb.Append('-');
            }

            sb.Append(alphabet[bytes[i] % alphabet.Length]);
        }

        return sb.ToString();
    }

    /// <summary>Only <c>Code</c> is required when the cloud was installed with defaults (scripts/deploy.sh).</summary>
    public sealed record ClaimRequest(
        string Code,
        string? BlueboxToken,
        string? BlueboxWorkspaceId,
        string? BlueboxWorkspaceName,
        long? GitHubInstallationId,
        string? GitHubLogin,
        string? DynatraceUrl,
        string? DynatraceCredential);
}
