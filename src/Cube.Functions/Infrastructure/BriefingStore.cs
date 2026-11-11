using Azure;
using Azure.Data.Tables;

namespace Cube.Functions.Infrastructure;

/// <summary>
/// The voice briefing of one cube (ADR 0011): the text <see cref="Core.Voice.VoiceBriefing"/> built at the last
/// refresh, with the pairing it was built for. One row per cube, overwritten by every refresh.
/// </summary>
public sealed class BriefingRecord : ITableEntity
{
    public const string Partition = "briefing";

    public string PartitionKey { get; set; } = Partition;

    /// <summary>The device id.</summary>
    public string RowKey { get; set; } = string.Empty;

    public string Text { get; set; } = string.Empty;

    /// <summary>When the refresh read the sources the text was built from.</summary>
    public DateTimeOffset BuiltAt { get; set; }

    // The pairing the text belongs to, as LastGoodCache keys it: a cube paired again must not hear the old owner's data.
    public string? OwnerId { get; set; }

    public string? OwnerLogin { get; set; }

    public long? GitHubInstallationId { get; set; }

    public string? BlueboxWorkspaceId { get; set; }

    public DateTimeOffset? Timestamp { get; set; }

    public ETag ETag { get; set; }

    /// <summary>Built for the cube's current pairing.</summary>
    public bool IsFor(DeviceRecord device) =>
        RowKey == device.DeviceId && OwnerId == device.OwnerId && OwnerLogin == device.OwnerLogin
        && GitHubInstallationId == device.GitHubInstallationId && BlueboxWorkspaceId == device.BlueboxWorkspaceId;

    public static BriefingRecord For(DeviceRecord device, string text, DateTimeOffset builtAt) => new()
    {
        RowKey = device.DeviceId,
        Text = text,
        BuiltAt = builtAt,
        OwnerId = device.OwnerId,
        OwnerLogin = device.OwnerLogin,
        GitHubInstallationId = device.GitHubInstallationId,
        BlueboxWorkspaceId = device.BlueboxWorkspaceId,
    };
}

/// <summary>The voice endpoint's view of the briefings.</summary>
public interface IBriefingReader
{
    /// <summary>The cube's briefing, or null when there is none.</summary>
    Task<BriefingRecord?> GetAsync(string deviceId, CancellationToken ct);
}

/// <summary>Voice briefings, in their own table next to <see cref="DeviceStore"/>'s and <see cref="AgentStore"/>'s.</summary>
public sealed class BriefingStore(TableServiceClient tables) : IBriefingReader
{
    private const string TableName = "briefings";

    private TableClient Table => tables.GetTableClient(TableName);

    public async Task EnsureCreatedAsync(CancellationToken ct) => await Table.CreateIfNotExistsAsync(ct);

    public async Task SaveAsync(BriefingRecord record, CancellationToken ct) =>
        await Table.UpsertEntityAsync(record, TableUpdateMode.Replace, ct);

    public async Task<BriefingRecord?> GetAsync(string deviceId, CancellationToken ct)
    {
        try
        {
            return (await Table.GetEntityAsync<BriefingRecord>(BriefingRecord.Partition, deviceId, cancellationToken: ct)).Value;
        }
        catch (RequestFailedException e) when (e.Status == 404)
        {
            // No row yet, or no table yet (the first poll creates it).
            return null;
        }
    }
}
