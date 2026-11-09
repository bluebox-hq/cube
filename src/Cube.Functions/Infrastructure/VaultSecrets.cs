using Azure;
using Azure.Security.KeyVault.Secrets;

namespace Cube.Functions.Infrastructure;

/// <summary>
/// Writes to Key Vault that survive soft delete. Deleting a secret keeps its name reserved for the
/// vault's retention period ("deleted but recoverable"), and every per-device secret here is deleted
/// at some point: the pending key on approval, the per-device credentials when a cube changes owner.
/// Writing such a name again answers 409, so a reset or re-paired cube would be refused.
/// </summary>
public static class VaultSecrets
{
    private const int Attempts = 5;

    /// <summary>
    /// Sets the secret. On 409 the deleted secret is recovered and the value is written as a new
    /// version. A delete or recovery still in progress (also 409, or 404 once it is done) is waited
    /// out a few times. Works with or without purge protection; needs recover on <c>secrets/*</c>.
    /// Recovery brings back the old versions too; only the latest is ever read.
    /// </summary>
    public static async Task SetAsync(SecretClient secrets, string name, string value, CancellationToken ct, TimeSpan? retryDelay = null)
    {
        ArgumentNullException.ThrowIfNull(secrets);
        var delay = retryDelay ?? TimeSpan.FromSeconds(2);
        for (var attempt = 1; ; attempt++)
        {
            try
            {
                await secrets.SetSecretAsync(name, value, ct);
                return;
            }
            catch (RequestFailedException e) when (e.Status == 409 && attempt < Attempts)
            {
            }

            try
            {
                var recovery = await secrets.StartRecoverDeletedSecretAsync(name, ct);
                await recovery.WaitForCompletionAsync(ct);
            }
            catch (RequestFailedException e) when ((e.Status == 409 || e.Status == 404) && attempt < Attempts)
            {
                // 409: still being deleted, or another request is recovering it. 404: nothing
                // deleted under that name any more. Either way, try the write again shortly.
                await Task.Delay(delay, ct);
            }
        }
    }
}
