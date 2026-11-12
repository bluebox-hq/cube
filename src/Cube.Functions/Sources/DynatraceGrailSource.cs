using System.Collections.Concurrent;
using System.Globalization;
using System.Text.Json.Nodes;
using Cube.Core.Sources;

namespace Cube.Functions.Sources;

/// <summary>
/// The optional Dynatrace tier (ADR 0005) read from the owner's own environment with DQL on Grail.
/// Read-only. Platform token scopes needed: <c>storage:events:read</c> (Davis problems),
/// <c>storage:metrics:read</c> (request counts), <c>storage:entities:read</c> (services, hosts),
/// <c>storage:logs:read</c> (telemetry) and <c>storage:buckets:read</c> (every Grail query).
/// Field names follow the Dynatrace semantic dictionary; every parse is tolerant.
/// </summary>
public sealed class DynatraceGrailSource(Func<string, CancellationToken, Task<JsonArray>> query, string cacheKey) : IDynatraceSource
{
    /// <summary>
    /// Log queries are billed by data scanned, so telemetry is read at most this often per cache key
    /// (environment + credential), whether the read succeeded or failed. The cache lives in the process:
    /// on a Functions app that scaled out, every instance keeps its own, so the worst case is one pair of
    /// 1 GB scans per instance per interval.
    /// </summary>
    public static readonly TimeSpan TelemetryInterval = TimeSpan.FromMinutes(15);

    /// <summary>Most problems one query returns; <see cref="GrailQueryClient"/> asks the API for the same number.</summary>
    public const int MaxProblems = 1000;

    private static readonly ConcurrentDictionary<string, TelemetryEntry> TelemetryCache = new();
    private static readonly ConcurrentDictionary<string, SemaphoreSlim> TelemetryLocks = new();
    private IReadOnlyList<DynatraceProblem>? problems;
    private IReadOnlyList<string>? affected;

    // Latest record per problem (problems are re-emitted on every refresh), then active, non-duplicate ones.
    // Most severe first (Davis severity 1 is the worst): should an environment have more than MaxProblems
    // active problems, the ones that drive the findings and the attention counts are the ones kept.
    public const string ProblemsQuery = """
        fetch dt.davis.problems, from: now() - 7d
        | dedup event.id, sort: { timestamp desc }
        | filter not(dt.davis.is_duplicate) and event.status == "ACTIVE"
        | sort event.severity asc, event.start desc
        | limit 1000
        | fields event.id, display_id, event.name, event.category, event.severity, event.start, root_cause_entity_name, affected_entity_ids
        """;

    public const string TrafficQuery = "timeseries requests = sum(dt.service.request.count), interval: 1m, from: now() - 1h";

    public const string ServicesQuery = "fetch dt.entity.service | summarize n = count()";

    /// <summary>
    /// Per service over the last hour in 5-minute steps (ADR 0021): request count, failed requests and the 95th
    /// percentile response time (microseconds), the busiest 50. Metric keys from the semantic dictionary; verify
    /// them against the environment when a service shows no data.
    /// </summary>
    public const string ServiceMetricsQuery = """
        timeseries { requests = sum(dt.service.request.count), failures = sum(dt.service.request.failure_count), p95 = percentile(dt.service.request.response_time, 95) }, by: { dt.entity.service }, interval: 5m, from: now() - 1h
        | fieldsAdd name = entityName(dt.entity.service)
        | sort arraySum(requests) desc
        | limit 50
        """;

    public const int ServiceIntervalMinutes = 5;

    public const string HostsQuery = "fetch dt.entity.host | summarize n = count()";

    public const string KubernetesQuery = "fetch dt.entity.kubernetes_cluster | summarize n = count()";

    public const string LogSeriesQuery = "fetch logs, from: now() - 1h, scanLimitGBytes: 1 | makeTimeseries events = count(), interval: 1m";

    public const string LogSourcesQuery = "fetch logs, from: now() - 1h, scanLimitGBytes: 1 | summarize last = max(timestamp), by: { dt.entity.host }";

    public async Task<IReadOnlyList<DynatraceProblem>> ListOpenProblemsAsync(CancellationToken cancellationToken)
    {
        await LoadProblemsAsync(cancellationToken);
        return problems!;
    }

    public async Task<DynatraceTraffic> GetTrafficAsync(TimeSpan window, CancellationToken cancellationToken) =>
        ParseTraffic(await query(TrafficQuery, cancellationToken));

    /// <summary>
    /// One pair of log queries per cache key per <see cref="TelemetryInterval"/>: concurrent refreshes wait
    /// for the one in flight instead of scanning again, and a failure starts the interval too. While it
    /// lasts, the last good value is served; without one, the failure is reported without a new scan.
    /// </summary>
    public async Task<DynatraceTelemetry> GetTelemetryAsync(TimeSpan window, CancellationToken cancellationToken)
    {
        if (Cached() is { } fresh)
        {
            return fresh;
        }

        var gate = TelemetryLocks.GetOrAdd(cacheKey, _ => new SemaphoreSlim(1, 1));
        await gate.WaitAsync(cancellationToken);
        try
        {
            if (Cached() is { } filledMeanwhile)
            {
                return filledMeanwhile;
            }

            var now = DateTimeOffset.UtcNow;
            TelemetryCache.TryGetValue(cacheKey, out var previous);
            try
            {
                var telemetry = ParseTelemetry(await query(LogSeriesQuery, cancellationToken), await query(LogSourcesQuery, cancellationToken), now);
                TelemetryCache[cacheKey] = new TelemetryEntry(now, telemetry, null);
                return telemetry;
            }
            catch (Exception e) when (e is not OperationCanceledException)
            {
                TelemetryCache[cacheKey] = new TelemetryEntry(now, previous?.Value, e.Message);
                if (previous?.Value is { } stale)
                {
                    return stale;
                }

                throw;
            }
        }
        finally
        {
            gate.Release();
        }
    }

    /// <summary>The cached value while the interval lasts; null when a read is due; throws when the last read failed and no earlier value exists.</summary>
    private DynatraceTelemetry? Cached()
    {
        if (!TelemetryCache.TryGetValue(cacheKey, out var entry) || DateTimeOffset.UtcNow - entry.At >= TelemetryInterval)
        {
            return null;
        }

        return entry.Value
            ?? throw new GrailQueryException($"telemetry query failed at {entry.At:HH:mm}Z ({entry.Error}); next attempt after {entry.At + TelemetryInterval:HH:mm}Z");
    }

    /// <summary>Tests only: drops the cached telemetry for one key.</summary>
    public static void ForgetTelemetry(string cacheKey) => TelemetryCache.TryRemove(cacheKey, out _);

    /// <summary>Tests only: makes the cached telemetry for one key due for a new read while keeping its value.</summary>
    public static void ExpireTelemetry(string cacheKey)
    {
        if (TelemetryCache.TryGetValue(cacheKey, out var entry))
        {
            TelemetryCache[cacheKey] = entry with { At = entry.At - TelemetryInterval };
        }
    }

    private sealed record TelemetryEntry(DateTimeOffset At, DynatraceTelemetry? Value, string? Error);

    public async Task<DynatraceAttention> GetEntitiesNeedingAttentionAsync(CancellationToken cancellationToken)
    {
        await LoadProblemsAsync(cancellationToken);
        var services = Count(await query(ServicesQuery, cancellationToken));
        var hosts = Count(await query(HostsQuery, cancellationToken));
        int kubernetes;
        try
        {
            kubernetes = Count(await query(KubernetesQuery, cancellationToken));
        }
        catch (GrailQueryException)
        {
            kubernetes = 0; // an environment without Kubernetes monitoring may not have the view
        }

        return Attention(affected!, services, hosts, kubernetes);
    }

    public async Task<IReadOnlyList<DynatraceServiceMetrics>?> GetServiceMetricsAsync(CancellationToken cancellationToken)
    {
        try
        {
            await LoadProblemsAsync(cancellationToken);
            return ParseServiceMetrics(await query(ServiceMetricsQuery, cancellationToken), affected!);
        }
        catch (GrailQueryException)
        {
            return null; // the rest of the tier still answers; the screen shows the services as a source error
        }
    }

    /// <summary>One record per service; tolerant like every parse here. Response time comes in microseconds.</summary>
    public static IReadOnlyList<DynatraceServiceMetrics> ParseServiceMetrics(JsonArray records, IReadOnlyList<string> affected) =>
        records.OfType<JsonObject>()
            .Select(r =>
            {
                var id = Str(r, "dt.entity.service") ?? "?";
                var p95 = Series(r, "p95");
                // The last complete step: the last one is still filling up.
                var last = r["p95"] is JsonArray raw && raw.Count >= 2 && raw[^2] is not null ? p95[^2] : (double?)null;
                return new DynatraceServiceMetrics(
                    id,
                    Str(r, "name") ?? id,
                    Series(r, "requests"),
                    Series(r, "failures").Sum(),
                    last / 1000,
                    ServiceIntervalMinutes,
                    affected.Contains(id, StringComparer.Ordinal));
            })
            .ToList();

    private async Task LoadProblemsAsync(CancellationToken ct)
    {
        if (problems is null)
        {
            var records = await query(ProblemsQuery, ct);
            problems = ParseProblems(records);
            affected = AffectedEntities(records);
        }
    }

    public static IReadOnlyList<DynatraceProblem> ParseProblems(JsonArray records) =>
        records.OfType<JsonObject>().Select(r => new DynatraceProblem(
            Str(r, "display_id") ?? Str(r, "event.id") ?? "?",
            Str(r, "event.name") ?? "Problem",
            Str(r, "root_cause_entity_name"),
            Str(r, "event.category"),
            Severity(Long(r, "event.severity"), Str(r, "event.category")),
            Time(r, "event.start") ?? DateTimeOffset.UtcNow,
            Open: true)).ToList();

    /// <summary>Davis severity is 1 (most severe) to 5; without it, the category decides.</summary>
    public static BlueboxSeverity Severity(long? severity, string? category) => severity switch
    {
        1 => BlueboxSeverity.Critical,
        2 => BlueboxSeverity.High,
        3 => BlueboxSeverity.Medium,
        4 or 5 => BlueboxSeverity.Low,
        _ => category?.ToUpperInvariant() switch
        {
            "AVAILABILITY" => BlueboxSeverity.Critical,
            "ERROR" => BlueboxSeverity.High,
            "SLOWDOWN" or "RESOURCE_CONTENTION" => BlueboxSeverity.Medium,
            _ => BlueboxSeverity.Low,
        },
    };

    public static IReadOnlyList<string> AffectedEntities(JsonArray records) =>
        records.OfType<JsonObject>()
            .SelectMany(r => r["affected_entity_ids"] is JsonArray ids ? ids.Select(i => i?.ToString()) : [])
            .OfType<string>()
            .Distinct(StringComparer.Ordinal)
            .ToList();

    public static DynatraceAttention Attention(IReadOnlyList<string> affected, int services, int hosts, int kubernetes)
    {
        var badServices = affected.Count(id => id.StartsWith("SERVICE-", StringComparison.Ordinal));
        var badHosts = affected.Count(id => id.StartsWith("HOST-", StringComparison.Ordinal));
        return new DynatraceAttention(
            Math.Min(badServices, services), services, Math.Min(badServices + badHosts, services + hosts), services + hosts, kubernetes);
    }

    public static DynatraceTraffic ParseTraffic(JsonArray records)
    {
        var series = Series(records.OfType<JsonObject>().FirstOrDefault(), "requests");
        return new DynatraceTraffic(LastComplete(series), series);
    }

    /// <summary>
    /// Sources are the hosts that sent logs in the last hour; one is OK when it sent in the last 5 minutes.
    /// Logs without a host (the <c>dt.entity.host: null</c> group) are not a source, but their time still
    /// counts for the last event.
    /// </summary>
    public static DynatraceTelemetry ParseTelemetry(JsonArray seriesRecords, JsonArray sourceRecords, DateTimeOffset now)
    {
        var series = Series(seriesRecords.OfType<JsonObject>().FirstOrDefault(), "events");
        var groups = sourceRecords.OfType<JsonObject>().Select(r => (Host: Str(r, "dt.entity.host"), Last: Time(r, "last"))).ToList();
        var lasts = groups.Select(g => g.Last).OfType<DateTimeOffset>().ToList();
        var hosts = groups.Where(g => !string.IsNullOrWhiteSpace(g.Host)).Select(g => g.Last).OfType<DateTimeOffset>().ToList();
        var ok = hosts.Count(t => now - t <= TimeSpan.FromMinutes(5));
        return new DynatraceTelemetry(LastComplete(series), lasts.Count > 0 ? lasts.Max() : null, ok, hosts.Count, series);
    }

    public static int Count(JsonArray records) =>
        (int)(records.OfType<JsonObject>().Select(r => Long(r, "n")).FirstOrDefault() ?? 0);

    // The current minute is still filling up: report the last complete one.
    private static double LastComplete(List<double> series) =>
        series.Count switch
        {
            0 => 0,
            1 => series[0],
            _ => series[^2],
        };

    private static List<double> Series(JsonObject? record, string field) =>
        record?[field] is JsonArray values
            ? values.Select(v => v is null ? 0d : double.TryParse(v.ToString(), NumberStyles.Float, CultureInfo.InvariantCulture, out var d) ? d : 0d).ToList()
            : [];

    private static string? Str(JsonObject r, string key) => r[key] is JsonValue v ? v.ToString() : null;

    private static long? Long(JsonObject r, string key) =>
        r[key] is JsonValue v && long.TryParse(v.ToString(), NumberStyles.Integer, CultureInfo.InvariantCulture, out var l) ? l : null;

    private static DateTimeOffset? Time(JsonObject r, string key) =>
        r[key] is JsonValue v && DateTimeOffset.TryParse(v.ToString(), CultureInfo.InvariantCulture, DateTimeStyles.AssumeUniversal, out var t) ? t : null;
}
