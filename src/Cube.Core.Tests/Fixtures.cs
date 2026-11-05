using Cube.Core.Projection;
using Cube.Core.Sources;

namespace Cube.Core.Tests;

/// <summary>Synthetic inputs. Nothing here comes from a real workspace.</summary>
internal static class Fixtures
{
    public static readonly DateTimeOffset Now = new(2026, 11, 5, 14, 0, 0, TimeSpan.Zero);
    public static readonly DateTimeOffset AwaySince = Now.AddHours(-2);

    public static BlueboxInvestigation Investigation(
        string id = "inv-1",
        BlueboxInvestigationStatus status = BlueboxInvestigationStatus.Investigating,
        BlueboxSeverity severity = BlueboxSeverity.High,
        DateTimeOffset? createdAt = null,
        string entity = "checkout-service") =>
        new(id, "Error rate increase", status, severity, 3, createdAt ?? Now.AddHours(-1), createdAt ?? Now.AddHours(-1), null, entity);

    public static BlueboxSnapshot Bluebox(params BlueboxInvestigation[] investigations) =>
        new(investigations, [new BlueboxService("s1", "checkout-service", "prod", BlueboxHealth.Degraded, 1), new BlueboxService("s2", "cart-service", "prod", BlueboxHealth.Healthy, 0)]);

    public static GitHubPullRequest Pr(int number, GitHubPullRequestStatus status, DateTimeOffset? updatedAt = null) =>
        new("example/app", number, $"PR {number}", status, "abc1234", 2, 2, 14, 14, 10, 2, 1, GitHubRisk.Low, true, updatedAt ?? Now.AddMinutes(-30));

    public static GitHubSnapshot GitHub(params GitHubPullRequest[] prs) =>
        new(prs, [], History());

    public static GitHubHistory History(int merged = 38, int auto = 29, int reverted = 1) =>
        new(30, 956, 462, merged, 1, auto, reverted, Enumerable.Repeat(5, 30).ToList(), Enumerable.Repeat(1, 30).ToList());

    public static DynatraceSnapshot Dynatrace() => new(
        [new DynatraceProblem("P-1", "TypeError in applyDiscount", "checkout-service", "Error", BlueboxSeverity.High, Now.AddDays(-2), true)],
        new DynatraceTraffic(1900, Enumerable.Range(0, 60).Select(i => (double)(100 + i)).ToList()),
        new DynatraceTelemetry(4200, Now, 2, 2, Enumerable.Range(0, 60).Select(i => (double)(50 + i % 7)).ToList()),
        new DynatraceAttention(3, 17, 3, 60, 43));

    public static Inputs Inputs(
        SourceResult<BlueboxSnapshot>? bluebox = null,
        SourceResult<DynatraceSnapshot>? dynatrace = null,
        SourceResult<GitHubSnapshot>? github = null,
        bool paused = false) =>
        new(Now, AwaySince, "fabulous-app",
            bluebox ?? SourceResult.Ok(Bluebox(Investigation()), Now),
            dynatrace,
            github ?? SourceResult.Ok(GitHub(Pr(4, GitHubPullRequestStatus.Ready)), Now),
            new DeviceReported(paused));
}
