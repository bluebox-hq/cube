using System.Collections.Concurrent;
using System.Text.Json;
using Cube.Core.State;
using Microsoft.Azure.Devices;

namespace Cube.Functions.Voice;

/// <summary>The cube's current projected state, as its twin holds it (<c>properties.desired.cube</c>).</summary>
public interface ICubeStateReader
{
    /// <summary>Null when the twin has no state yet or it cannot be read as the contract.</summary>
    Task<CubeState?> GetAsync(string deviceId, CancellationToken ct);
}

/// <summary>
/// Reads the twin: it is what the cube shows, on every Functions instance (the last-good cache of
/// <c>Refresh</c> lives in one instance's memory only).
/// </summary>
public sealed class TwinStateReader(RegistryManager registry) : ICubeStateReader
{
    public async Task<CubeState?> GetAsync(string deviceId, CancellationToken ct)
    {
        var twin = await registry.GetTwinAsync(deviceId, ct);
        if (twin?.Properties.Desired is not { } desired || !desired.Contains("cube"))
        {
            return null;
        }

        try
        {
            object? cube = desired["cube"]; // a Newtonsoft JObject; ToString() is its JSON
            return cube is null ? null : CubeStateJson.Deserialize(cube.ToString() ?? "null");
        }
        catch (Exception e) when (e is JsonException or NotSupportedException or InvalidOperationException or KeyNotFoundException)
        {
            return null;
        }
    }
}

/// <summary>
/// One question at a time per cube and at most <see cref="VoiceOptions.RequestsPerHour"/> an hour, per Functions
/// instance. A cost cap against a stuck touch or a loop, not an exact quota.
/// </summary>
public sealed class VoiceLimiter(TimeProvider time)
{
    private readonly ConcurrentDictionary<string, Window> windows = new();

    /// <summary>A lease to dispose when the answer is sent; null when the cube must wait.</summary>
    public IDisposable? TryEnter(string deviceId, int perHour)
    {
        var window = windows.GetOrAdd(deviceId, _ => new Window());
        var now = time.GetUtcNow();
        lock (window)
        {
            while (window.Starts.Count > 0 && now - window.Starts.Peek() >= TimeSpan.FromHours(1))
            {
                window.Starts.Dequeue();
            }

            if (window.Busy || window.Starts.Count >= perHour)
            {
                return null;
            }

            window.Busy = true;
            window.Starts.Enqueue(now);
        }

        return new Lease(window);
    }

    private sealed class Window
    {
        public Queue<DateTimeOffset> Starts { get; } = new();

        public bool Busy { get; set; }
    }

    private sealed class Lease(Window window) : IDisposable
    {
        private int disposed;

        public void Dispose()
        {
            if (Interlocked.Exchange(ref disposed, 1) == 0)
            {
                lock (window)
                {
                    window.Busy = false;
                }
            }
        }
    }
}
