namespace Cube.Functions.Infrastructure;

/// <summary>Key Vault secret names. Per-device secrets are suffixed with the device id.</summary>
public static class SecretNames
{
    public const string GitHubAppPrivateKey = "github-app-private-key";
    public const string GitHubWebhookSecret = "github-webhook-secret";

    public static string BlueboxToken(string deviceId) => $"bluebox-token-{deviceId}";

    public static string DynatraceUrl(string deviceId) => $"dynatrace-url-{deviceId}";

    public static string DynatraceCredential(string deviceId) => $"dynatrace-credential-{deviceId}";
}
