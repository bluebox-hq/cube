using System.ComponentModel.DataAnnotations;

namespace Cube.Functions.Infrastructure;

public sealed class IotHubOptions
{
    public const string Section = "IotHub";

    [Required]
    public string HostName { get; set; } = string.Empty;
}

public sealed class KeyVaultOptions
{
    public const string Section = "KeyVault";

    [Required]
    public Uri Uri { get; set; } = new("https://invalid.vault.azure.net/");
}

public sealed class GitHubOptions
{
    public const string Section = "GitHub";

    public string AppId { get; set; } = string.Empty;

    /// <summary>Logins whose issues and PRs count as "by Bluebox" (the Bluebox GitHub App bot, typically `bluebox[bot]`).</summary>
    public string[] BlueboxLogins { get; set; } = ["bluebox[bot]"];
}

public sealed class SourcesOptions
{
    public const string Section = "Sources";

    public Uri BlueboxMcpUrl { get; set; } = new("https://app.bluebox.ai/v1/mcp");

    public TimeSpan Timeout { get; set; } = TimeSpan.FromSeconds(10);
}

public sealed class PairingOptions
{
    public const string Section = "Pairing";

    public string TenantId { get; set; } = string.Empty;

    public TimeSpan CodeLifetime { get; set; } = TimeSpan.FromMinutes(10);
}
