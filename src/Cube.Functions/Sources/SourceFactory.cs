using System.Net.Http.Headers;
using Azure;
using Azure.Security.KeyVault.Secrets;
using Cube.Core.Sources;
using Cube.Functions.Infrastructure;
using Microsoft.Extensions.Options;

namespace Cube.Functions.Sources;

/// <summary>
/// Builds per-device sources from Key Vault secrets. Secrets never leave this class. A secret stored
/// for the device at pairing wins; otherwise the install-level one from <c>scripts/deploy.sh</c> is used.
/// </summary>
public sealed class SourceFactory(SecretClient secrets, IHttpClientFactory httpFactory, IOptions<SourcesOptions> sources, IOptions<GitHubOptions> gitHub, IOptions<OwnerOptions> owner)
{
    private GitHubAppAuth? gitHubAuth;

    public async Task<IBlueboxSource> BlueboxAsync(DeviceRecord device, CancellationToken ct)
    {
        var token = await SecretAsync(SecretNames.BlueboxToken(device.DeviceId), ct)
            ?? await SecretAsync(SecretNames.InstallBlueboxToken, ct)
            ?? throw new InvalidOperationException("no Bluebox token for this cube or this cloud; run scripts/deploy.sh or pair again");
        var http = httpFactory.CreateClient("mcp");
        http.BaseAddress = sources.Value.BlueboxMcpUrl;
        http.Timeout = sources.Value.Timeout;
        http.DefaultRequestHeaders.Authorization = new AuthenticationHeaderValue("Bearer", token);
        var workspace = device.BlueboxWorkspaceId ?? (owner.Value.BlueboxWorkspaceId.Length > 0 ? owner.Value.BlueboxWorkspaceId : null);
        if (workspace is not null)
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

    /// <summary>A Bluebox token exists for the whole cloud, so pairing may leave it out.</summary>
    public async Task<bool> HasInstallBlueboxTokenAsync(CancellationToken ct) =>
        await SecretAsync(SecretNames.InstallBlueboxToken, ct) is not null;

    /// <summary>The Dynatrace tier (ADR 0005). Null when neither the cube nor the cloud has a Dynatrace URL and platform token.</summary>
    public async Task<IDynatraceSource?> DynatraceAsync(DeviceRecord device, CancellationToken ct)
    {
        var url = await SecretAsync(SecretNames.DynatraceUrl(device.DeviceId), ct);
        var token = url is null ? null : await SecretAsync(SecretNames.DynatraceCredential(device.DeviceId), ct);
        if (url is null || token is null)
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
        return new DynatraceGrailSource(client.QueryAsync, GrailQueryClient.PlatformUri(environment).Host);
    }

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
