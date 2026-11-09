using System.Collections.Concurrent;
using Cube.Functions.Infrastructure;

namespace Cube.Functions.Functions;

/// <summary>
/// The last good snapshot of every source, per device and pairing (contracts/sources.md: "last good state
/// kept with its timestamp"). In memory only: a restarted host starts empty.
/// </summary>
public sealed class LastGoodCache
{
    private readonly ConcurrentDictionary<Key, (object Value, DateTimeOffset At)> entries = new();

    /// <summary>Keeps <paramref name="value"/> unless a newer read is already kept: timer and webhook refreshes can overlap.</summary>
    public void Remember<T>(DeviceRecord device, string source, T value, DateTimeOffset at)
        where T : class =>
        entries.AddOrUpdate(Key.For(device, source), (value, at), (_, existing) => existing.At > at ? existing : (value, at));

    public bool TryGet<T>(DeviceRecord device, string source, out T value, out DateTimeOffset at)
        where T : class
    {
        if (entries.TryGetValue(Key.For(device, source), out var entry) && entry.Value is T kept)
        {
            (value, at) = (kept, entry.At);
            return true;
        }

        (value, at) = (null!, default);
        return false;
    }

    /// <summary>
    /// Everything that decides whose data a source returns: after a new owner, login, installation or workspace
    /// the old snapshot is never used. An in-flight read from the old pairing writes under the old key.
    /// </summary>
    private readonly record struct Key(string DeviceId, string Source, string? OwnerId, string? OwnerLogin, long? GitHubInstallationId, string? BlueboxWorkspaceId)
    {
        public static Key For(DeviceRecord device, string source) =>
            new(device.DeviceId, source, device.OwnerId, device.OwnerLogin, device.GitHubInstallationId, device.BlueboxWorkspaceId);
    }
}
