using Cube.Core.Projection;
using Cube.Core.Sources;
using Cube.Functions.Infrastructure;
using Cube.Functions.Sources;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;

namespace Cube.Functions.Functions;

/// <summary>
/// One poll cycle for one device: read sources, project, write the twin if it changed. The last good
/// snapshot of every source is kept per device and pairing (<see cref="LastGoodCache"/>), in memory: a
/// restarted host starts without it and shows the source as failed until it answers.
/// </summary>
public sealed class Refresh(SourceFactory sources, TwinWriter twin, AgentStore agents, IOptions<GitHubOptions> gitHub, ILogger<Refresh> log)
{
    private const string LastInputs = "inputs";
    private const string CopilotResult = "copilot-result";
    private static readonly TimeSpan InvestigationsWindow = TimeSpan.FromDays(30);

    private readonly LastGoodCache lastGood = new();

    public Task RunAsync(DeviceRecord device, CancellationToken ct) => RunAsync(device, gitHubEvent: false, ct);

    /// <param name="gitHubEvent">A GitHub webhook arrived: Copilot work is re-read now instead of on its interval.</param>
    public async Task RunAsync(DeviceRecord device, bool gitHubEvent, CancellationToken ct)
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

        var inputs = new Inputs(now, device.AwaySince, device.BlueboxWorkspaceName, bluebox, dynatrace, github, new DeviceReported(device.AutoMergePaused), await AgentsAsync(device, now, gitHubEvent ? CopilotRead.Now : CopilotRead.Interval, ct));
        lastGood.Remember(device, LastInputs, inputs, now);
        await twin.WriteStateAsync(device, CubeProjection.Project(inputs), ct);
    }

    /// <summary>
    /// A coding agent started or stopped waiting for the owner (ADR 0007): project again with fresh agent data
    /// and the sources as last read, so the cube hears about it within a second instead of at the next poll.
    /// Without an earlier poll on this host, falls back to a full refresh.
    /// </summary>
    public async Task ReprojectAgentsAsync(DeviceRecord device, CancellationToken ct)
    {
        if (!lastGood.TryGet<Inputs>(device, LastInputs, out var previous, out _))
        {
            await RunAsync(device, ct);
            return;
        }

        // Only the source snapshots are reused; the device's own data (away period, pause, workspace) is current.
        var now = DateTimeOffset.UtcNow;
        var inputs = previous with
        {
            Now = now,
            AwaySince = device.AwaySince,
            Workspace = device.BlueboxWorkspaceName,
            Device = new DeviceReported(device.AutoMergePaused),
            Agents = await AgentsAsync(device, now, CopilotRead.Cached, ct),
        };
        await twin.WriteStateAsync(device, CubeProjection.Project(inputs), ct);
    }

    /// <summary>How fresh Copilot work must be: re-read now (webhook), on its interval (timer), or as last read (hook).</summary>
    private enum CopilotRead
    {
        Now,
        Interval,
        Cached,
    }

    private async Task<AgentInputs?> AgentsAsync(DeviceRecord device, DateTimeOffset now, CopilotRead copilotRead, CancellationToken ct)
    {
        if (device.OwnerId is not { } ownerId)
        {
            return null;
        }

        var claude = await Poll(device, now, async () =>
        {
            var owner = await agents.GetOwnerAsync(ownerId, ct);
            var sessions = owner is null ? [] : await agents.ListSessionsAsync(ownerId, now, ct);
            return new ClaudeCodeRead(owner is not null, owner?.LastUsedAt, sessions);
        }, "claude-code", ct);
        var claudeRead = claude switch
        {
            SourceResult<ClaudeCodeRead>.Ok ok => ok.Value,
            SourceResult<ClaudeCodeRead>.Failed failed => failed.LastValue,
            _ => null,
        } ?? new ClaudeCodeRead(false, null, []);

        SourceResult<CopilotSnapshot>? copilot = null;
        var options = gitHub.Value;
        if (options.CopilotDetection && options.CopilotLogins.Length > 0)
        {
            // Copilot work costs two GitHub calls per repository: webhooks read it at once, the timer every few
            // minutes, and a Claude Code hook never waits for it. A reused result keeps its status: a failed read
            // stays an error until the next real read succeeds.
            var hasLast = lastGood.TryGet<SourceResult<CopilotSnapshot>>(device, CopilotResult, out var last, out var at);
            var reuse = hasLast && (copilotRead == CopilotRead.Cached || (copilotRead == CopilotRead.Interval && now - at < options.CopilotPollInterval));
            if (reuse)
            {
                copilot = last;
            }
            else if (copilotRead == CopilotRead.Cached)
            {
                // Not read on this host yet; the next timer or webhook refresh fills it in.
                copilot = SourceResult.Failed<CopilotSnapshot>();
            }
            else
            {
                copilot = await Poll(device, now, async () =>
                {
                    var source = await sources.GitHubAsync(device, ct);
                    return await source.ListCopilotWorkAsync(options.CopilotLogins.ToHashSet(StringComparer.OrdinalIgnoreCase), now - AgentsProjection.Window, ct);
                }, "copilot", ct);
                lastGood.Remember(device, CopilotResult, copilot, now);
            }
        }

        return new AgentInputs(claudeRead.Connected, claudeRead.LastEventAt, claudeRead.Sessions, copilot);
    }

    private async Task<SourceResult<T>> Poll<T>(DeviceRecord device, DateTimeOffset now, Func<Task<T>> read, string name, CancellationToken ct)
        where T : class
    {
        try
        {
            var value = await read();
            lastGood.Remember(device, name, value, now);
            return SourceResult.Ok(value, now);
        }
        // An HTTP timeout is a TaskCanceledException too; only the invocation's own cancellation propagates.
        catch (Exception e) when (!(e is OperationCanceledException && ct.IsCancellationRequested))
        {
            var kept = lastGood.TryGet<T>(device, name, out var previous, out var at);
            log.LogWarning(e, "{Source} poll failed for {DeviceId} ({Error}); last good read {LastOkAt}", name, device.DeviceId, e.GetType().Name, kept ? at.ToString("O") : "none");
            return kept ? SourceResult.Failed(at, previous) : SourceResult.Failed<T>();
        }
    }

    private sealed record ClaudeCodeRead(bool Connected, DateTimeOffset? LastEventAt, IReadOnlyList<ClaudeCodeSession> Sessions);
}
