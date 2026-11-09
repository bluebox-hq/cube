using Azure;
using Azure.Data.Tables;

namespace Cube.Functions.Infrastructure;

/// <summary>What the cloud knows about a cube that is not in the twin. Table storage, one row per device.</summary>
public sealed class DeviceRecord : ITableEntity
{
    public const string Partition = "device";

    public string PartitionKey { get; set; } = Partition;

    /// <summary>IoT Hub device id.</summary>
    public string RowKey { get; set; } = string.Empty;

    public string DeviceId => RowKey;

    /// <summary>Entra ID object id of the owner; null until paired.</summary>
    public string? OwnerId { get; set; }

    public string? OwnerLogin { get; set; }

    /// <summary>GitHub App installation that the cube reads from.</summary>
    public long? GitHubInstallationId { get; set; }

    public string? BlueboxWorkspaceId { get; set; }

    public string? BlueboxWorkspaceName { get; set; }

    public bool DynatraceConnected { get; set; }

    public DateTimeOffset AwaySince { get; set; } = DateTimeOffset.UtcNow;

    public bool AutoMergePaused { get; set; }

    public string? PairingCode { get; set; }

    public DateTimeOffset? PairingCodeExpiresAt { get; set; }

    /// <summary>SHA-256 (hex) of the key the cube's IoT Hub identity uses (self-registered cubes).</summary>
    public string? KeyHash { get; set; }

    /// <summary>SHA-256 (hex) of a key waiting for the owner's approval; the key itself waits in Key Vault.</summary>
    public string? PendingKeyHash { get; set; }

    /// <summary>True once the device identity exists in IoT Hub.</summary>
    public bool HubRegistered { get; set; }

    /// <summary>SHA-256 of the last twin patch written, so unchanged state costs no message.</summary>
    public string? LastTwinHash { get; set; }

    public DateTimeOffset? Timestamp { get; set; }

    public ETag ETag { get; set; }

    public bool IsPaired => OwnerId is not null && GitHubInstallationId is not null;
}

public sealed class HoldToken : ITableEntity
{
    public const string Partition = "hold";

    public string PartitionKey { get; set; } = Partition;

    public string RowKey { get; set; } = string.Empty;

    public string DeviceId { get; set; } = string.Empty;

    public string Repo { get; set; } = string.Empty;

    public int Number { get; set; }

    public string Sha { get; set; } = string.Empty;

    public DateTimeOffset ExpiresAt { get; set; }

    public DateTimeOffset? Timestamp { get; set; }

    public ETag ETag { get; set; }
}

/// <summary>Reading one device record; the seam the device-authenticated endpoints are tested through.</summary>
public interface IDeviceRecords
{
    Task<DeviceRecord?> GetAsync(string deviceId, CancellationToken ct);
}

public sealed class DeviceStore(TableServiceClient tables) : IDeviceRecords
{
    private const string TableName = "cube";

    private TableClient Table => tables.GetTableClient(TableName);

    public async Task EnsureCreatedAsync(CancellationToken ct) => await Table.CreateIfNotExistsAsync(ct);

    public async Task<DeviceRecord?> GetAsync(string deviceId, CancellationToken ct)
    {
        try
        {
            return (await Table.GetEntityAsync<DeviceRecord>(DeviceRecord.Partition, deviceId, cancellationToken: ct)).Value;
        }
        catch (RequestFailedException e) when (e.Status == 404)
        {
            return null;
        }
    }

    public async Task<IReadOnlyList<DeviceRecord>> ListPairedAsync(CancellationToken ct)
    {
        var result = new List<DeviceRecord>();
        await foreach (var record in Table.QueryAsync<DeviceRecord>(r => r.PartitionKey == DeviceRecord.Partition, cancellationToken: ct))
        {
            if (record.IsPaired)
            {
                result.Add(record);
            }
        }

        return result;
    }

    public async Task<IReadOnlyList<DeviceRecord>> ListByInstallationAsync(long installationId, CancellationToken ct)
    {
        var all = await ListPairedAsync(ct);
        return all.Where(d => d.GitHubInstallationId == installationId).ToList();
    }

    public async Task<DeviceRecord?> FindByPairingCodeAsync(string code, CancellationToken ct)
    {
        await foreach (var record in Table.QueryAsync<DeviceRecord>(r => r.PartitionKey == DeviceRecord.Partition && r.PairingCode == code, cancellationToken: ct))
        {
            return record;
        }

        return null;
    }

    public Task UpsertAsync(DeviceRecord record, CancellationToken ct) => Table.UpsertEntityAsync(record, TableUpdateMode.Replace, ct);

    public Task PutHoldTokenAsync(HoldToken token, CancellationToken ct) => Table.UpsertEntityAsync(token, TableUpdateMode.Replace, ct);

    public async Task<HoldToken?> TakeHoldTokenAsync(string token, CancellationToken ct)
    {
        try
        {
            var entity = (await Table.GetEntityAsync<HoldToken>(HoldToken.Partition, token, cancellationToken: ct)).Value;
            await Table.DeleteEntityAsync(HoldToken.Partition, token, entity.ETag, ct);
            return entity;
        }
        catch (RequestFailedException e) when (e.Status is 404 or 412)
        {
            return null;
        }
    }
}
