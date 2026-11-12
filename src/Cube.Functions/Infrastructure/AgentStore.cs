using System.Security.Cryptography;
using System.Text;
using Azure;
using Azure.Data.Tables;
using Cube.Core.Projection;
using Cube.Core.Sources;
using Cube.Core.State;

namespace Cube.Functions.Infrastructure;

/// <summary>
/// The owner's Claude Code connection (ADR 0007): one row per owner holding the SHA-256 of the one valid hook
/// token. Replacing the token overwrites this row, so of two concurrent "Connect" requests only the last one's
/// token works.
/// </summary>
public sealed class HookOwnerRecord : ITableEntity
{
    public const string Partition = "hookowner";

    public string PartitionKey { get; set; } = Partition;

    /// <summary>Entra ID object id of the owner.</summary>
    public string RowKey { get; set; } = string.Empty;

    /// <summary>SHA-256 (hex) of the current token.</summary>
    public string TokenHash { get; set; } = string.Empty;

    public DateTimeOffset CreatedAt { get; set; }

    /// <summary>The last hook event accepted with the token.</summary>
    public DateTimeOffset? LastUsedAt { get; set; }

    public DateTimeOffset? Timestamp { get; set; }

    public ETag ETag { get; set; }
}

/// <summary>Index from a token hash to its owner. Only valid while the owner row names the same hash.</summary>
public sealed class HookTokenRecord : ITableEntity
{
    public const string Partition = "hooktoken";

    public string PartitionKey { get; set; } = Partition;

    /// <summary>SHA-256 (hex) of the token.</summary>
    public string RowKey { get; set; } = string.Empty;

    public string OwnerId { get; set; } = string.Empty;

    public DateTimeOffset? Timestamp { get; set; }

    public ETag ETag { get; set; }
}

/// <summary>
/// One Claude Code session after its last hook event. Partition = owner, row = hashed session id.
/// Holds exactly what the contract may carry, plus the hook's own time of the last applied event (for ordering).
/// </summary>
public sealed class ClaudeCodeSessionRecord : ITableEntity
{
    public string PartitionKey { get; set; } = string.Empty;

    public string RowKey { get; set; } = string.Empty;

    public string Project { get; set; } = string.Empty;

    public string State { get; set; } = string.Empty;

    public string? Detail { get; set; }

    /// <summary>ADR 0023: the session's title (shown on the cube), and the last prompt and answer (voice briefing only).</summary>
    public string? Title { get; set; }

    public string? Prompt { get; set; }

    public string? Answer { get; set; }

    public DateTimeOffset Since { get; set; }

    public DateTimeOffset UpdatedAt { get; set; }

    /// <summary>Milliseconds since the epoch on the laptop when the last applied event fired; 0 = unknown.</summary>
    public long EventAt { get; set; }

    public DateTimeOffset? Timestamp { get; set; }

    public ETag ETag { get; set; }

    public ClaudeCodeSession? ToSession() =>
        Enum.TryParse<AgentState>(State, out var state) ? new ClaudeCodeSession(RowKey, Project, state, Since, UpdatedAt, Detail, Title, Prompt, Answer) : null;

    public static ClaudeCodeSessionRecord From(string ownerId, ClaudeCodeSession session, long eventAt) => new()
    {
        PartitionKey = SessionPartition(ownerId),
        RowKey = session.Id,
        Project = session.Project,
        State = session.State.ToString(),
        Detail = session.Detail,
        Title = session.Title,
        Prompt = session.Prompt,
        Answer = session.Answer,
        Since = session.Since,
        UpdatedAt = session.UpdatedAt,
        EventAt = eventAt,
    };

    public static string SessionPartition(string ownerId) => "cc-" + ownerId;
}

/// <summary>Claude Code hook tokens and sessions, in their own table next to <see cref="DeviceStore"/>'s.</summary>
public sealed class AgentStore(TableServiceClient tables)
{
    private const string TableName = "agents";
    private const string TokenPrefix = "cubecc_";
    private const int Attempts = 4;

    private TableClient Table => tables.GetTableClient(TableName);

    public async Task EnsureCreatedAsync(CancellationToken ct) => await Table.CreateIfNotExistsAsync(ct);

    /// <summary>A fresh token: a fixed prefix (so a leaked one is recognisable) and 32 random bytes, base64url.</summary>
    public static string NewToken() =>
        TokenPrefix + Convert.ToBase64String(RandomNumberGenerator.GetBytes(32)).TrimEnd('=').Replace('+', '-').Replace('/', '_');

    public static string Hash(string token) => Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(token)));

    /// <summary>The session id as stored and sent to the cube: not the raw Claude Code id, and per owner.</summary>
    public static string SessionId(string ownerId, string sessionId) =>
        Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(ownerId + "\n" + sessionId)))[..16].ToLowerInvariant();

    public static bool LooksLikeToken(string? token) =>
        token is { Length: > 40 and < 100 } && token.StartsWith(TokenPrefix, StringComparison.Ordinal) && token.Skip(TokenPrefix.Length).All(c => char.IsAsciiLetterOrDigit(c) || c is '-' or '_');

    /// <summary>The owner of a valid token: its index row exists and the owner row still names it.</summary>
    public async Task<HookOwnerRecord?> FindOwnerAsync(string token, CancellationToken ct)
    {
        if (!LooksLikeToken(token))
        {
            return null;
        }

        var hash = Hash(token);
        var index = await GetAsync<HookTokenRecord>(HookTokenRecord.Partition, hash, ct);
        var owner = index is null ? null : await GetOwnerAsync(index.OwnerId, ct);
        return owner is not null && CryptographicOperations.FixedTimeEquals(Encoding.ASCII.GetBytes(owner.TokenHash), Encoding.ASCII.GetBytes(hash)) ? owner : null;
    }

    public Task<HookOwnerRecord?> GetOwnerAsync(string ownerId, CancellationToken ct) =>
        GetAsync<HookOwnerRecord>(HookOwnerRecord.Partition, ownerId, ct);

    /// <summary>Replaces the owner's token: the owner row is overwritten in one write, the old token stops working.</summary>
    public async Task<string> CreateTokenAsync(string ownerId, DateTimeOffset now, CancellationToken ct)
    {
        await EnsureCreatedAsync(ct);
        var token = NewToken();
        var hash = Hash(token);
        var previous = await GetOwnerAsync(ownerId, ct);
        await Table.UpsertEntityAsync(new HookTokenRecord { RowKey = hash, OwnerId = ownerId }, TableUpdateMode.Replace, ct);
        await Table.UpsertEntityAsync(new HookOwnerRecord { RowKey = ownerId, TokenHash = hash, CreatedAt = now }, TableUpdateMode.Replace, ct);
        if (previous is not null && previous.TokenHash != hash)
        {
            // Housekeeping only: the old index row is already powerless once the owner row moved on.
            await DeleteAsync(HookTokenRecord.Partition, previous.TokenHash, ETag.All, ct);
        }

        return token;
    }

    /// <summary>Revokes the owner's token and forgets their sessions.</summary>
    public async Task RevokeAsync(string ownerId, CancellationToken ct)
    {
        var owner = await GetOwnerAsync(ownerId, ct);
        await DeleteAsync(HookOwnerRecord.Partition, ownerId, ETag.All, ct);
        if (owner is not null)
        {
            await DeleteAsync(HookTokenRecord.Partition, owner.TokenHash, ETag.All, ct);
        }

        await foreach (var record in Table.QueryAsync<ClaudeCodeSessionRecord>(r => r.PartitionKey == ClaudeCodeSessionRecord.SessionPartition(ownerId), cancellationToken: ct))
        {
            await DeleteAsync(record.PartitionKey, record.RowKey, ETag.All, ct);
        }
    }

    /// <summary>Records the time of the last event without touching the token hash (a merge of one property).</summary>
    public async Task TouchOwnerAsync(string ownerId, DateTimeOffset now, CancellationToken ct)
    {
        try
        {
            var patch = new TableEntity(HookOwnerRecord.Partition, ownerId) { [nameof(HookOwnerRecord.LastUsedAt)] = now };
            await Table.UpdateEntityAsync(patch, ETag.All, TableUpdateMode.Merge, ct);
        }
        catch (RequestFailedException e) when (e.Status == 404)
        {
            // Revoked meanwhile.
        }
    }

    /// <summary>
    /// Applies a hook event to the stored session with optimistic concurrency: reads the row, lets
    /// <paramref name="apply"/> decide, and writes only if nobody wrote in between (otherwise reads again).
    /// An event older than the last applied one (<paramref name="eventAt"/>, laptop time) is dropped: hooks are
    /// sent in the background and can overtake each other.
    /// </summary>
    /// <returns>The session before and after, or null when the event was dropped as stale.</returns>
    public async Task<(ClaudeCodeSession? Before, ClaudeCodeSession? After)?> ApplyAsync(
        string ownerId, string id, long eventAt, Func<ClaudeCodeSession?, (ClaudeCodeEvents.Outcome Outcome, ClaudeCodeSession? Session)> apply, CancellationToken ct)
    {
        var partition = ClaudeCodeSessionRecord.SessionPartition(ownerId);
        for (var attempt = 1; ; attempt++)
        {
            var record = await GetAsync<ClaudeCodeSessionRecord>(partition, id, ct);
            if (record is not null && eventAt > 0 && record.EventAt > eventAt)
            {
                return null;
            }

            var before = record?.ToSession();
            var (outcome, after) = apply(before);
            try
            {
                switch (outcome)
                {
                    case ClaudeCodeEvents.Outcome.Update when record is null:
                        await Table.AddEntityAsync(ClaudeCodeSessionRecord.From(ownerId, after!, eventAt), ct);
                        break;
                    case ClaudeCodeEvents.Outcome.Update:
                        await Table.UpdateEntityAsync(ClaudeCodeSessionRecord.From(ownerId, after!, eventAt), record.ETag, TableUpdateMode.Replace, ct);
                        break;
                    case ClaudeCodeEvents.Outcome.Remove when record is not null:
                        await Table.DeleteEntityAsync(partition, id, record.ETag, ct);
                        break;
                    default:
                        break;
                }

                return (before, outcome == ClaudeCodeEvents.Outcome.Ignore ? before : after);
            }
            catch (RequestFailedException e) when (e.Status is 409 or 412 && attempt < Attempts)
            {
                // Another event for this session was written in between; decide again on the new row.
            }
        }
    }

    /// <summary>The owner's sessions of the last 24 h. Older rows are deleted on the way (retention, ADR 0007).</summary>
    public async Task<IReadOnlyList<ClaudeCodeSession>> ListSessionsAsync(string ownerId, DateTimeOffset now, CancellationToken ct)
    {
        var result = new List<ClaudeCodeSession>();
        await foreach (var record in Table.QueryAsync<ClaudeCodeSessionRecord>(r => r.PartitionKey == ClaudeCodeSessionRecord.SessionPartition(ownerId), cancellationToken: ct))
        {
            if (now - record.UpdatedAt >= AgentsProjection.Window || record.ToSession() is not { } session)
            {
                // With the row's ETag: a hook that refreshed the session meanwhile keeps it.
                await DeleteAsync(record.PartitionKey, record.RowKey, record.ETag, ct);
                continue;
            }

            result.Add(session);
        }

        return result;
    }

    private async Task<T?> GetAsync<T>(string partition, string row, CancellationToken ct)
        where T : class, ITableEntity
    {
        try
        {
            return (await Table.GetEntityAsync<T>(partition, row, cancellationToken: ct)).Value;
        }
        catch (RequestFailedException e) when (e.Status == 404)
        {
            return null;
        }
    }

    private async Task DeleteAsync(string partition, string row, ETag etag, CancellationToken ct)
    {
        try
        {
            await Table.DeleteEntityAsync(partition, row, etag, ct);
        }
        catch (RequestFailedException e) when (e.Status is 404 or 412)
        {
        }
    }
}
