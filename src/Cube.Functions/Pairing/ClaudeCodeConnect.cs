using Cube.Functions.Infrastructure;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.Mvc;
using Microsoft.Azure.Functions.Worker;
using Microsoft.Extensions.Options;

namespace Cube.Functions.Pairing;

/// <summary>
/// "Connect Claude Code" on the pairing page (ADR 0007), behind App Service authentication: create (or replace)
/// the signed-in owner's hook token, see whether one exists, revoke it. The token is shown once; only its SHA-256
/// is stored. Changing requests need the <c>X-Cube-Request</c> header, which a cross-site form cannot send.
/// </summary>
public sealed class ClaudeCodeConnect(AgentStore agents, IOptions<PairingOptions> options)
{
    public const string RequestHeader = "X-Cube-Request";

    [Function("ClaudeCodeConnect")]
    public async Task<IActionResult> Run([HttpTrigger(AuthorizationLevel.Anonymous, "get", "post", "delete", Route = "agents/claude-code/token")] HttpRequest request, CancellationToken ct)
    {
        var principal = ClientPrincipal.From(request);
        if (principal is null || (options.Value.TenantId.Length > 0 && !string.Equals(principal.TenantId, options.Value.TenantId, StringComparison.OrdinalIgnoreCase)))
        {
            return new UnauthorizedResult();
        }

        await agents.EnsureCreatedAsync(ct);
        if (HttpMethods.IsGet(request.Method))
        {
            var tokens = await agents.ListTokensAsync(principal.ObjectId, ct);
            return new OkObjectResult(new
            {
                connected = tokens.Count > 0,
                createdAt = tokens.Count > 0 ? tokens.Max(t => t.CreatedAt) : (DateTimeOffset?)null,
                lastEventAt = tokens.Max(t => t.LastUsedAt),
            });
        }

        if (request.Headers[RequestHeader].ToString() != "1")
        {
            return new BadRequestObjectResult(new { error = $"missing {RequestHeader} header" });
        }

        if (HttpMethods.IsDelete(request.Method))
        {
            await agents.RevokeAsync(principal.ObjectId, ct);
            return new OkObjectResult(new { connected = false });
        }

        var token = await agents.CreateTokenAsync(principal.ObjectId, DateTimeOffset.UtcNow, ct);
        // The Functions front end serves HTTPS only; the scheme the worker sees may be plain HTTP.
        var url = $"https://{request.Host}/api/agents/claude-code/events";
        return new OkObjectResult(new { connected = true, token, url });
    }
}
