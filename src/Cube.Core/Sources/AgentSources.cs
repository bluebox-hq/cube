using Cube.Core.State;

namespace Cube.Core.Sources;

// Inputs of the coding-agents projection (ADR 0007). Pure data: the Functions read them from table
// storage (Claude Code hook events) and the GitHub App (Copilot), the projection decides what the cube shows.

/// <summary>
/// A Claude Code session as stored after its last hook event: a hashed session id, the project folder name,
/// the state, a tool name or error kind, times, and (ADR 0023) the session's title. The owner's last prompt
/// and Claude's last answer, shortened and redacted, are kept only for the voice briefing; they never reach
/// the twin or the cube.
/// </summary>
public sealed record ClaudeCodeSession(
    string Id,
    string Project,
    AgentState State,
    DateTimeOffset Since,
    DateTimeOffset UpdatedAt,
    string? Detail = null,
    string? Title = null,
    string? Prompt = null,
    string? Answer = null);

/// <summary>A pull request opened by the Copilot coding agent, as the GitHub REST API lists it.</summary>
/// <param name="Repo">owner/name</param>
/// <param name="ReviewRequestedFromOwner">The owner's login is in <c>requested_reviewers</c>.</param>
/// <param name="ChecksFailed">A check run on the head commit concluded failure or timed_out.</param>
/// <param name="ChecksFailedAt">When the last of those failing check runs completed.</param>
public sealed record CopilotPullRequest(
    string Repo,
    int Number,
    bool Open,
    bool Draft,
    bool Merged,
    bool ReviewRequestedFromOwner,
    bool ChecksFailed,
    DateTimeOffset CreatedAt,
    DateTimeOffset UpdatedAt,
    DateTimeOffset? ClosedAt = null,
    DateTimeOffset? ChecksFailedAt = null);

/// <summary>An open issue assigned to the Copilot coding agent.</summary>
/// <param name="LinkedPullRequests">Pull requests that reference the issue in its timeline (cross-referenced events).</param>
public sealed record CopilotIssue(string Repo, int Number, DateTimeOffset CreatedAt, DateTimeOffset UpdatedAt, IReadOnlyList<int>? LinkedPullRequests = null);

public sealed record CopilotSnapshot(IReadOnlyList<CopilotPullRequest> PullRequests, IReadOnlyList<CopilotIssue> Issues);

/// <param name="ClaudeCodeConnected">The owner has a hook token (ADR 0007).</param>
/// <param name="ClaudeCodeLastEventAt">The last hook event accepted for the owner, if any.</param>
/// <param name="Copilot">Null when Copilot detection is switched off.</param>
public sealed record AgentInputs(
    bool ClaudeCodeConnected,
    DateTimeOffset? ClaudeCodeLastEventAt,
    IReadOnlyList<ClaudeCodeSession> ClaudeCode,
    Projection.SourceResult<CopilotSnapshot>? Copilot);
