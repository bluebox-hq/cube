using Azure;
using Azure.Security.KeyVault.Secrets;
using Cube.Functions.Infrastructure;
using Xunit;

namespace Cube.Functions.Tests;

public sealed class PendingDeviceKeysTests
{
    private const string Device = "cube-0123456789ab";
    private const string Name = "pending-key-cube-0123456789ab";

    [Fact]
    public async Task New_cube_stores_its_key_once()
    {
        var vault = new FakeVault();

        await PendingDeviceKeys.StoreAsync(vault, Device, "key-1", CancellationToken.None);

        Assert.Equal(["set " + Name], vault.Calls);
        Assert.Equal("key-1", vault.Stored);
    }

    // After an approval the secret is soft-deleted and its name stays reserved; a cube that was
    // reset and registers again must not be refused.
    [Fact]
    public async Task Reset_cube_recovers_the_soft_deleted_secret_and_stores_the_new_key()
    {
        var vault = new FakeVault { SoftDeleted = true };

        await PendingDeviceKeys.StoreAsync(vault, Device, "key-2", CancellationToken.None);

        Assert.Equal(["set " + Name, "recover " + Name, "set " + Name], vault.Calls);
        Assert.Equal("key-2", vault.Stored);
    }

    [Fact]
    public async Task Other_vault_failures_are_not_swallowed()
    {
        var vault = new FakeVault { Forbidden = true };

        var e = await Assert.ThrowsAsync<RequestFailedException>(() => PendingDeviceKeys.StoreAsync(vault, Device, "key-3", CancellationToken.None));

        Assert.Equal(403, e.Status);
        Assert.Equal(["set " + Name], vault.Calls);
    }

    private sealed class FakeVault : SecretClient
    {
        public bool SoftDeleted { get; set; }

        public bool Forbidden { get; init; }

        public List<string> Calls { get; } = [];

        public string? Stored { get; private set; }

        public override Task<Response<KeyVaultSecret>> SetSecretAsync(string name, string value, CancellationToken cancellationToken = default)
        {
            Calls.Add("set " + name);
            if (Forbidden)
            {
                throw new RequestFailedException(403, "Caller is not authorized to perform action on resource.");
            }

            if (SoftDeleted)
            {
                throw new RequestFailedException(409, $"Secret {name} is currently in a deleted but recoverable state, and its name cannot be reused.");
            }

            Stored = value;
            return Task.FromResult(Response.FromValue(new KeyVaultSecret(name, value), null!));
        }

        public override Task<RecoverDeletedSecretOperation> StartRecoverDeletedSecretAsync(string name, CancellationToken cancellationToken = default)
        {
            Calls.Add("recover " + name);
            return Task.FromResult<RecoverDeletedSecretOperation>(new FakeRecovery(() => SoftDeleted = false));
        }
    }

    private sealed class FakeRecovery(Action completed) : RecoverDeletedSecretOperation
    {
        public override ValueTask<Response<SecretProperties>> WaitForCompletionAsync(CancellationToken cancellationToken = default)
        {
            completed();
            return ValueTask.FromResult(Response.FromValue(new SecretProperties("recovered"), null!));
        }
    }
}
