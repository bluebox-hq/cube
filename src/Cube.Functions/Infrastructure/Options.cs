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

    /// <summary>Show the Copilot coding agent's work in the coding agents context (ADR 0007). Off: `copilot = not_connected`.</summary>
    public bool CopilotDetection { get; set; } = true;

    /// <summary>
    /// Logins of the Copilot coding agent as author of its pull requests and as issue assignee. GitHub documents
    /// `copilot-swe-agent[bot]` for assigning issues through REST; `Copilot` is how the agent is shown on github.com.
    /// Configurable because GitHub does not document the author login of its pull requests.
    /// </summary>
    public string[] CopilotLogins { get; set; } = ["Copilot", "copilot-swe-agent[bot]", "copilot-swe-agent"];

    /// <summary>How often the timer re-reads Copilot work; webhooks refresh it at once.</summary>
    public TimeSpan CopilotPollInterval { get; set; } = TimeSpan.FromMinutes(5);
}

public sealed class SourcesOptions
{
    public const string Section = "Sources";

    public Uri BlueboxMcpUrl { get; set; } = new("https://app.bluebox.ai/v1/mcp");

    public TimeSpan Timeout { get; set; } = TimeSpan.FromSeconds(10);
}

/// <summary>
/// Install-time defaults collected by <c>scripts/deploy.sh</c>, used when a pairing does not
/// override them. Non-secret only; the matching secrets are install-level Key Vault entries
/// (<see cref="SecretNames.InstallBlueboxToken"/>, ...). They belong to the account that ran the
/// install (<see cref="ObjectId"/>): only that account may pair a cube with them, and only that
/// account's cubes read the install-level secrets. Anyone else in the tenant pairs with their own
/// token and installation, as before.
/// </summary>
public sealed class OwnerOptions
{
    public const string Section = "Owner";

    /// <summary>Entra ID object id of the account that ran <c>scripts/deploy.sh</c>; empty = no defaults for anyone.</summary>
    public string ObjectId { get; set; } = string.Empty;

    public string GitHubLogin { get; set; } = string.Empty;

    public long GitHubInstallationId { get; set; }

    public string BlueboxWorkspaceId { get; set; } = string.Empty;

    public string BlueboxWorkspaceName { get; set; } = string.Empty;

    public bool HasGitHub => GitHubInstallationId > 0 && GitHubLogin.Length > 0;

    /// <summary>True when <paramref name="objectId"/> is the install owner. Never true without a configured owner.</summary>
    public bool IsOwner(string? objectId) =>
        ObjectId.Length > 0 && string.Equals(ObjectId, objectId, StringComparison.OrdinalIgnoreCase);
}

/// <summary>Where firmware updates come from (ADR 0006, <c>contracts/firmware.md</c>).</summary>
public sealed class FirmwareOptions
{
    public const string Section = "Firmware";

    /// <summary>One OTA slot in <c>firmware/partitions.csv</c> (0x600000); a larger image cannot be written.</summary>
    public const long MaxImageBytes = 0x600000;

    /// <summary><c>owner/repo</c> whose releases are offered to the cubes.</summary>
    public string Repository { get; set; } = "pawel-siwek/bluebox-cube";

    /// <summary>GitHub App installation that covers <see cref="Repository"/>; 0 = <see cref="OwnerOptions.GitHubInstallationId"/>.</summary>
    public long InstallationId { get; set; }

    public TimeSpan CacheFor { get; set; } = TimeSpan.FromMinutes(5);

    /// <summary>
    /// Deadline for reading the whole release list (every page) and a SHA256SUMS, body included:
    /// <c>HttpClient.Timeout</c> stops at the headers, and the release list is read under a lock.
    /// </summary>
    public TimeSpan GitHubTimeout { get; set; } = TimeSpan.FromSeconds(30);

    /// <summary>Longest wait for the next bytes of an image from GitHub.</summary>
    public TimeSpan ImageIdleTimeout { get; set; } = TimeSpan.FromSeconds(30);

    /// <summary>
    /// Deadline for one image download, GitHub to cube. 10 minutes for at most 6 MB is 10 KB/s on average,
    /// well under what a cube on Wi-Fi writes to flash; a cube that is cut off resumes with <c>Range</c>.
    /// </summary>
    public TimeSpan ImageTimeout { get; set; } = TimeSpan.FromMinutes(10);
}

public sealed class PairingOptions
{
    public const string Section = "Pairing";

    public string TenantId { get; set; } = string.Empty;

    public TimeSpan CodeLifetime { get; set; } = TimeSpan.FromMinutes(10);
}
