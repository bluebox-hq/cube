using Cube.Functions.Infrastructure;
using Microsoft.Azure.Functions.Worker;
using Microsoft.Extensions.Logging;

namespace Cube.Functions.Functions;

public sealed class PollTimer(DeviceStore store, AgentStore agents, BriefingStore briefings, Refresh refresh, ILogger<PollTimer> log)
{
    /// <summary>Every minute: refresh every paired cube. Bluebox has no webhooks (L5), so this is the Bluebox clock.</summary>
    [Function(nameof(PollTimer))]
    public async Task Run([TimerTrigger("0 * * * * *")] TimerInfo timer, CancellationToken ct)
    {
        await store.EnsureCreatedAsync(ct);
        await agents.EnsureCreatedAsync(ct);
        await briefings.EnsureCreatedAsync(ct);
        var devices = await store.ListPairedAsync(ct);
        log.LogInformation("Polling {Count} paired cube(s)", devices.Count);
        foreach (var device in devices)
        {
            // One cube that cannot be refreshed (twin write, projection) must not stop the others.
            try
            {
                await refresh.RunAsync(device, ct);
            }
            catch (Exception e) when (!(e is OperationCanceledException && ct.IsCancellationRequested))
            {
                log.LogError(e, "Refresh failed for {DeviceId}", device.DeviceId);
            }
        }
    }
}
