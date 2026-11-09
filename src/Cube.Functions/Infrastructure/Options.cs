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

public sealed class PairingOptions
{
    public const string Section = "Pairing";

    public string TenantId { get; set; } = string.Empty;

    public TimeSpan CodeLifetime { get; set; } = TimeSpan.FromMinutes(10);
}
