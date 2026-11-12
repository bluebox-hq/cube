using System.Text.Json.Serialization;

namespace Cube.Core.State;

// The `agents` section of the twin (ADR 0007). Mirrors `$defs/agents` and `$defs/agentSession` in
// contracts/cube-state.schema.json.

[JsonConverter(typeof(JsonStringEnumConverter<AgentHero>))]
public enum AgentHero
{
    [JsonStringEnumMemberName("need_you")] NeedYou,
    [JsonStringEnumMemberName("failed")] Failed,
    [JsonStringEnumMemberName("working")] Working,
    [JsonStringEnumMemberName("sessions")] Sessions,
}

[JsonConverter(typeof(JsonStringEnumConverter<AgentSource>))]
public enum AgentSource
{
    [JsonStringEnumMemberName("claude_code")] ClaudeCode,
    [JsonStringEnumMemberName("copilot")] Copilot,
}

/// <summary>Ordered by urgency: the cloud sorts sessions by this order.</summary>
[JsonConverter(typeof(JsonStringEnumConverter<AgentState>))]
public enum AgentState
{
    [JsonStringEnumMemberName("needs_approval")] NeedsApproval,
    [JsonStringEnumMemberName("needs_answer")] NeedsAnswer,
    [JsonStringEnumMemberName("needs_review")] NeedsReview,
    [JsonStringEnumMemberName("failed")] Failed,
    [JsonStringEnumMemberName("working")] Working,
    [JsonStringEnumMemberName("done")] Done,
    [JsonStringEnumMemberName("idle")] Idle,
}

public static class AgentStates
{
    /// <summary>The session waits for the owner: approval, an answer or a review.</summary>
    public static bool NeedsOwner(this AgentState state) =>
        state is AgentState.NeedsApproval or AgentState.NeedsAnswer or AgentState.NeedsReview;
}

public sealed record AgentSources(SourceStatus ClaudeCode, SourceStatus Copilot);

public sealed record AgentSession(
    string Id,
    AgentSource Source,
    string Project,
    AgentState State,
    DateTimeOffset Since,
    DateTimeOffset UpdatedAt,
    string? Detail = null,
    string? Title = null);

public sealed record Agents(
    AgentHero Hero,
    int Waiting,
    int Failed,
    int Working,
    int Total,
    AgentSources Sources,
    IReadOnlyList<AgentSession> Sessions);
