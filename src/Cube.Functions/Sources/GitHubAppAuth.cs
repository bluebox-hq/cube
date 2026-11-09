using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Octokit;

namespace Cube.Functions.Sources;

/// <summary>GitHub App authentication: app JWT (RS256, 9 min) → installation token (cached until shortly before expiry).</summary>
public sealed class GitHubAppAuth(string appId, string privateKeyPem) : IDisposable
{
    private readonly Dictionary<long, (string Token, DateTimeOffset ExpiresAt)> cache = [];
    private readonly SemaphoreSlim gate = new(1, 1);

    public string CreateAppJwt(DateTimeOffset now)
    {
        if (string.IsNullOrWhiteSpace(appId))
        {
            throw new GitHubAppNotConfiguredException();
        }

        using var rsa = RSA.Create();
        rsa.ImportFromPem(privateKeyPem);
        var header = Base64Url(JsonSerializer.SerializeToUtf8Bytes(new { alg = "RS256", typ = "JWT" }));
        var payload = Base64Url(JsonSerializer.SerializeToUtf8Bytes(new { iat = now.AddSeconds(-30).ToUnixTimeSeconds(), exp = now.AddMinutes(9).ToUnixTimeSeconds(), iss = appId }));
        var signature = Base64Url(rsa.SignData(Encoding.ASCII.GetBytes($"{header}.{payload}"), HashAlgorithmName.SHA256, RSASignaturePadding.Pkcs1));
        return $"{header}.{payload}.{signature}";
    }

    public async Task<GitHubClient> ForInstallationAsync(long installationId, CancellationToken ct) =>
        new(new ProductHeaderValue("bluebox-cube")) { Credentials = new Credentials(await InstallationTokenAsync(installationId, ct)) };

    /// <summary>The raw installation token, for REST calls Octokit cannot stream (release assets).</summary>
    public async Task<string> InstallationTokenAsync(long installationId, CancellationToken ct)
    {
        (string Token, DateTimeOffset ExpiresAt) entry;
        await gate.WaitAsync(ct);
        try
        {
            if (!cache.TryGetValue(installationId, out entry) || entry.ExpiresAt <= DateTimeOffset.UtcNow.AddMinutes(5))
            {
                var app = new GitHubClient(new ProductHeaderValue("bluebox-cube")) { Credentials = new Credentials(CreateAppJwt(DateTimeOffset.UtcNow), AuthenticationType.Bearer) };
                var token = await app.GitHubApps.CreateInstallationToken(installationId);
                entry = (token.Token, token.ExpiresAt);
                cache[installationId] = entry;
            }
        }
        finally
        {
            gate.Release();
        }

        return entry.Token;
    }

    public void Dispose() => gate.Dispose();

    private static string Base64Url(byte[] bytes) => Convert.ToBase64String(bytes).TrimEnd('=').Replace('+', '-').Replace('/', '_');
}

/// <summary>GitHub__AppId is empty: GitHub would only answer "Bad credentials", which says nothing about the cause.</summary>
public sealed class GitHubAppNotConfiguredException() : InvalidOperationException("GitHub__AppId is not set.");
