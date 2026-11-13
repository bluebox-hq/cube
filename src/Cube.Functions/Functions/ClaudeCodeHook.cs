using System.Text.Json;
using Cube.Core.Projection;
using Cube.Core.State;
using Cube.Core.Voice;
using Cube.Functions.Infrastructure;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.Mvc;
using Microsoft.Azure.Functions.Worker;
using Microsoft.Extensions.Logging;

namespace Cube.Functions.Functions;

/// <summary>
/// Claude Code hook events (ADR 0007), sent by docs/hooks/cube-hook.sh or .ps1. Authenticated with the owner's
/// hook token (not App Service authentication; this route is excluded from it). Accepts only the fields the
/// script sends, so a hook that forwards Claude Code's whole payload (commands, tool input) is refused, not stored.
/// With the owner's opt-in the script also sends a title, the last prompt and the last answer (ADR 0023); they are
/// shortened and redacted here and kept only for the voice briefing.
/// </summary>
public sealed class ClaudeCodeHook(AgentStore agents, DeviceStore devices, Refresh refresh, ILogger<ClaudeCodeHook> log)
{
    public const int MaxBody = 8192;

    private static readonly HashSet<string> Fields = ["event", "session", "project", "tool", "notification", "kind", "at", "title", "prompt", "answer"];

    [Function(nameof(ClaudeCodeHook))]
    public async Task<IActionResult> Run([HttpTrigger(AuthorizationLevel.Anonymous, "post", Route = "agents/claude-code/events")] HttpRequest request, CancellationToken ct)
    {
        var header = request.Headers.Authorization.ToString();
        var token = header.StartsWith("Bearer ", StringComparison.Ordinal) ? header[7..].Trim() : null;
        var record = token is null ? null : await agents.FindOwnerAsync(token, ct);
        if (record is null)
        {
            return new UnauthorizedResult();
        }

        var buffer = new char[MaxBody + 1];
        using var reader = new StreamReader(request.Body);
        var read = await reader.ReadBlockAsync(buffer.AsMemory(), ct);
        if (read > MaxBody)
        {
            return new ObjectResult(new { error = "too large" }) { StatusCode = StatusCodes.Status413PayloadTooLarge };
        }

        var (hook, error) = Parse(new string(buffer, 0, read));
        if (hook is null)
        {
            return new BadRequestObjectResult(new { error });
        }

        var now = DateTimeOffset.UtcNow;
        var ownerId = record.RowKey;
        var id = AgentStore.SessionId(ownerId, hook.Session);
        var applied = await agents.ApplyAsync(ownerId, id, hook.EventAt, current => ClaudeCodeEvents.Apply(current, id, hook.Project, hook.Event, now), ct);
        await agents.TouchOwnerAsync(ownerId, now, ct);
        if (applied is not var (current, next))
        {
            // Overtaken by a later event of the same session.
            return new AcceptedResult();
        }

        // Twin writes are debounced to the poll timer (IoT Hub counts every patch), except when a session starts
        // or stops waiting for the owner, or fails: that is what wakes the cube.
        if (Urgent(current?.State) != Urgent(next?.State))
        {
            foreach (var device in (await devices.ListPairedAsync(ct)).Where(d => d.OwnerId == ownerId))
            {
                try
                {
                    await refresh.ReprojectAgentsAsync(device, ct);
                }
                catch (Exception e) when (!(e is OperationCanceledException && ct.IsCancellationRequested))
                {
                    log.LogError(e, "Twin write after a Claude Code event failed for {DeviceId}", device.DeviceId);
                }
            }
        }

        return new AcceptedResult();
    }

    /// <summary>What the cube treats differently: waiting for the owner, failed, anything else.</summary>
    public static int Urgent(AgentState? state) => state switch
    {
        { } s when s.NeedsOwner() => 2,
        AgentState.Failed => 1,
        _ => 0,
    };

    /// <param name="EventAt">When the hook fired on the laptop, ms since the epoch; 0 when not sent.</param>
    public sealed record HookRequest(string Session, string Project, ClaudeCodeEvent Event, long EventAt = 0);

    /// <summary>
    /// The body the hook script sends: <c>{"event","session","project","tool"?,"notification"?,"kind"?,"at"?}</c>,
    /// plus <c>"title"?,"prompt"?,"answer"?</c> (ADR 0023), strings only (<c>at</c>: milliseconds since the epoch when
    /// the hook fired, for ordering). Any other field is an error.
    /// </summary>
    public static (HookRequest? Request, string? Error) Parse(string body)
    {
        JsonDocument doc;
        try
        {
            doc = JsonDocument.Parse(body);
        }
        catch (JsonException)
        {
            return (null, "not JSON");
        }

        using (doc)
        {
            if (doc.RootElement.ValueKind != JsonValueKind.Object)
            {
                return (null, "not an object");
            }

            var values = new Dictionary<string, string>(StringComparer.Ordinal);
            foreach (var property in doc.RootElement.EnumerateObject())
            {
                if (!Fields.Contains(property.Name))
                {
                    return (null, $"field '{Short(property.Name)}' is not accepted; use the hook script from docs/hooks");
                }

                if (property.Value.ValueKind == JsonValueKind.Null)
                {
                    continue;
                }

                if (property.Value.ValueKind != JsonValueKind.String)
                {
                    return (null, $"field '{property.Name}' must be a string");
                }

                values[property.Name] = property.Value.GetString()!;
            }

            if (!values.TryGetValue("event", out var name) || !ClaudeCodeEvents.Known.Contains(name))
            {
                return (null, "unknown event");
            }

            if (!values.TryGetValue("session", out var session) || session.Length is 0 or > 128)
            {
                return (null, "session is required");
            }

            long at = 0;
            if (values.TryGetValue("at", out var atText) && !(long.TryParse(atText, System.Globalization.NumberStyles.None, System.Globalization.CultureInfo.InvariantCulture, out at) && at > 0))
            {
                return (null, "at must be milliseconds since the epoch");
            }

            var project = ClaudeCodeEvents.Clean(values.GetValueOrDefault("project")) ?? "claude";
            return (new HookRequest(session, project, new ClaudeCodeEvent(
                name,
                ClaudeCodeEvents.Clean(values.GetValueOrDefault("tool")),
                ClaudeCodeEvents.Clean(values.GetValueOrDefault("notification")),
                ClaudeCodeEvents.Clean(values.GetValueOrDefault("kind")),
                VoiceBriefing.Excerpt(values.GetValueOrDefault("title"), ClaudeCodeEvents.MaxTitle),
                VoiceBriefing.Excerpt(values.GetValueOrDefault("prompt"), ClaudeCodeEvents.MaxPrompt),
                VoiceBriefing.Excerpt(values.GetValueOrDefault("answer"), ClaudeCodeEvents.MaxAnswer)), at), null);
        }
    }

    private static string Short(string s) => s.Length > 24 ? s[..24] : s;
}
