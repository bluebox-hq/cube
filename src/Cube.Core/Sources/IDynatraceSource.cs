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

    /// <summary>
    /// Requests, failures and response time per service over the last hour (ADR 0021); null when the
    /// environment cannot answer (the Environment screen then shows the section as a source error).
    /// </summary>
    Task<IReadOnlyList<DynatraceServiceMetrics>?> GetServiceMetricsAsync(CancellationToken cancellationToken) =>
        Task.FromResult<IReadOnlyList<DynatraceServiceMetrics>?>(null);
}

/// <param name="Requests">Requests per interval over the last hour, oldest first; the last one is still filling up.</param>
/// <param name="Failures">Failed requests over the hour.</param>
/// <param name="P95Ms">95th percentile response time of the last complete interval, in milliseconds; null when not measured.</param>
/// <param name="HasOpenProblem">An open Davis problem affects the service.</param>
public sealed record DynatraceServiceMetrics(
    string EntityId,
    string Name,
    IReadOnlyList<double> Requests,
    double Failures,
    double? P95Ms,
    int IntervalMinutes,
    bool HasOpenProblem);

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
