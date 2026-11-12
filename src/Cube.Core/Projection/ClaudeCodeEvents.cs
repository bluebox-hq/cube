using System.Text;
using Cube.Core.Sources;
using Cube.Core.State;

namespace Cube.Core.Projection;

/// <summary>
/// One Claude Code hook event as the hook script sends it (docs/hooks): the event name and, depending
/// on the event, a tool name, a notification type or a kind (SessionStart source, StopFailure error
/// type). With the owner's opt-in (ADR 0023) also the session's title, and the prompt of a
/// <c>UserPromptSubmit</c> or the last answer of a <c>Stop</c>, already shortened and redacted by the endpoint.
/// Nothing else is accepted.
/// </summary>
public sealed record ClaudeCodeEvent(
    string Event,
    string? Tool = null,
    string? Notification = null,
    string? Kind = null,
    string? Title = null,
    string? Prompt = null,
    string? Answer = null);

/// <summary>
/// Hook event → session state (ADR 0007). Event and notification names are the ones in the Claude Code
/// hooks reference (https://code.claude.com/docs/en/hooks). Pure; every rule is tested.
/// </summary>
public static class ClaudeCodeEvents
{
    public const int MaxText = 40;

    /// <summary>A session title as the cube shows it (ADR 0023).</summary>
    public const int MaxTitle = 48;

    /// <summary>The cube's buffer for a title is 96 bytes including the terminator (ADR 0023).</summary>
    public const int MaxTitleBytes = 95;

    /// <summary>The owner's last prompt as the voice briefing keeps it (ADR 0023).</summary>
    public const int MaxPrompt = 500;

    /// <summary>Claude's last answer as the voice briefing keeps it (ADR 0023).</summary>
    public const int MaxAnswer = 1000;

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
                return current is not null && e.Kind == "compact" ? Touch(current, now) : To(current, id, project, AgentState.Idle, null, now, e);
            case "UserPromptSubmit":
                return To(current, id, project, AgentState.Working, null, now, e);
            case "PreToolUse":
                return tool == AskUserQuestionTool
                    ? To(current, id, project, AgentState.NeedsAnswer, null, now, e)
                    : To(current, id, project, AgentState.Working, tool, now, e);
            case "PermissionRequest":
                return To(current, id, project, AgentState.NeedsApproval, tool, now, e);
            case "PostToolUse" or "PostToolUseFailure" or "PermissionDenied":
                return To(current, id, project, AgentState.Working, tool == AskUserQuestionTool ? null : tool, now, e);
            case "Notification":
                return e.Notification switch
                {
                    "permission_prompt" => To(current, id, project, AgentState.NeedsApproval, current?.Detail, now, e),
                    "elicitation_dialog" or "elicitation_url_dialog" or "agent_needs_input" => To(current, id, project, AgentState.NeedsAnswer, null, now, e),
                    "elicitation_complete" or "elicitation_response" => To(current, id, project, AgentState.Working, null, now, e),
                    // idle_prompt fires about 60 s after every finished turn. It is not a question: the session
                    // stays `done` and ages out instead of nagging (ADR 0007).
                    _ => (Outcome.Ignore, current),
                };
            case "Elicitation":
                return To(current, id, project, AgentState.NeedsAnswer, null, now, e);
            case "SubagentStop":
                return current is { State: AgentState.Working } ? Touch(current, now) : (Outcome.Ignore, current);
            case "Stop":
                return To(current, id, project, AgentState.Done, null, now, e);
            case "StopFailure":
                return To(current, id, project, AgentState.Failed, Clean(e.Kind) ?? "error", now, e);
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
    public static string? Clean(string? value) => Clean(value, MaxText);

    /// <summary>As <see cref="Clean(string?)"/>, with another length limit.</summary>
    public static string? Clean(string? value, int max)
    {
        if (string.IsNullOrWhiteSpace(value))
        {
            return null;
        }

        var sb = new StringBuilder(Math.Min(value.Length, max));
        foreach (var c in value.Trim())
        {
            if (sb.Length == max)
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

    private static (Outcome, ClaudeCodeSession?) To(ClaudeCodeSession? current, string id, string project, AgentState state, string? detail, DateTimeOffset now, ClaudeCodeEvent e)
    {
        var since = current is not null && current.State == state ? current.Since : now;

        // The title sticks until a newer one arrives. A new prompt starts a new exchange, so the answer to the
        // previous one goes; the answer arrives with the Stop that ends it.
        // Claude Code names a session only when the owner does (--name, /rename); until then the first prompt stands in.
        var title = CutBytes(Clean(e.Title, MaxTitle)) ?? current?.Title ?? (e.Event == "UserPromptSubmit" ? CutBytes(Clean(FirstLine(e.Prompt), MaxTitle)) : null);
        var prompt = e.Event == "UserPromptSubmit" ? e.Prompt : current?.Prompt;
        var answer = e.Event == "UserPromptSubmit" ? null : e.Event == "Stop" ? e.Answer ?? current?.Answer : current?.Answer;
        return (Outcome.Update, new ClaudeCodeSession(id, project, state, since, now, detail, title, prompt, answer));
    }

    /// <summary>At most <see cref="MaxTitleBytes"/> bytes of UTF-8, cut between characters (the cube has a byte buffer).</summary>
    public static string? CutBytes(string? title)
    {
        if (title is null || Encoding.UTF8.GetByteCount(title) <= MaxTitleBytes)
        {
            return title;
        }

        var cut = new StringBuilder();
        var bytes = 0;
        foreach (var rune in title.EnumerateRunes())
        {
            bytes += rune.Utf8SequenceLength;
            if (bytes > MaxTitleBytes)
            {
                break;
            }

            cut.Append(rune.ToString());
        }

        return cut.ToString().TrimEnd();
    }

    private static string? FirstLine(string? text) => text?.Split('\n', 2)[0];

    private static (Outcome, ClaudeCodeSession?) Touch(ClaudeCodeSession current, DateTimeOffset now) =>
        (Outcome.Update, current with { UpdatedAt = now });
}
