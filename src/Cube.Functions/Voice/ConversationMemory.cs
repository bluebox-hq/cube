using System.Text.RegularExpressions;
using Cube.Core.Voice;

namespace Cube.Functions.Voice;

/// <summary>
/// The last few turns of one conversation with a cube (ADR 0009), so that a follow-up question ("and the other
/// one?") can be understood. Held in this Functions instance's memory only: never written to storage or logged,
/// gone <see cref="IdleTimeout"/> after the last turn, when the instance stops, or when another instance takes
/// the next question (that question is then answered on its own).
/// </summary>
public sealed partial class ConversationMemory : IDisposable
{
    /// <summary>Turns kept per conversation; older ones are dropped first.</summary>
    public const int MaxTurns = 6;

    /// <summary>Conversations kept at once across all cubes; the least recently used goes first.</summary>
    public const int MaxConversations = 64;

    /// <summary>A conversation nobody added to for this long is forgotten.</summary>
    public static readonly TimeSpan IdleTimeout = TimeSpan.FromMinutes(3);

    private readonly TimeProvider time;

    private readonly Dictionary<(string Device, string Conversation), Entry> entries = [];

    private readonly ITimer expirationTimer;

    private bool disposed;

    public ConversationMemory(TimeProvider time)
    {
        this.time = time;
        expirationTimer = time.CreateTimer(
            _ => ExpireScheduled(), null, Timeout.InfiniteTimeSpan, Timeout.InfiniteTimeSpan);
    }

    public void Dispose()
    {
        lock (entries)
        {
            disposed = true;
            expirationTimer.Dispose();
        }
    }

    /// <summary>The <c>X-Cube-Conversation</c> header: 8 to 64 letters, digits or dashes; anything else is ignored.</summary>
    public static bool IsValidId(string? id) => id is not null && ConversationId().IsMatch(id);

    /// <summary>The earlier turns, oldest first; empty for a new, expired or unknown conversation.</summary>
    public IReadOnlyList<ConversationTurn> History(string deviceId, string conversationId)
    {
        lock (entries)
        {
            Expire();
            ScheduleExpiration();
            return entries.TryGetValue((deviceId, conversationId), out var entry) ? [.. entry.Turns] : [];
        }
    }

    public void Remember(string deviceId, string conversationId, ConversationTurn turn)
    {
        lock (entries)
        {
            Expire();
            var key = (deviceId, conversationId);
            if (!entries.TryGetValue(key, out var entry))
            {
                if (entries.Count >= MaxConversations)
                {
                    entries.Remove(entries.MinBy(e => e.Value.At).Key);
                }

                entry = new Entry();
                entries[key] = entry;
            }

            entry.Turns.Enqueue(turn);
            while (entry.Turns.Count > MaxTurns)
            {
                entry.Turns.Dequeue();
            }

            entry.At = time.GetUtcNow();
            ScheduleExpiration();
        }
    }

    private void ExpireScheduled()
    {
        lock (entries)
        {
            if (disposed)
            {
                return;
            }

            Expire();
            ScheduleExpiration();
        }
    }

    private void Expire()
    {
        var now = time.GetUtcNow();
        foreach (var key in entries.Where(e => now - e.Value.At >= IdleTimeout).Select(e => e.Key).ToList())
        {
            entries.Remove(key);
        }
    }

    private void ScheduleExpiration()
    {
        if (disposed)
        {
            return;
        }

        if (entries.Count == 0)
        {
            expirationTimer.Change(Timeout.InfiniteTimeSpan, Timeout.InfiniteTimeSpan);
            return;
        }

        var due = entries.Min(e => e.Value.At + IdleTimeout) - time.GetUtcNow();
        expirationTimer.Change(due > TimeSpan.Zero ? due : TimeSpan.Zero, Timeout.InfiniteTimeSpan);
    }

    [GeneratedRegex("^[A-Za-z0-9-]{8,64}$")]
    private static partial Regex ConversationId();

    private sealed class Entry
    {
        public Queue<ConversationTurn> Turns { get; } = new();

        public DateTimeOffset At { get; set; }
    }
}
