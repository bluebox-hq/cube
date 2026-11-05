namespace Cube.Core.Sources;

/// <summary>
/// Read-only view of a Bluebox workspace, per ADR 0005 and contracts/sources.md.
/// The MCP implementation lives in Cube.Functions; this project only defines the shape.
/// </summary>
public interface IBlueboxSource
{
    Task<IReadOnlyList<BlueboxInvestigation>> ListInvestigationsAsync(
        TimeSpan since, CancellationToken cancellationToken);

    Task<BlueboxReport?> GetInvestigationAsync(string investigationId, CancellationToken cancellationToken);

    Task<IReadOnlyList<BlueboxService>> ListServicesAsync(bool withProblemsOnly, CancellationToken cancellationToken);
}

public enum BlueboxInvestigationStatus
{
    Open,
    Investigating,
    Resolved,
    Escalated,
    Archived,
    Cancelled,
    Completed,
}

public enum BlueboxSeverity
{
    Low,
    Medium,
    High,
    Critical,
}

public enum BlueboxHealth
{
    Healthy,
    Degraded,
    Unknown,
}

public sealed record BlueboxInvestigation(
    string Id,
    string Title,
    BlueboxInvestigationStatus Status,
    BlueboxSeverity? Severity,
    int SignalsCount,
    DateTimeOffset CreatedAt,
    DateTimeOffset UpdatedAt,
    DateTimeOffset? ResolvedAt,
    string? EntityName);

/// <summary>Report sections as markdown. Any section may be absent or truncated (L9).</summary>
public sealed record BlueboxReport(
    BlueboxInvestigation Header,
    string? Summary,
    string? Impact,
    string? RootCause,
    string? Recommendation,
    string? TrackingIssue,
    bool Truncated);

public sealed record BlueboxService(
    string EntityId,
    string Name,
    string? Environment,
    BlueboxHealth Health,
    int ProblemCount);
