using Azure;
using Azure.Security.KeyVault.Secrets;
using Cube.Functions.Infrastructure;
using Xunit;

namespace Cube.Functions.Tests;

public sealed class VaultSecretsTests
{
    private const string Name = "pending-key-cube-0123456789ab";

    [Fact]
    public async Task A_new_name_is_written_once()
    {
        var vault = new FakeVault();

        await VaultSecrets.SetAsync(vault, Name, "key-1", CancellationToken.None, TimeSpan.Zero);

        Assert.Equal(["set"], vault.Calls);
        Assert.Equal("key-1", vault.Stored);
    }

    // After an approval (or an owner change) the secret is soft-deleted and its name stays reserved;
    // a cube that was reset and registers again must not be refused.
    [Fact]
    public async Task A_soft_deleted_name_is_recovered_and_overwritten()
    {
        var vault = new FakeVault { State = FakeVault.Deleted };

        await VaultSecrets.SetAsync(vault, Name, "key-2", CancellationToken.None, TimeSpan.Zero);

        Assert.Equal(["set", "recover", "set"], vault.Calls);
        Assert.Equal("key-2", vault.Stored);
    }

    // A claim deletes the pending key and the cube may say hello again seconds later, while Key Vault
    // is still deleting it: neither the write nor the recovery is possible yet.
    [Fact]
    public async Task A_delete_still_in_progress_is_waited_out()
    {
        var vault = new FakeVault { State = FakeVault.BeingDeleted, BusyFor = 2 };

        await VaultSecrets.SetAsync(vault, Name, "key-3", CancellationToken.None, TimeSpan.Zero);

        Assert.Equal(["set", "recover", "set", "recover", "set", "recover", "set"], vault.Calls);
        Assert.Equal("key-3", vault.Stored);
    }

    [Fact]
    public async Task A_name_that_stays_in_conflict_fails_after_a_few_attempts()
    {
        var vault = new FakeVault { State = FakeVault.BeingDeleted, BusyFor = int.MaxValue };

        var e = await Assert.ThrowsAsync<RequestFailedException>(() => VaultSecrets.SetAsync(vault, Name, "key-4", CancellationToken.None, TimeSpan.Zero));

        Assert.Equal(409, e.Status);
        Assert.Equal(5, vault.Calls.Count(c => c == "set"));
    }

    [Fact]
    public async Task Other_vault_failures_are_not_swallowed()
    {
        var vault = new FakeVault { Forbidden = true };

        var e = await Assert.ThrowsAsync<RequestFailedException>(() => VaultSecrets.SetAsync(vault, Name, "key-5", CancellationToken.None, TimeSpan.Zero));

        Assert.Equal(403, e.Status);
        Assert.Equal(["set"], vault.Calls);
    }

    private sealed class FakeVault : SecretClient
    {
        public const int Live = 0;
        public const int Deleted = 1;
        public const int BeingDeleted = 2;

        public int State { get; set; } = Live;

        /// <summary>How many recover calls still find the delete in progress.</summary>
        public int BusyFor { get; set; }

        public bool Forbidden { get; init; }

        public List<string> Calls { get; } = [];

        public string? Stored { get; private set; }

        public override Task<Response<KeyVaultSecret>> SetSecretAsync(string name, string value, CancellationToken cancellationToken = default)
        {
            Calls.Add("set");
            if (Forbidden)
            {
                throw new RequestFailedException(403, "Caller is not authorized to perform action on resource.");
            }

            if (State != Live)
            {
                throw new RequestFailedException(409, $"Secret {name} is currently in a deleted but recoverable state, and its name cannot be reused.");
            }

            Stored = value;
            return Task.FromResult(Response.FromValue(new KeyVaultSecret(name, value), null!));
        }

        public override Task<RecoverDeletedSecretOperation> StartRecoverDeletedSecretAsync(string name, CancellationToken cancellationToken = default)
        {
            Calls.Add("recover");
            if (State == BeingDeleted)
            {
                if (BusyFor-- > 0)
                {
                    throw new RequestFailedException(409, $"Secret {name} is currently being deleted.");
                }

                State = Deleted;
            }

            return Task.FromResult<RecoverDeletedSecretOperation>(new FakeRecovery(() => State = Live));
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
