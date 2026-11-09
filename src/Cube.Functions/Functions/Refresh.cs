using System.Collections.Concurrent;
using Cube.Core.Projection;
using Cube.Core.Sources;
using Cube.Functions.Infrastructure;
using Cube.Functions.Sources;
using Microsoft.Extensions.Logging;

namespace Cube.Functions.Functions;

/// <summary>
/// One poll cycle for one device: read sources, project, write the twin if it changed. The last good
/// snapshot of every source is kept per device (contracts/sources.md: "last good state kept with its
/// timestamp"), in memory: a restarted host starts without it and shows the source as failed until it answers.
/// </summary>
public sealed class Refresh(SourceFactory sources, TwinWriter twin, ILogger<Refresh> log)
{
    private static readonly TimeSpan InvestigationsWindow = TimeSpan.FromDays(30);

    private readonly ConcurrentDictionary<(string DeviceId, string Source, string Pairing), (object Value, DateTimeOffset At)> lastGood = new();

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
        IDynatraceSource? dt = null;
        try
        {
            dt = await sources.DynatraceAsync(device, ct);
        }
        catch (Exception e) when (!(e is OperationCanceledException && ct.IsCancellationRequested))
        {
            log.LogWarning(e, "dynatrace credentials unreadable for {DeviceId}", device.DeviceId);
            dynatrace = SourceResult.Failed<DynatraceSnapshot>();
        }

        if (dt is not null)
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
        var key = (device.DeviceId, name, PairingScope(device));
        try
        {
            var value = await read();
            // Timer and webhook refreshes can overlap; a slower, older read must not replace a newer one.
            lastGood.AddOrUpdate(key, (value, now), (_, existing) => existing.At > now ? existing : (value, now));
            return SourceResult.Ok(value, now);
        }
        // An HTTP timeout is a TaskCanceledException too; only the invocation's own cancellation propagates.
        catch (Exception e) when (!(e is OperationCanceledException && ct.IsCancellationRequested))
        {
            var last = lastGood.TryGetValue(key, out var entry) ? entry : default;
            log.LogWarning(e, "{Source} poll failed for {DeviceId} ({Error}); last good read {LastOkAt}", name, device.DeviceId, e.GetType().Name, last.Value is null ? "none" : last.At.ToString("O"));
            return last.Value is T previous ? SourceResult.Failed(last.At, previous) : SourceResult.Failed<T>();
        }
    }

    /// <summary>Everything that decides whose data a source returns: after a new owner, installation or workspace the old snapshot is never used.</summary>
    private static string PairingScope(DeviceRecord device) =>
        $"{device.OwnerId}|{device.GitHubInstallationId}|{device.BlueboxWorkspaceId}";
}
