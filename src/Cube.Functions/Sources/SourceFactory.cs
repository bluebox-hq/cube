using System.Net.Http.Headers;
using Azure.Security.KeyVault.Secrets;
using Cube.Core.Sources;
using Cube.Functions.Infrastructure;
using Microsoft.Extensions.Options;

namespace Cube.Functions.Sources;

/// <summary>Builds per-device sources from Key Vault secrets. Secrets never leave this class.</summary>
public sealed class SourceFactory(SecretClient secrets, IHttpClientFactory httpFactory, IOptions<SourcesOptions> sources, IOptions<GitHubOptions> gitHub)
{
    private GitHubAppAuth? gitHubAuth;

    public async Task<IBlueboxSource> BlueboxAsync(DeviceRecord device, CancellationToken ct)
    {
        var token = (await secrets.GetSecretAsync(SecretNames.BlueboxToken(device.DeviceId), cancellationToken: ct)).Value.Value;
        var http = httpFactory.CreateClient("mcp");
        http.BaseAddress = sources.Value.BlueboxMcpUrl;
        http.Timeout = sources.Value.Timeout;
        http.DefaultRequestHeaders.Authorization = new AuthenticationHeaderValue("Bearer", token);
        if (device.BlueboxWorkspaceId is { } workspace)
        {
            http.DefaultRequestHeaders.Add("X-Workspace-Id", workspace);
        }

        return new BlueboxMcpSource(new McpHttpClient(http));
    }

    public async Task<IGitHubSource> GitHubAsync(DeviceRecord device, CancellationToken ct)
    {
        gitHubAuth ??= new GitHubAppAuth(gitHub.Value.AppId, (await secrets.GetSecretAsync(SecretNames.GitHubAppPrivateKey, cancellationToken: ct)).Value.Value);
        var client = await gitHubAuth.ForInstallationAsync(device.GitHubInstallationId!.Value, ct);
        return new GitHubAppSource(client, device.OwnerLogin ?? string.Empty, gitHub.Value.BlueboxLogins.ToHashSet(StringComparer.OrdinalIgnoreCase));
    }

    public async Task<GitHubAppAuth> GitHubAuthAsync(CancellationToken ct) =>
        gitHubAuth ??= new GitHubAppAuth(gitHub.Value.AppId, (await secrets.GetSecretAsync(SecretNames.GitHubAppPrivateKey, cancellationToken: ct)).Value.Value);

    /// <summary>Dynatrace tier: not implemented yet (ADR 0005, verify scopes first). Returns null = not connected.</summary>
    public static Task<IDynatraceSource?> DynatraceAsync(DeviceRecord device, CancellationToken ct)
    {
        _ = device;
        _ = ct;
        return Task.FromResult<IDynatraceSource?>(null);
    }
}
