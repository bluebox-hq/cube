using Cube.Core.Sources;
using Octokit;

namespace Cube.Functions.Sources;

/// <summary>IGitHubSource for one installation: the repositories the user installed the app on.</summary>
public sealed class GitHubAppSource(GitHubClient client, string userLogin, IReadOnlySet<string> blueboxLogins) : IGitHubSource
{
    private const int MaxRepos = 20;

    public async Task<IReadOnlyList<GitHubPullRequest>> ListOpenPullRequestsAsync(CancellationToken cancellationToken)
    {
        var result = new List<GitHubPullRequest>();
        foreach (var repo in await ReposAsync())
        {
            var prs = await client.PullRequest.GetAllForRepository(repo.Id, new PullRequestRequest { State = ItemStateFilter.Open }, new ApiOptions { PageSize = 20, PageCount = 1 });
            foreach (var pr in prs)
            {
                var full = await client.PullRequest.Get(repo.Id, pr.Number);
                var reviews = await client.PullRequest.Review.GetAll(repo.Id, pr.Number);
                var checks = await client.Check.Run.GetAllForReference(repo.Id, full.Head.Sha);
                // Octokit's PullRequest has `comments` (the conversation) but not `review_comments`; one page of
                // review comments counts those (a PR with more than 100 shows 100).
                var reviewComments = await client.PullRequest.ReviewComment.GetAll(repo.Id, pr.Number, new ApiOptions { PageSize = 100, PageCount = 1 });
                var approvals = reviews.Where(r => r.State.Value == PullRequestReviewState.Approved).Select(r => r.User.Login).Distinct().Count();
                var changesRequested = reviews.Any(r => r.State.Value == PullRequestReviewState.ChangesRequested);
                var passed = checks.CheckRuns.Count(c => c.Conclusion?.Value is CheckConclusion.Success or CheckConclusion.Neutral or CheckConclusion.Skipped);
                var running = checks.CheckRuns.Any(c => c.Status.Value != CheckStatus.Completed);
                var failed = checks.CheckRuns.Any(c => c.Conclusion?.Value is CheckConclusion.Failure or CheckConclusion.TimedOut or CheckConclusion.Cancelled);

                var status = full.Draft ? GitHubPullRequestStatus.Draft
                    : full.MergeableState?.Value == MergeableState.Dirty ? GitHubPullRequestStatus.Conflict
                    : changesRequested || failed ? GitHubPullRequestStatus.ChangesRequested
                    : running ? GitHubPullRequestStatus.Running
                    : full.MergeableState?.Value == MergeableState.Clean && approvals > 0 ? GitHubPullRequestStatus.Ready
                    : GitHubPullRequestStatus.Review;

                result.Add(new GitHubPullRequest(
                    repo.FullName, pr.Number, pr.Title, status, full.Head.Sha,
                    approvals, Math.Max(1, approvals), passed, checks.TotalCount,
                    full.Additions, full.Deletions, full.ChangedFiles,
                    Risk(full), blueboxLogins.Contains(pr.User.Login), pr.UpdatedAt,
                    ChecksState: checks.TotalCount == 0 ? null : failed ? GitHubChecksState.Failing : running ? GitHubChecksState.Running : GitHubChecksState.Passing,
                    Comments: full.Comments + reviewComments.Count));
            }
        }

        return result;
    }

    public async Task<IReadOnlyList<GitHubIssue>> ListIssuesForUserAsync(CancellationToken cancellationToken)
    {
        var result = new List<GitHubIssue>();
        foreach (var repo in await ReposAsync())
        {
            var issues = await client.Issue.GetAllForRepository(repo.Id, new RepositoryIssueRequest { State = ItemStateFilter.Open, Assignee = userLogin }, new ApiOptions { PageSize = 20, PageCount = 1 });
            result.AddRange(issues.Where(i => i.PullRequest is null).Select(i => new GitHubIssue(
                repo.FullName, i.Number, i.Title, SeverityFromLabels(i.Labels), GitHubIssueKind.Assigned, blueboxLogins.Contains(i.User.Login), i.UpdatedAt ?? i.CreatedAt)));

            var prs = await client.PullRequest.GetAllForRepository(repo.Id, new PullRequestRequest { State = ItemStateFilter.Open }, new ApiOptions { PageSize = 20, PageCount = 1 });
            result.AddRange(prs.Where(p => p.RequestedReviewers.Any(r => r.Login == userLogin)).Select(p => new GitHubIssue(
                repo.FullName, p.Number, p.Title, null, GitHubIssueKind.ReviewRequested, blueboxLogins.Contains(p.User.Login), p.UpdatedAt)));
        }

        return result;
    }

    public async Task<GitHubHistory> GetHistoryAsync(int days, CancellationToken cancellationToken)
    {
        var since = DateTimeOffset.UtcNow.Date.AddDays(-(days - 1));
        var issuesPerDay = new int[days];
        var prsPerDay = new int[days];
        int opened = 0, closed = 0, merged = 0, open = 0, auto = 0, reverted = 0;

        foreach (var repo in await ReposAsync())
        {
            var issues = await client.Issue.GetAllForRepository(repo.Id, new RepositoryIssueRequest { State = ItemStateFilter.All, Since = since, Filter = IssueFilter.All }, new ApiOptions { PageSize = 100, PageCount = 3 });
            foreach (var issue in issues)
            {
                if (issue.PullRequest is not null || !blueboxLogins.Contains(issue.User.Login))
                {
                    continue;
                }

                if (issue.CreatedAt >= since)
                {
                    opened++;
                    issuesPerDay[Day(issue.CreatedAt)]++;
                }

                if (issue.ClosedAt is { } closedAt && closedAt >= since)
                {
                    closed++;
                }
            }

            var prs = await client.PullRequest.GetAllForRepository(repo.Id, new PullRequestRequest { State = ItemStateFilter.All, SortProperty = PullRequestSort.Updated, SortDirection = SortDirection.Descending }, new ApiOptions { PageSize = 100, PageCount = 2 });
            foreach (var pr in prs)
            {
                if (pr.State.Value == ItemState.Open)
                {
                    open++;
                    continue;
                }

                if (pr.MergedAt is { } mergedAt && mergedAt >= since)
                {
                    merged++;
                    prsPerDay[Day(mergedAt)]++;
                    var reviews = await client.PullRequest.Review.GetAll(repo.Id, pr.Number);
                    if (!reviews.Any(r => r.State.Value == PullRequestReviewState.Approved && !blueboxLogins.Contains(r.User.Login)))
                    {
                        auto++;
                        if (pr.Labels.Any(l => l.Name.Equals("reverted", StringComparison.OrdinalIgnoreCase)))
                        {
                            reverted++;
                        }
                    }
                }
            }
        }

        return new GitHubHistory(days, opened, closed, merged, open, auto, reverted, issuesPerDay, prsPerDay);

        int Day(DateTimeOffset at) => Math.Clamp((int)(at.UtcDateTime.Date - since).TotalDays, 0, days - 1);
    }

    public async Task<CopilotSnapshot> ListCopilotWorkAsync(IReadOnlySet<string> copilotLogins, DateTimeOffset since, CancellationToken cancellationToken)
    {
        var prs = new List<CopilotPullRequest>();
        var issues = new List<CopilotIssue>();
        foreach (var repo in await ReposAsync())
        {
            // One page of the most recently updated pull requests, open or closed, is enough for a 24 h window.
            var recent = await client.PullRequest.GetAllForRepository(repo.Id, new PullRequestRequest { State = ItemStateFilter.All, SortProperty = PullRequestSort.Updated, SortDirection = SortDirection.Descending }, new ApiOptions { PageSize = 30, PageCount = 1 });
            foreach (var pr in recent.Where(p => p.UpdatedAt >= since && copilotLogins.Contains(p.User.Login)))
            {
                var open = pr.State.Value == ItemState.Open;
                DateTimeOffset? failedAt = null;
                var failed = false;
                if (open)
                {
                    var checks = await client.Check.Run.GetAllForReference(repo.Id, pr.Head.Sha);
                    var failing = checks.CheckRuns.Where(c => c.Conclusion?.Value is CheckConclusion.Failure or CheckConclusion.TimedOut).ToList();
                    failed = failing.Count > 0;
                    failedAt = failing.Max(c => c.CompletedAt);
                }

                prs.Add(new CopilotPullRequest(
                    repo.FullName, pr.Number, open, pr.Draft, pr.Merged || pr.MergedAt is not null,
                    pr.RequestedReviewers.Any(r => string.Equals(r.Login, userLogin, StringComparison.OrdinalIgnoreCase)),
                    failed, pr.CreatedAt, pr.UpdatedAt, pr.MergedAt ?? pr.ClosedAt, failedAt));
            }

            var assigned = await client.Issue.GetAllForRepository(repo.Id, new RepositoryIssueRequest { State = ItemStateFilter.Open, Since = since, Filter = IssueFilter.All }, new ApiOptions { PageSize = 30, PageCount = 1 });
            foreach (var issue in assigned.Where(i => i.PullRequest is null && i.Assignees.Any(a => copilotLogins.Contains(a.Login))))
            {
                // Copilot's draft pull request is linked to the issue and "shown in the issue timeline" (GitHub docs):
                // a cross-referenced event whose source is a pull request.
                var timeline = await client.Issue.Timeline.GetAllForIssue(repo.Id, issue.Number, new ApiOptions { PageSize = 100, PageCount = 1 });
                var linked = timeline
                    .Where(e => e.Event.Value == EventInfoState.Crossreferenced && e.Source?.Issue?.PullRequest is not null)
                    .Select(e => e.Source.Issue.Number)
                    .Distinct()
                    .ToList();
                issues.Add(new CopilotIssue(repo.FullName, issue.Number, issue.CreatedAt, issue.UpdatedAt ?? issue.CreatedAt, linked));
            }
        }

        return new CopilotSnapshot(prs, issues);
    }

    private async Task<IReadOnlyList<Repository>> ReposAsync()
    {
        var response = await client.GitHubApps.Installation.GetAllRepositoriesForCurrent(new ApiOptions { PageSize = MaxRepos, PageCount = 1 });
        return response.Repositories;
    }

    private static GitHubRisk? Risk(PullRequest pr) => (pr.Additions + pr.Deletions) switch
    {
        < 50 => GitHubRisk.Low,
        < 300 => GitHubRisk.Medium,
        _ => GitHubRisk.High,
    };

    private static BlueboxSeverity? SeverityFromLabels(IReadOnlyList<Label> labels) =>
        labels.Select(l => l.Name.ToUpperInvariant()).Select(n => n switch
        {
            "P0" or "CRITICAL" or "SEVERITY: CRITICAL" => BlueboxSeverity.Critical,
            "P1" or "HIGH" or "SEVERITY: HIGH" => BlueboxSeverity.High,
            "P2" or "MEDIUM" or "SEVERITY: MEDIUM" => BlueboxSeverity.Medium,
            "P3" or "LOW" or "SEVERITY: LOW" => BlueboxSeverity.Low,
            _ => (BlueboxSeverity?)null,
        }).FirstOrDefault(s => s is not null);
}
