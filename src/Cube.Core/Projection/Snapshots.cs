using Cube.Core.Sources;

namespace Cube.Core.Projection;

/// <summary>
/// What the Functions collected from one poll cycle. Each source is either a snapshot
/// or an error; a missing Dynatrace snapshot means the optional tier is not configured.
/// Pure data — the projection never calls a source itself.
/// </summary>
public sealed record Inputs(
    DateTimeOffset Now,
    DateTimeOffset AwaySince,
    string? Workspace,
    SourceResult<BlueboxSnapshot> Bluebox,
    SourceResult<DynatraceSnapshot>? Dynatrace,
    SourceResult<GitHubSnapshot> GitHub,
    DeviceReported Device,
    AgentInputs? Agents = null);

public sealed record BlueboxSnapshot(
    IReadOnlyList<BlueboxInvestigation> Investigations,
    IReadOnlyList<BlueboxService> Services);

public sealed record DynatraceSnapshot(
    IReadOnlyList<DynatraceProblem> OpenProblems,
    DynatraceTraffic Traffic,
    DynatraceTelemetry Telemetry,
    DynatraceAttention Attention,
    IReadOnlyList<DynatraceServiceMetrics>? Services = null);

public sealed record GitHubSnapshot(
    IReadOnlyList<GitHubPullRequest> OpenPullRequests,
    IReadOnlyList<GitHubIssue> Issues,
    GitHubHistory History);

/// <summary>Last known reported properties of the device; defaults are safe when the device never reported.</summary>
public sealed record DeviceReported(bool AutoMergePaused = false);

/// <summary>A poll result: data, or the time of the last success when this poll failed.</summary>
public abstract record SourceResult<T>
    where T : class
{
    private SourceResult()
    {
    }

    public sealed record Ok(T Value, DateTimeOffset At) : SourceResult<T>;

    public sealed record Failed(DateTimeOffset? LastOkAt, T? LastValue) : SourceResult<T>;
}

public static class SourceResult
{
    public static SourceResult<T> Ok<T>(T value, DateTimeOffset at)
        where T : class => new SourceResult<T>.Ok(value, at);

    public static SourceResult<T> Failed<T>(DateTimeOffset? lastOkAt = null, T? lastValue = null)
        where T : class => new SourceResult<T>.Failed(lastOkAt, lastValue);
}
