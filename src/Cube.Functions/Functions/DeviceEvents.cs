using System.Security.Cryptography;
using System.Text.Json;
using Azure.Messaging.EventHubs;
using Cube.Functions.Infrastructure;
using Cube.Functions.Sources;
using Microsoft.Azure.Functions.Worker;
using Microsoft.Extensions.Logging;
using Octokit;

namespace Cube.Functions.Functions;

/// <summary>
/// Device-to-cloud messages from IoT Hub's Event Hub-compatible endpoint. Every message type in
/// contracts/cube-state.schema.json `events` is handled here; requests get a cloud-to-device reply.
/// </summary>
public sealed class DeviceEvents(DeviceStore store, Refresh refresh, TwinWriter twin, SourceFactory sources, ILogger<DeviceEvents> log, ILoggerFactory loggers)
{
    private readonly ILogger _cubeLog = loggers.CreateLogger(CubeLogs.Category);
    private static readonly TimeSpan HoldTokenLifetime = TimeSpan.FromSeconds(30);
    private static readonly JsonSerializerOptions Json = new(JsonSerializerDefaults.Web);

    // Setting names used by a binding stay flat: the host on Linux cannot resolve a name with "__"
    // ('%IotHub__EventsName%' does not resolve to a value) and never starts.
    [Function(nameof(DeviceEvents))]
    public async Task Run(
        [EventHubTrigger("%IotHubEventsName%", Connection = "IotHubEventsConnection", IsBatched = true)] EventData[] events,
        CancellationToken ct)
    {
        foreach (var data in events)
        {
            if (!data.SystemProperties.TryGetValue("iothub-connection-device-id", out var idObj) || idObj is not string deviceId)
            {
                continue;
            }

            try
            {
                await HandleAsync(deviceId, data.EventBody.ToString(), ct);
            }
            catch (Exception e) when (e is not OperationCanceledException)
            {
                log.LogError(e, "Event from {DeviceId} failed", deviceId);
            }
        }
    }

    public async Task HandleAsync(string deviceId, string json, CancellationToken ct)
    {
        using var doc = JsonDocument.Parse(json);
        var root = doc.RootElement;
        var type = root.GetProperty("type").GetString();
        if (type == "log")
        {
            // The cube's warnings and errors need no device record (ADR 0025).
            CubeLogs.Write(_cubeLog, deviceId, root);
            return;
        }

        var device = await store.GetAsync(deviceId, ct) ?? new DeviceRecord { RowKey = deviceId };
        var requestId = root.TryGetProperty("requestId", out var r) ? r.GetString() : null;

        switch (type)
        {
            case "lift":
                // The cube is awake; "while you were away" restarts when it is put down.
                break;

            case "put_down":
                device.AwaySince = DateTimeOffset.UtcNow;
                await store.UpsertAsync(device, ct);
                break;

            case "orientation":
                var paused = root.GetProperty("orientation").GetString() == "side";
                if (paused != device.AutoMergePaused)
                {
                    device.AutoMergePaused = paused;
                    await store.UpsertAsync(device, ct);
                    if (device.IsPaired)
                    {
                        await refresh.RunAsync(device, ct);
                    }
                }

                break;

            case "get_report":
                await ReplyReportAsync(device, requestId!, root.GetProperty("investigationId").GetString()!, ct);
                break;

            case "issue_hold_token":
                await ReplyHoldTokenAsync(device, requestId!, root.GetProperty("repo").GetString()!, root.GetProperty("number").GetInt32(), root.GetProperty("sha").GetString()!, ct);
                break;

            case "hold_merge":
                await MergeAsync(device, requestId!, root.GetProperty("repo").GetString()!, root.GetProperty("number").GetInt32(), root.GetProperty("sha").GetString()!, root.GetProperty("token").GetString()!, ct);
                break;

            default:
                log.LogWarning("Unknown event type {Type} from {DeviceId}", type, deviceId);
                break;
        }
    }

    private async Task ReplyReportAsync(DeviceRecord device, string requestId, string investigationId, CancellationToken ct)
    {
        try
        {
            var source = await sources.BlueboxAsync(device, ct);
            var report = await source.GetInvestigationAsync(investigationId, ct);
            if (report is null)
            {
                await twin.ReplyAsync(device.DeviceId, new { type = "error", requestId, message = "investigation not found" }, ct);
                return;
            }

            var tracking = ReportText.ParseTrackingIssue(report.TrackingIssue);
            await twin.ReplyAsync(device.DeviceId, new
            {
                type = "report",
                requestId,
                investigationId,
                title = report.Header.Title,
                entity = report.Header.EntityName,
                summary = ReportText.Excerpt(report.Summary),
                rootCause = ReportText.Excerpt(report.RootCause),
                recommendation = ReportText.Excerpt(report.Recommendation),
                trackingIssue = tracking,
                truncated = report.Truncated,
            }, ct);
        }
        catch (Exception e) when (e is not OperationCanceledException)
        {
            log.LogWarning(e, "get_report failed for {DeviceId}", device.DeviceId);
            await twin.ReplyAsync(device.DeviceId, new { type = "error", requestId, message = "source error" }, ct);
        }
    }

    private async Task ReplyHoldTokenAsync(DeviceRecord device, string requestId, string repo, int number, string sha, CancellationToken ct)
    {
        if (device.AutoMergePaused)
        {
            await twin.ReplyAsync(device.DeviceId, new { type = "hold_token", requestId, error = "paused" }, ct);
            return;
        }

        var check = await CheckMergeableAsync(device, repo, number, sha, ct);
        if (check.Error is not null)
        {
            await twin.ReplyAsync(device.DeviceId, new { type = "hold_token", requestId, error = check.Error }, ct);
            return;
        }

        var token = Convert.ToHexString(RandomNumberGenerator.GetBytes(16));
        var expiresAt = DateTimeOffset.UtcNow + HoldTokenLifetime;
        await store.PutHoldTokenAsync(new HoldToken { RowKey = token, DeviceId = device.DeviceId, Repo = repo, Number = number, Sha = sha, ExpiresAt = expiresAt }, ct);
        await twin.ReplyAsync(device.DeviceId, new { type = "hold_token", requestId, token, expiresAt }, ct);
    }

    private async Task MergeAsync(DeviceRecord device, string requestId, string repo, int number, string sha, string token, CancellationToken ct)
    {
        var hold = await store.TakeHoldTokenAsync(token, ct);
        if (hold is null || hold.DeviceId != device.DeviceId || hold.Repo != repo || hold.Number != number || hold.Sha != sha || hold.ExpiresAt < DateTimeOffset.UtcNow)
        {
            await twin.ReplyAsync(device.DeviceId, new { type = "merge_result", requestId, merged = false, error = "invalid or expired hold token" }, ct);
            return;
        }

        var check = await CheckMergeableAsync(device, repo, number, sha, ct);
        if (check.Error is not null)
        {
            await twin.ReplyAsync(device.DeviceId, new { type = "merge_result", requestId, merged = false, error = check.Error }, ct);
            return;
        }

        var (owner, name) = Split(repo);
        var merge = await check.Client!.PullRequest.Merge(owner, name, number, new MergePullRequest { Sha = sha, MergeMethod = PullRequestMergeMethod.Squash, CommitTitle = $"{check.Title} (#{number})" });
        if (merge.Merged)
        {
            await check.Client.Issue.Comment.Create(owner, name, number, $"Merged from Bluebox Cube by @{device.OwnerLogin}.");
            log.LogInformation("Merged {Repo}#{Number} for {DeviceId}", repo, number, device.DeviceId);
        }

        await twin.ReplyAsync(device.DeviceId, new { type = "merge_result", requestId, merged = merge.Merged, error = merge.Merged ? null : merge.Message }, ct);
        await refresh.RunAsync(device, ct);
    }

    private async Task<(GitHubClient? Client, string? Title, string? Error)> CheckMergeableAsync(DeviceRecord device, string repo, int number, string sha, CancellationToken ct)
    {
        if (!device.IsPaired)
        {
            return (null, null, "unknown_pr");
        }

        var auth = await sources.GitHubAuthAsync(ct);
        var client = await auth.ForInstallationAsync(device.GitHubInstallationId!.Value, ct);
        var (owner, name) = Split(repo);
        PullRequest pr;
        try
        {
            pr = await client.PullRequest.Get(owner, name, number);
        }
        catch (NotFoundException)
        {
            return (null, null, "unknown_pr");
        }

        if (!string.Equals(pr.Head.Sha, sha, StringComparison.OrdinalIgnoreCase))
        {
            return (null, null, "sha_mismatch");
        }

        if (pr.State.Value != ItemState.Open || pr.Draft || pr.MergeableState?.Value != MergeableState.Clean)
        {
            return (null, null, "not_ready");
        }

        return (client, pr.Title, null);
    }

    private static (string Owner, string Name) Split(string repo)
    {
        var parts = repo.Split('/', 2);
        return parts.Length == 2 ? (parts[0], parts[1]) : throw new ArgumentException($"repo must be owner/name, got '{repo}'", nameof(repo));
    }
}
