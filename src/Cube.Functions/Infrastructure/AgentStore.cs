using System.Security.Cryptography;
using System.Text;
using Azure;
using Azure.Data.Tables;
using Cube.Core.Sources;
using Cube.Core.State;

namespace Cube.Functions.Infrastructure;

/// <summary>A Claude Code hook token (ADR 0007). Only its SHA-256 is stored, like a device key.</summary>
public sealed class HookTokenRecord : ITableEntity
{
    public const string Partition = "hooktoken";

    public string PartitionKey { get; set; } = Partition;

    /// <summary>SHA-256 (hex) of the token.</summary>
    public string RowKey { get; set; } = string.Empty;

    /// <summary>Entra ID object id of the owner the token belongs to.</summary>
    public string OwnerId { get; set; } = string.Empty;

    public DateTimeOffset CreatedAt { get; set; }

    /// <summary>The last hook event accepted with this token.</summary>
    public DateTimeOffset? LastUsedAt { get; set; }

    public DateTimeOffset? Timestamp { get; set; }

    public ETag ETag { get; set; }
}

/// <summary>
/// One Claude Code session after its last hook event. Partition = owner, row = hashed session id.
/// Holds exactly what the contract may carry; nothing from the hook payload beyond it.
/// </summary>
public sealed class ClaudeCodeSessionRecord : ITableEntity
{
    public string PartitionKey { get; set; } = string.Empty;

    public string RowKey { get; set; } = string.Empty;

    public string Project { get; set; } = string.Empty;

    public string State { get; set; } = string.Empty;

    public string? Detail { get; set; }

    public DateTimeOffset Since { get; set; }

    public DateTimeOffset UpdatedAt { get; set; }

    public DateTimeOffset? Timestamp { get; set; }

    public ETag ETag { get; set; }

    public ClaudeCodeSession? ToSession() =>
        Enum.TryParse<AgentState>(State, out var state) ? new ClaudeCodeSession(RowKey, Project, state, Since, UpdatedAt, Detail) : null;

    public static ClaudeCodeSessionRecord From(string ownerId, ClaudeCodeSession session) => new()
    {
        PartitionKey = SessionPartition(ownerId),
        RowKey = session.Id,
        Project = session.Project,
        State = session.State.ToString(),
        Detail = session.Detail,
        Since = session.Since,
        UpdatedAt = session.UpdatedAt,
    };

    public static string SessionPartition(string ownerId) => "cc-" + ownerId;
}

/// <summary>Claude Code hook tokens and sessions, in their own table next to <see cref="DeviceStore"/>'s.</summary>
public sealed class AgentStore(TableServiceClient tables)
{
    private const string TableName = "agents";
    private const string TokenPrefix = "cubecc_";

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

    public async Task<HookTokenRecord?> FindTokenAsync(string token, CancellationToken ct)
    {
        if (!LooksLikeToken(token))
        {
            return null;
        }

        try
        {
            return (await Table.GetEntityAsync<HookTokenRecord>(HookTokenRecord.Partition, Hash(token), cancellationToken: ct)).Value;
        }
        catch (RequestFailedException e) when (e.Status == 404)
        {
            return null;
        }
    }

    public async Task<IReadOnlyList<HookTokenRecord>> ListTokensAsync(string ownerId, CancellationToken ct)
    {
        var result = new List<HookTokenRecord>();
        await foreach (var record in Table.QueryAsync<HookTokenRecord>(r => r.PartitionKey == HookTokenRecord.Partition && r.OwnerId == ownerId, cancellationToken: ct))
        {
            result.Add(record);
        }

        return result;
    }

    /// <summary>Replaces the owner's token: one token per owner, the old one stops working at once.</summary>
    public async Task<string> CreateTokenAsync(string ownerId, DateTimeOffset now, CancellationToken ct)
    {
        await EnsureCreatedAsync(ct);
        await DeleteTokensAsync(ownerId, ct);
        var token = NewToken();
        await Table.AddEntityAsync(new HookTokenRecord { RowKey = Hash(token), OwnerId = ownerId, CreatedAt = now }, ct);
        return token;
    }

    /// <summary>Revokes the owner's token and forgets their sessions.</summary>
    public async Task RevokeAsync(string ownerId, CancellationToken ct)
    {
        await DeleteTokensAsync(ownerId, ct);
        await foreach (var record in Table.QueryAsync<ClaudeCodeSessionRecord>(r => r.PartitionKey == ClaudeCodeSessionRecord.SessionPartition(ownerId), cancellationToken: ct))
        {
            await DeleteAsync(record.PartitionKey, record.RowKey, ct);
        }
    }

    public Task TouchTokenAsync(HookTokenRecord token, DateTimeOffset now, CancellationToken ct)
    {
        token.LastUsedAt = now;
        return Table.UpdateEntityAsync(token, ETag.All, TableUpdateMode.Replace, ct);
    }

    public async Task<ClaudeCodeSession?> GetSessionAsync(string ownerId, string id, CancellationToken ct)
    {
        try
        {
            return (await Table.GetEntityAsync<ClaudeCodeSessionRecord>(ClaudeCodeSessionRecord.SessionPartition(ownerId), id, cancellationToken: ct)).Value.ToSession();
        }
        catch (RequestFailedException e) when (e.Status == 404)
        {
            return null;
        }
    }

    public Task PutSessionAsync(string ownerId, ClaudeCodeSession session, CancellationToken ct) =>
        Table.UpsertEntityAsync(ClaudeCodeSessionRecord.From(ownerId, session), TableUpdateMode.Replace, ct);

    public Task DeleteSessionAsync(string ownerId, string id, CancellationToken ct) =>
        DeleteAsync(ClaudeCodeSessionRecord.SessionPartition(ownerId), id, ct);

    /// <summary>The owner's sessions of the last 24 h. Older rows are deleted on the way (retention, ADR 0007).</summary>
    public async Task<IReadOnlyList<ClaudeCodeSession>> ListSessionsAsync(string ownerId, DateTimeOffset now, CancellationToken ct)
    {
        var result = new List<ClaudeCodeSession>();
        await foreach (var record in Table.QueryAsync<ClaudeCodeSessionRecord>(r => r.PartitionKey == ClaudeCodeSessionRecord.SessionPartition(ownerId), cancellationToken: ct))
        {
            if (now - record.UpdatedAt >= Core.Projection.AgentsProjection.Window || record.ToSession() is not { } session)
            {
                await DeleteAsync(record.PartitionKey, record.RowKey, ct);
                continue;
            }

            result.Add(session);
        }

        return result;
    }

    private async Task DeleteTokensAsync(string ownerId, CancellationToken ct)
    {
        foreach (var record in await ListTokensAsync(ownerId, ct))
        {
            await DeleteAsync(record.PartitionKey, record.RowKey, ct);
        }
    }

    private async Task DeleteAsync(string partition, string row, CancellationToken ct)
    {
        try
        {
            await Table.DeleteEntityAsync(partition, row, ETag.All, ct);
        }
        catch (RequestFailedException e) when (e.Status == 404)
        {
        }
    }
}
