using Azure;
using Azure.Security.KeyVault.Secrets;

namespace Cube.Functions.Infrastructure;

/// <summary>
/// The key a self-registering cube generated, parked in Key Vault until the owner approves it.
/// </summary>
public static class PendingDeviceKeys
{
    /// <summary>
    /// Stores the key. Approval deletes the secret, and a vault with soft delete keeps the name
    /// reserved for days ("deleted but recoverable"), so a cube that was reset and registers again
    /// would be refused. In that case the old secret is recovered and gets a new version.
    /// </summary>
    public static async Task StoreAsync(SecretClient secrets, string deviceId, string key, CancellationToken ct)
    {
        ArgumentNullException.ThrowIfNull(secrets);
        var name = SecretNames.PendingDeviceKey(deviceId);
        try
        {
            await secrets.SetSecretAsync(name, key, ct);
        }
        catch (RequestFailedException e) when (e.Status == 409)
        {
            var recovery = await secrets.StartRecoverDeletedSecretAsync(name, ct);
            await recovery.WaitForCompletionAsync(ct);
            await secrets.SetSecretAsync(name, key, ct);
        }
    }
}
