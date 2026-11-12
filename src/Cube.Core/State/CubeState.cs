using System.Text.Json.Serialization;

namespace Cube.Core.State;

/// <summary>
/// Root of <c>properties.desired.cube</c>. One-to-one with contracts/cube-state.schema.json;
/// the contract test checks the serialised examples round-trip through this type.
/// </summary>
public sealed record CubeState
{
    public int V { get; init; } = 1;

    public required DateTimeOffset UpdatedAt { get; init; }

    public required CubeMode Mode { get; init; }

    public bool AutoMergePaused { get; init; }

    public required Leds Leds { get; init; }

    public required Sources Sources { get; init; }

    public required Pickup Pickup { get; init; }

    public required Section<Investigations> Investigations { get; init; }

    public required Section<Findings> Findings { get; init; }

    public required Section<Routines> Routines { get; init; }

    public required Environment Environment { get; init; }

    public required History History { get; init; }

    [JsonPropertyName("github")]
    public required GitHub GitHub { get; init; }

    public Incident? Incident { get; init; }

    /// <summary>Coding agents (ADR 0007); null (omitted) when no agent source is connected.</summary>
    public Section<Agents>? Agents { get; init; }
}

[JsonConverter(typeof(JsonStringEnumConverter<CubeMode>))]
public enum CubeMode
{
    [JsonStringEnumMemberName("normal")] Normal,
    [JsonStringEnumMemberName("incident")] Incident,
}

[JsonConverter(typeof(JsonStringEnumConverter<LedColor>))]
public enum LedColor
{
    [JsonStringEnumMemberName("blue")] Blue,
    [JsonStringEnumMemberName("white")] White,
    [JsonStringEnumMemberName("green")] Green,
    [JsonStringEnumMemberName("amber")] Amber,
    [JsonStringEnumMemberName("red")] Red,
    [JsonStringEnumMemberName("off")] Off,
}

[JsonConverter(typeof(JsonStringEnumConverter<LedPattern>))]
public enum LedPattern
{
    [JsonStringEnumMemberName("solid")] Solid,
    [JsonStringEnumMemberName("breathe")] Breathe,
    [JsonStringEnumMemberName("pulse")] Pulse,
    [JsonStringEnumMemberName("spin")] Spin,
}

public sealed record Led(LedColor Color, LedPattern Pattern);

public sealed record Leds(Led Front, Led Back, Led Left, Led Right)
{
    /// <summary>The three top fields (ADR 0010); null (omitted) only in twins written before they existed.</summary>
    public LedFields? Fields { get; init; }
}

/// <summary>Colours of a top field: the ring colours plus <c>grey</c>, the dim neutral glow of an unavailable source.</summary>
[JsonConverter(typeof(JsonStringEnumConverter<FieldColor>))]
public enum FieldColor
{
    [JsonStringEnumMemberName("blue")] Blue,
    [JsonStringEnumMemberName("white")] White,
    [JsonStringEnumMemberName("green")] Green,
    [JsonStringEnumMemberName("amber")] Amber,
    [JsonStringEnumMemberName("red")] Red,
    [JsonStringEnumMemberName("grey")] Grey,
    [JsonStringEnumMemberName("off")] Off,
}

/// <summary>One top field. With <paramref name="Alt"/> the field alternates between two colours (pattern <c>pulse</c>).</summary>
public sealed record Field(FieldColor Color, LedPattern Pattern, FieldColor? Alt = null);

/// <summary>Left to right as labelled on the lid: OBSERVE, REPO, CODING.</summary>
public sealed record LedFields(Field Observe, Field Repo, Field Coding);

[JsonConverter(typeof(JsonStringEnumConverter<SourceStatusKind>))]
public enum SourceStatusKind
{
    [JsonStringEnumMemberName("ok")] Ok,
    [JsonStringEnumMemberName("not_connected")] NotConnected,
    [JsonStringEnumMemberName("error")] Error,
}

public sealed record SourceStatus(SourceStatusKind Status, DateTimeOffset? LastOkAt = null);

public sealed record Sources(
    SourceStatus Bluebox,
    [property: JsonPropertyName("github")] SourceStatus GitHub,
    SourceStatus Dynatrace,
    string? Workspace = null);

public sealed record Away(DateTimeOffset Since, int Findings, int Reports, int Prs);

public sealed record Pickup(double Autonomy, int Merged, int Total, int Reverted, Away? Away = null);

[JsonConverter(typeof(JsonStringEnumConverter<Severity>))]
public enum Severity
{
    [JsonStringEnumMemberName("low")] Low,
    [JsonStringEnumMemberName("medium")] Medium,
    [JsonStringEnumMemberName("high")] High,
    [JsonStringEnumMemberName("critical")] Critical,
}

[JsonConverter(typeof(JsonStringEnumConverter<InvestigationStatus>))]
public enum InvestigationStatus
{
    [JsonStringEnumMemberName("investigating")] Investigating,
    [JsonStringEnumMemberName("resolved")] Resolved,
    [JsonStringEnumMemberName("needs_you")] NeedsYou,
}

public sealed record InvestigationItem(
    string Id,
    string Title,
    InvestigationStatus Status,
    DateTimeOffset UpdatedAt,
    string? Entity = null,
    Severity? Severity = null,
    bool IsNew = false);

public sealed record Investigations(int Total, int New, IReadOnlyList<InvestigationItem> Items);

[JsonConverter(typeof(JsonStringEnumConverter<FindingsBasis>))]
public enum FindingsBasis
{
    [JsonStringEnumMemberName("dynatrace_problems")] DynatraceProblems,
    [JsonStringEnumMemberName("investigations_by_severity")] InvestigationsBySeverity,
}

[JsonConverter(typeof(JsonStringEnumConverter<FindingStatus>))]
public enum FindingStatus
{
    [JsonStringEnumMemberName("open")] Open,
    [JsonStringEnumMemberName("investigating")] Investigating,
    [JsonStringEnumMemberName("resolved")] Resolved,
}

public sealed record Finding(
    string Id,
    string Title,
    Severity Severity,
    DateTimeOffset StartedAt,
    string? Entity = null,
    FindingCategory? Category = null,
    FindingStatus? Status = null,
    string? InvestigationId = null);

/// <summary>The badge on a finding row (ADR 0019): Dynatrace's problem categories, folded into five.</summary>
[JsonConverter(typeof(JsonStringEnumConverter<FindingCategory>))]
public enum FindingCategory
{
    [JsonStringEnumMemberName("availability")] Availability,
    [JsonStringEnumMemberName("error")] Error,
    [JsonStringEnumMemberName("slowdown")] Slowdown,
    [JsonStringEnumMemberName("resource")] Resource,
    [JsonStringEnumMemberName("custom")] Custom,
}

public sealed record Findings(
    FindingsBasis Basis,
    int Total,
    int New,
    IReadOnlyList<Finding> Items,
    Finding? Featured = null,
    bool? AutoInvestigations = null);

[JsonConverter(typeof(JsonStringEnumConverter<RoutineStatus>))]
public enum RoutineStatus
{
    [JsonStringEnumMemberName("ok")] Ok,
    [JsonStringEnumMemberName("running")] Running,
    [JsonStringEnumMemberName("failed")] Failed,
    [JsonStringEnumMemberName("scheduled")] Scheduled,
}

public sealed record RoutineItem(string Name, int Runs24h, RoutineStatus LastStatus, DateTimeOffset? LastAt = null, DateTimeOffset? NextAt = null);

public sealed record Routines(int Runs24h, IReadOnlyList<RoutineItem> Items);

public sealed record Ratio(int N, int Of);

[JsonConverter(typeof(JsonStringEnumConverter<AttentionBasis>))]
public enum AttentionBasis
{
    [JsonStringEnumMemberName("dynatrace_entities")] DynatraceEntities,
    [JsonStringEnumMemberName("bluebox_services")] BlueboxServices,
}

public sealed record Attention(AttentionBasis Basis, Ratio Services, Ratio? Entities = null, int? Kubernetes = null);

public sealed record Traffic(double RequestsPerMin, IReadOnlyList<double> Sparkline);

public sealed record Telemetry(double EventsPerMin, IReadOnlyList<double> Sparkline, DateTimeOffset? LastEventAt = null, Ratio? Sources = null);

public sealed record Environment(Section<Attention> Attention, Section<Traffic> Traffic, Section<Telemetry> Telemetry, Section<Services>? Services = null);

/// <summary>The top services of the Environment screen (ADR 0021): worst first, at most three.</summary>
/// <param name="Healthy">Measured services that are ok and not in <paramref name="Items"/>.</param>
public sealed record Services(IReadOnlyList<ServiceHealth> Items, int Healthy);

/// <param name="ErrorRate">Failed share of the hour's requests, 0–1.</param>
/// <param name="Sparkline">Requests per minute over the hour, normalised 0–1, oldest first.</param>
public sealed record ServiceHealth(string Name, ServiceStatus Status, double RequestsPerMin, double ErrorRate, double? P95Ms, IReadOnlyList<double> Sparkline);

[JsonConverter(typeof(JsonStringEnumConverter<ServiceStatus>))]
public enum ServiceStatus
{
    [JsonStringEnumMemberName("ok")] Ok,
    [JsonStringEnumMemberName("slow")] Slow,
    [JsonStringEnumMemberName("failing")] Failing,
}

public sealed record History(
    int IssuesOpened,
    int IssuesClosed,
    int PrsMerged,
    int PrsOpen,
    IReadOnlyList<int> IssuesPerDay,
    IReadOnlyList<int> PrsPerDay)
{
    public int Days { get; init; } = 30;
}

[JsonConverter(typeof(JsonStringEnumConverter<PullRequestStatus>))]
public enum PullRequestStatus
{
    [JsonStringEnumMemberName("ready")] Ready,
    [JsonStringEnumMemberName("running")] Running,
    [JsonStringEnumMemberName("changes_requested")] ChangesRequested,
    [JsonStringEnumMemberName("review")] Review,
    [JsonStringEnumMemberName("draft")] Draft,
    [JsonStringEnumMemberName("conflict")] Conflict,
}

[JsonConverter(typeof(JsonStringEnumConverter<Risk>))]
public enum Risk
{
    [JsonStringEnumMemberName("low")] Low,
    [JsonStringEnumMemberName("medium")] Medium,
    [JsonStringEnumMemberName("high")] High,
}

public sealed record PullRequest(
    string Repo,
    int Number,
    string Title,
    PullRequestStatus Status,
    string Sha,
    DateTimeOffset UpdatedAt,
    Ratio? Approvals = null,
    Ratio? Checks = null,
    int? Additions = null,
    int? Deletions = null,
    int? Files = null,
    Risk? Risk = null,
    bool ByBluebox = false,
    bool IsNew = false,
    ChecksState? ChecksState = null,
    int? Comments = null);

/// <summary>Check runs on a pull request's head commit, as GitHub shows them (ADR 0018).</summary>
[JsonConverter(typeof(JsonStringEnumConverter<ChecksState>))]
public enum ChecksState
{
    [JsonStringEnumMemberName("passing")] Passing,
    [JsonStringEnumMemberName("running")] Running,
    [JsonStringEnumMemberName("failing")] Failing,
}

[JsonConverter(typeof(JsonStringEnumConverter<IssueKind>))]
public enum IssueKind
{
    [JsonStringEnumMemberName("assigned")] Assigned,
    [JsonStringEnumMemberName("review_requested")] ReviewRequested,
}

public sealed record Issue(
    string Repo,
    int Number,
    string Title,
    DateTimeOffset UpdatedAt,
    Severity? Severity = null,
    IssueKind? Kind = null,
    bool ByBluebox = false,
    bool IsNew = false,
    string? Type = null);

public sealed record GitHub(IReadOnlyList<PullRequest> Prs, IReadOnlyList<Issue> Issues);

public sealed record Incident(string Entity, string Title, DateTimeOffset Since, string? Detail = null, string? InvestigationId = null);
