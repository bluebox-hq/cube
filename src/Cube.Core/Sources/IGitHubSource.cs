namespace Cube.Core.Sources;

/// <summary>GitHub App view of the connected repositories. Always available once paired.</summary>
public interface IGitHubSource
{
    Task<IReadOnlyList<GitHubPullRequest>> ListOpenPullRequestsAsync(CancellationToken cancellationToken);

    Task<IReadOnlyList<GitHubIssue>> ListIssuesForUserAsync(CancellationToken cancellationToken);

    Task<GitHubHistory> GetHistoryAsync(int days, CancellationToken cancellationToken);

    /// <summary>
    /// Copilot coding-agent work updated since <paramref name="since"/> (ADR 0007): pull requests opened by one of
    /// <paramref name="copilotLogins"/> and open issues assigned to one of them.
    /// </summary>
    Task<CopilotSnapshot> ListCopilotWorkAsync(IReadOnlySet<string> copilotLogins, DateTimeOffset since, CancellationToken cancellationToken);
}

public enum GitHubPullRequestStatus
{
    Ready,
    Running,
    ChangesRequested,
    Review,
    Draft,
    Conflict,
}

public enum GitHubRisk
{
    Low,
    Medium,
    High,
}

public enum GitHubIssueKind
{
    Assigned,
    ReviewRequested,
}

public sealed record GitHubPullRequest(
    string Repo,
    int Number,
    string Title,
    GitHubPullRequestStatus Status,
    string HeadSha,
    int Approvals,
    int ApprovalsRequired,
    int ChecksPassed,
    int ChecksTotal,
    int Additions,
    int Deletions,
    int Files,
    GitHubRisk? Risk,
    bool ByBluebox,
    DateTimeOffset UpdatedAt,
    GitHubChecksState? ChecksState = null,
    int Comments = 0);

/// <summary>Null when the head commit has no check runs.</summary>
public enum GitHubChecksState
{
    Passing,
    Running,
    Failing,
}

public sealed record GitHubIssue(
    string Repo,
    int Number,
    string Title,
    BlueboxSeverity? Severity,
    GitHubIssueKind Kind,
    bool ByBluebox,
    DateTimeOffset UpdatedAt,
    string? Type = null);

/// <param name="IssuesPerDay">Oldest first, last element is today.</param>
/// <param name="PullRequestsMergedPerDay">Oldest first, last element is today.</param>
/// <param name="AutoMerged">Merged without a human approval in the window.</param>
/// <param name="Reverted">Auto-merged PRs reverted or hot-fixed within 7 days.</param>
public sealed record GitHubHistory(
    int Days,
    int IssuesOpened,
    int IssuesClosed,
    int PullRequestsMerged,
    int PullRequestsOpen,
    int AutoMerged,
    int Reverted,
    IReadOnlyList<int> IssuesPerDay,
    IReadOnlyList<int> PullRequestsMergedPerDay);
