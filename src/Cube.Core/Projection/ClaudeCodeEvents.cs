using System.Text;
using Cube.Core.Sources;
using Cube.Core.State;

namespace Cube.Core.Projection;

/// <summary>
/// One Claude Code hook event as the hook script sends it (docs/hooks): the event name and, depending
/// on the event, a tool name, a notification type or a kind (SessionStart source, StopFailure error
/// type). Nothing else is accepted.
/// </summary>
public sealed record ClaudeCodeEvent(string Event, string? Tool = null, string? Notification = null, string? Kind = null);

/// <summary>
/// Hook event → session state (ADR 0007). Event and notification names are the ones in the Claude Code
/// hooks reference (https://code.claude.com/docs/en/hooks). Pure; every rule is tested.
/// </summary>
public static class ClaudeCodeEvents
{
    public const int MaxText = 40;

    /// <summary>The tool Claude Code uses to ask the user a multiple-choice question.</summary>
    public const string AskUserQuestionTool = "AskUserQuestion";

    /// <summary>The events the hook script subscribes to; anything else is rejected by the endpoint.</summary>
    public static readonly IReadOnlySet<string> Known = new HashSet<string>(StringComparer.Ordinal)
    {
        "SessionStart", "UserPromptSubmit", "PreToolUse", "PermissionRequest", "PermissionDenied", "PostToolUse",
        "PostToolUseFailure", "Notification", "Elicitation", "SubagentStop", "Stop", "StopFailure", "SessionEnd",
    };

    public enum Outcome
    {
        /// <summary>Store the returned session.</summary>
        Update,

        /// <summary>The event changes nothing (or the session is unknown and the event cannot start one).</summary>
        Ignore,

        /// <summary>The session ended: remove it.</summary>
        Remove,
    }

    public static (Outcome Outcome, ClaudeCodeSession? Session) Apply(ClaudeCodeSession? current, string id, string project, ClaudeCodeEvent e, DateTimeOffset now)
    {
        ArgumentNullException.ThrowIfNull(e);
        var tool = Clean(e.Tool);
        switch (e.Event)
        {
            case "SessionStart":
                // A compaction happens mid-task; it does not change what the session is doing.
                return current is not null && e.Kind == "compact" ? Touch(current, now) : To(current, id, project, AgentState.Idle, null, now);
            case "UserPromptSubmit":
                return To(current, id, project, AgentState.Working, null, now);
            case "PreToolUse":
                return tool == AskUserQuestionTool
                    ? To(current, id, project, AgentState.NeedsAnswer, null, now)
                    : To(current, id, project, AgentState.Working, tool, now);
            case "PermissionRequest":
                return To(current, id, project, AgentState.NeedsApproval, tool, now);
            case "PostToolUse" or "PostToolUseFailure" or "PermissionDenied":
                return To(current, id, project, AgentState.Working, tool == AskUserQuestionTool ? null : tool, now);
            case "Notification":
                return e.Notification switch
                {
                    "permission_prompt" => To(current, id, project, AgentState.NeedsApproval, current?.Detail, now),
                    "elicitation_dialog" or "elicitation_url_dialog" or "agent_needs_input" => To(current, id, project, AgentState.NeedsAnswer, null, now),
                    "elicitation_complete" or "elicitation_response" => To(current, id, project, AgentState.Working, null, now),
                    // idle_prompt fires about 60 s after every finished turn. It is not a question: the session
                    // stays `done` and ages out instead of nagging (ADR 0007).
                    _ => (Outcome.Ignore, current),
                };
            case "Elicitation":
                return To(current, id, project, AgentState.NeedsAnswer, null, now);
            case "SubagentStop":
                return current is { State: AgentState.Working } ? Touch(current, now) : (Outcome.Ignore, current);
            case "Stop":
                return To(current, id, project, AgentState.Done, null, now);
            case "StopFailure":
                return To(current, id, project, AgentState.Failed, Clean(e.Kind) ?? "error", now);
            case "SessionEnd":
                return (current is null ? Outcome.Ignore : Outcome.Remove, null);
            default:
                return (Outcome.Ignore, current);
        }
    }

    /// <summary>
    /// A tool name, error kind or project folder name as it may appear on the cube: printable, no
    /// paths, at most <see cref="MaxText"/> characters. Null when nothing is left.
    /// </summary>
    public static string? Clean(string? value)
    {
        if (string.IsNullOrWhiteSpace(value))
        {
            return null;
        }

        var sb = new StringBuilder(Math.Min(value.Length, MaxText));
        foreach (var c in value.Trim())
        {
            if (sb.Length == MaxText)
            {
                break;
            }

            if (!char.IsControl(c) && c is not ('/' or '\\'))
            {
                sb.Append(c);
            }
        }

        var cleaned = sb.ToString().Trim();
        return cleaned.Length == 0 ? null : cleaned;
    }

    private static (Outcome, ClaudeCodeSession?) To(ClaudeCodeSession? current, string id, string project, AgentState state, string? detail, DateTimeOffset now)
    {
        var since = current is not null && current.State == state ? current.Since : now;
        return (Outcome.Update, new ClaudeCodeSession(id, project, state, since, now, detail));
    }

    private static (Outcome, ClaudeCodeSession?) Touch(ClaudeCodeSession current, DateTimeOffset now) =>
        (Outcome.Update, current with { UpdatedAt = now });
}
