using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Azure.Security.KeyVault.Secrets;
using Cube.Functions.Infrastructure;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.Mvc;
using Microsoft.Azure.Functions.Worker;
using Microsoft.Extensions.Logging;

namespace Cube.Functions.Functions;

/// <summary>GitHub App webhook: verify the HMAC first, then refresh every cube on that installation.</summary>
public sealed class GitHubWebhook(SecretClient secrets, DeviceStore store, Refresh refresh, ILogger<GitHubWebhook> log)
{
    private static readonly HashSet<string> Interesting = ["issues", "pull_request", "pull_request_review", "check_suite", "workflow_run", "push"];

    [Function(nameof(GitHubWebhook))]
    public async Task<IActionResult> Run([HttpTrigger(AuthorizationLevel.Anonymous, "post", Route = "webhooks/github")] HttpRequest request, CancellationToken ct)
    {
        using var reader = new StreamReader(request.Body);
        var body = await reader.ReadToEndAsync(ct);
        var secret = (await secrets.GetSecretAsync(SecretNames.GitHubWebhookSecret, cancellationToken: ct)).Value.Value;
        if (!VerifySignature(secret, body, request.Headers["X-Hub-Signature-256"]))
        {
            return new UnauthorizedResult();
        }

        var eventName = request.Headers["X-GitHub-Event"].ToString();
        if (!Interesting.Contains(eventName))
        {
            return new OkObjectResult(new { ignored = eventName });
        }

        using var doc = JsonDocument.Parse(body);
        if (!doc.RootElement.TryGetProperty("installation", out var installation) || !installation.TryGetProperty("id", out var idElement))
        {
            return new OkObjectResult(new { ignored = "no installation" });
        }

        var devices = await store.ListByInstallationAsync(idElement.GetInt64(), ct);
        foreach (var device in devices)
        {
            try
            {
                await refresh.RunAsync(device, gitHubEvent: true, ct);
            }
            catch (Exception e) when (!(e is OperationCanceledException && ct.IsCancellationRequested))
            {
                log.LogError(e, "Refresh after {Event} failed for {DeviceId}", eventName, device.DeviceId);
            }
        }

        log.LogInformation("{Event} → refreshed {Count} cube(s)", eventName, devices.Count);
        return new OkObjectResult(new { refreshed = devices.Count });
    }

    public static bool VerifySignature(string secret, string body, string? header)
    {
        if (header is null || !header.StartsWith("sha256=", StringComparison.Ordinal))
        {
            return false;
        }

        var expected = HMACSHA256.HashData(Encoding.UTF8.GetBytes(secret), Encoding.UTF8.GetBytes(body));
        Span<byte> actual = stackalloc byte[32];
        return Convert.FromHexString(header.AsSpan(7)).AsSpan().TryCopyTo(actual)
            && CryptographicOperations.FixedTimeEquals(expected, actual);
    }
}
