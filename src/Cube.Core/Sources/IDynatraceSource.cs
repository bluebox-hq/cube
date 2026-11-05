namespace Cube.Core.Sources;

/// <summary>
/// Optional tier: the user's own Dynatrace environment (ADR 0005). Absent for Bluebox-managed connections.
/// </summary>
public interface IDynatraceSource
{
    Task<IReadOnlyList<DynatraceProblem>> ListOpenProblemsAsync(CancellationToken cancellationToken);

    Task<DynatraceTraffic> GetTrafficAsync(TimeSpan window, CancellationToken cancellationToken);

    Task<DynatraceTelemetry> GetTelemetryAsync(TimeSpan window, CancellationToken cancellationToken);

    Task<DynatraceAttention> GetEntitiesNeedingAttentionAsync(CancellationToken cancellationToken);
}

public sealed record DynatraceProblem(
    string Id,
    string Title,
    string? EntityName,
    string? Category,
    BlueboxSeverity Severity,
    DateTimeOffset StartedAt,
    bool Open);

/// <param name="Series">Per-minute request counts, oldest first.</param>
public sealed record DynatraceTraffic(double RequestsPerMinute, IReadOnlyList<double> Series);

/// <param name="Series">Per-minute event counts, oldest first.</param>
public sealed record DynatraceTelemetry(
    double EventsPerMinute,
    DateTimeOffset? LastEventAt,
    int SourcesOk,
    int SourcesTotal,
    IReadOnlyList<double> Series);

public sealed record DynatraceAttention(
    int ServicesNeedingAttention,
    int ServicesTotal,
    int EntitiesNeedingAttention,
    int EntitiesTotal,
    int KubernetesEntities);
