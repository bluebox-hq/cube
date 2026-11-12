using System.Net.Http.Headers;
using System.Security.Cryptography;
using System.Text;
using Azure;
using Azure.Security.KeyVault.Secrets;
using Cube.Core.Sources;
using Cube.Functions.Infrastructure;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;

namespace Cube.Functions.Sources;

/// <summary>
/// Builds per-device sources from Key Vault secrets. Secrets never leave this class. A secret stored
/// for the device at pairing wins; otherwise, for a cube paired by the install owner, the install-level
/// one from <c>scripts/deploy.sh</c> is used. Other owners' cubes never see the install-level secrets.
/// </summary>
public sealed class SourceFactory(SecretClient secrets, IHttpClientFactory httpFactory, IOptions<SourcesOptions> sources, IOptions<GitHubOptions> gitHub, IOptions<OwnerOptions> owner, ILogger<BlueboxMcpSource> blueboxLog)
{
    private GitHubAppAuth? gitHubAuth;

    public async Task<IBlueboxSource> BlueboxAsync(DeviceRecord device, CancellationToken ct)
    {
        var token = await SecretAsync(SecretNames.BlueboxToken(device.DeviceId), ct)
            ?? (MayUseInstallSecrets(device) ? await SecretAsync(SecretNames.InstallBlueboxToken, ct) : null)
            ?? throw new InvalidOperationException("no Bluebox token for this cube; pair again with a token, or run scripts/deploy.sh as the owner");
        var http = httpFactory.CreateClient("mcp");
        http.BaseAddress = sources.Value.BlueboxMcpUrl;
        http.Timeout = sources.Value.Timeout;
        http.DefaultRequestHeaders.Authorization = new AuthenticationHeaderValue("Bearer", token);
        var workspace = device.BlueboxWorkspaceId
            ?? (MayUseInstallSecrets(device) && owner.Value.BlueboxWorkspaceId.Length > 0 ? owner.Value.BlueboxWorkspaceId : null);
        if (workspace is not null)
        {
            http.DefaultRequestHeaders.Add("X-Workspace-Id", workspace);
        }

        return new BlueboxMcpSource(new McpHttpClient(http), blueboxLog);
    }

    public async Task<IGitHubSource> GitHubAsync(DeviceRecord device, CancellationToken ct)
    {
        gitHubAuth ??= new GitHubAppAuth(gitHub.Value.AppId, (await secrets.GetSecretAsync(SecretNames.GitHubAppPrivateKey, cancellationToken: ct)).Value.Value);
        var client = await gitHubAuth.ForInstallationAsync(device.GitHubInstallationId!.Value, ct);
        return new GitHubAppSource(client, device.OwnerLogin ?? string.Empty, gitHub.Value.BlueboxLogins.ToHashSet(StringComparer.OrdinalIgnoreCase));
    }

    public async Task<GitHubAppAuth> GitHubAuthAsync(CancellationToken ct) =>
        gitHubAuth ??= new GitHubAppAuth(gitHub.Value.AppId, (await secrets.GetSecretAsync(SecretNames.GitHubAppPrivateKey, cancellationToken: ct)).Value.Value);

    /// <summary>A Bluebox token exists for the whole cloud, so pairing may leave it out.</summary>
    public async Task<bool> HasInstallBlueboxTokenAsync(CancellationToken ct) =>
        await SecretAsync(SecretNames.InstallBlueboxToken, ct) is not null;

    /// <summary>
    /// The Dynatrace tier (ADR 0005). Null when neither the cube nor (for the owner's cubes) the cloud has a
    /// Dynatrace URL and platform token.
    /// </summary>
    public async Task<IDynatraceSource?> DynatraceAsync(DeviceRecord device, CancellationToken ct)
    {
        var url = await SecretAsync(SecretNames.DynatraceUrl(device.DeviceId), ct);
        var token = url is null ? null : await SecretAsync(SecretNames.DynatraceCredential(device.DeviceId), ct);
        if ((url is null || token is null) && MayUseInstallSecrets(device))
        {
            url = await SecretAsync(SecretNames.InstallDynatraceUrl, ct);
            token = url is null ? null : await SecretAsync(SecretNames.InstallDynatraceCredential, ct);
        }

        if (url is null || token is null || !Uri.TryCreate(url.Trim(), UriKind.Absolute, out var environment))
        {
            return null;
        }

        var http = httpFactory.CreateClient("dynatrace");
        http.Timeout = TimeSpan.FromSeconds(30);
        var client = new GrailQueryClient(http, environment, token.Trim());
        // Cached telemetry is shared only between readers of the same environment with the same credential.
        return new DynatraceGrailSource(client.QueryAsync, TelemetryCacheKey(environment, token.Trim()));
    }

    /// <summary>Environment host plus a fingerprint of the token: a different or rotated token never reads another's cache.</summary>
    public static string TelemetryCacheKey(Uri environment, string token) =>
        GrailQueryClient.PlatformUri(environment).Host + ":" + Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(token)))[..16];

    /// <summary>Install-level secrets belong to the account that ran the install; only its own cubes may read them.</summary>
    private bool MayUseInstallSecrets(DeviceRecord device) => owner.Value.IsOwner(device.OwnerId);

    private async Task<string?> SecretAsync(string name, CancellationToken ct)
    {
        try
        {
            var value = (await secrets.GetSecretAsync(name, cancellationToken: ct)).Value.Value;
            return string.IsNullOrWhiteSpace(value) ? null : value;
        }
        catch (RequestFailedException e) when (e.Status == 404)
        {
            return null;
        }
    }
}
