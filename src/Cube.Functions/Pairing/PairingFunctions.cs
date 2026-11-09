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
///    the GitHub App installation id, the Bluebox access token and workspace. Secrets go to Key Vault.
/// 3. The cube's first state is written and the code is cleared.
/// </summary>
public sealed class PairingFunctions(DeviceStore store, TwinWriter twin, SecretClient secrets, SourceFactory sources, Refresh refresh, RegistryManager registry, IOptions<PairingOptions> options, ILogger<PairingFunctions> log)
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

        if (claim is null || string.IsNullOrWhiteSpace(claim.Code) || string.IsNullOrWhiteSpace(claim.BlueboxToken) || string.IsNullOrWhiteSpace(claim.GitHubLogin) || claim.GitHubInstallationId <= 0)
        {
            return new BadRequestObjectResult(new { error = "Fill in the code from the cube, the Bluebox access token, your GitHub login and the GitHub App installation id." });
        }

        try
        {
            return await ClaimAsync(principal, claim, ct);
        }
        catch (Exception e) when (!(e is OperationCanceledException && ct.IsCancellationRequested))
        {
            // Only the caller going away is a real cancellation; an HttpClient timeout also surfaces as
            // TaskCanceledException and deserves an answer.
            // The page shows one sentence the owner can act on; the exception itself goes to the log only.
            var (status, message) = PairingErrors.Describe(e, claim.GitHubInstallationId);
            log.LogError(e, "Pairing claim failed with {Status}: {Reason}", status, message);
            return new ObjectResult(new { error = message }) { StatusCode = status };
        }
    }

    private async Task<IActionResult> ClaimAsync(ClientPrincipal principal, ClaimRequest claim, CancellationToken ct)
    {
        var device = await store.FindByPairingCodeAsync(claim.Code.Trim().ToUpperInvariant(), ct);
        if (device is null || device.PairingCodeExpiresAt < DateTimeOffset.UtcNow)
        {
            return new NotFoundObjectResult(new { error = "That code is not known or has expired. Use the code the cube shows now; it changes every ten minutes." });
        }

        // Verify the GitHub installation belongs to the signed-in user's login before trusting it.
        var auth = await sources.GitHubAuthAsync(ct);
        var gh = await auth.ForInstallationAsync(claim.GitHubInstallationId, ct);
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

        await secrets.SetSecretAsync(SecretNames.BlueboxToken(device.DeviceId), claim.BlueboxToken.Trim(), ct);
        if (!string.IsNullOrWhiteSpace(claim.DynatraceUrl) && !string.IsNullOrWhiteSpace(claim.DynatraceCredential))
        {
            await secrets.SetSecretAsync(SecretNames.DynatraceUrl(device.DeviceId), claim.DynatraceUrl.Trim(), ct);
            await secrets.SetSecretAsync(SecretNames.DynatraceCredential(device.DeviceId), claim.DynatraceCredential.Trim(), ct);
            device.DynatraceConnected = true;
        }

        device.OwnerId = principal.ObjectId;
        device.OwnerLogin = claim.GitHubLogin.Trim();
        device.GitHubInstallationId = claim.GitHubInstallationId;
        device.BlueboxWorkspaceId = claim.BlueboxWorkspaceId;
        device.BlueboxWorkspaceName = claim.BlueboxWorkspaceName;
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

    public sealed record ClaimRequest(
        string Code,
        string BlueboxToken,
        string? BlueboxWorkspaceId,
        string? BlueboxWorkspaceName,
        long GitHubInstallationId,
        string GitHubLogin,
        string? DynatraceUrl,
        string? DynatraceCredential);
}
