namespace Cube.Functions.Infrastructure;

/// <summary>
/// Key Vault secret names. Per-device secrets are suffixed with the device id and win over the
/// install-level ones that <c>scripts/deploy.sh</c> stores once for the whole cloud.
/// </summary>
public static class SecretNames
{
    public const string InstallBlueboxToken = "bluebox-token";
    public const string InstallDynatraceUrl = "dynatrace-url";
    public const string InstallDynatraceCredential = "dynatrace-credential";

    public const string GitHubAppPrivateKey = "github-app-private-key";
    public const string GitHubWebhookSecret = "github-webhook-secret";

    public static string BlueboxToken(string deviceId) => $"bluebox-token-{deviceId}";

    public static string DynatraceUrl(string deviceId) => $"dynatrace-url-{deviceId}";

    public static string DynatraceCredential(string deviceId) => $"dynatrace-credential-{deviceId}";

    /// <summary>The key a self-registering cube generated, kept until the owner approves it.</summary>
    public static string PendingDeviceKey(string deviceId) => $"pending-key-{deviceId}";
}
