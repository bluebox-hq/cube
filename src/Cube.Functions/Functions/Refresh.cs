using Cube.Core.Projection;
using Cube.Core.Sources;
using Cube.Functions.Infrastructure;
using Cube.Functions.Sources;
using Microsoft.Extensions.Logging;

namespace Cube.Functions.Functions;

/// <summary>One poll cycle for one device: read sources, project, write the twin if it changed.</summary>
public sealed class Refresh(SourceFactory sources, TwinWriter twin, ILogger<Refresh> log)
{
    private static readonly TimeSpan InvestigationsWindow = TimeSpan.FromDays(30);

    public async Task RunAsync(DeviceRecord device, CancellationToken ct)
    {
        var now = DateTimeOffset.UtcNow;
        var bluebox = await Poll(device, now, async () =>
        {
            var source = await sources.BlueboxAsync(device, ct);
            var investigations = await source.ListInvestigationsAsync(InvestigationsWindow, ct);
            var services = await source.ListServicesAsync(withProblemsOnly: false, ct);
            return new BlueboxSnapshot(investigations, services);
        }, "bluebox", ct);

        var github = await Poll(device, now, async () =>
        {
            var source = await sources.GitHubAsync(device, ct);
            return new GitHubSnapshot(await source.ListOpenPullRequestsAsync(ct), await source.ListIssuesForUserAsync(ct), await source.GetHistoryAsync(30, ct));
        }, "github", ct);

        SourceResult<DynatraceSnapshot>? dynatrace = null;
        if (device.DynatraceConnected && await SourceFactory.DynatraceAsync(device, ct) is { } dt)
        {
            dynatrace = await Poll(device, now, async () => new DynatraceSnapshot(
                await dt.ListOpenProblemsAsync(ct), await dt.GetTrafficAsync(TimeSpan.FromHours(1), ct), await dt.GetTelemetryAsync(TimeSpan.FromHours(1), ct), await dt.GetEntitiesNeedingAttentionAsync(ct)), "dynatrace", ct);
        }

        var state = CubeProjection.Project(new Inputs(now, device.AwaySince, device.BlueboxWorkspaceName, bluebox, dynatrace, github, new DeviceReported(device.AutoMergePaused)));
        await twin.WriteStateAsync(device, state, ct);
    }

    private async Task<SourceResult<T>> Poll<T>(DeviceRecord device, DateTimeOffset now, Func<Task<T>> read, string name, CancellationToken ct)
        where T : class
    {
        try
        {
            return SourceResult.Ok(await read(), now);
        }
        catch (Exception e) when (e is not OperationCanceledException)
        {
            log.LogWarning(e, "{Source} poll failed for {DeviceId}", name, device.DeviceId);
            return SourceResult.Failed<T>();
        }
    }
}
