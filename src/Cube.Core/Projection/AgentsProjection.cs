using Cube.Core.Sources;
using Cube.Core.State;

namespace Cube.Core.Projection;

/// <summary>
/// The coding-agents section (ADR 0007): Claude Code sessions from hook events and Copilot coding-agent
/// work from GitHub, with the retention rules applied, sorted by urgency. Pure function of its inputs.
/// </summary>
public static class AgentsProjection
{
    public const int MaxSessions = 4;

    /// <summary>Sessions with no activity for this long are dropped.</summary>
    public static readonly TimeSpan Window = TimeSpan.FromHours(24);

    /// <summary>Done and failed sessions turn idle after this long.</summary>
    public static readonly TimeSpan FinishedShownFor = TimeSpan.FromMinutes(30);

    /// <summary>A working session that sent nothing for this long is idle (the agent or the laptop went away).</summary>
    public static readonly TimeSpan Silence = TimeSpan.FromMinutes(15);

    public static Section<Agents>? Project(AgentInputs? inputs, DateTimeOffset now)
    {
        if (inputs is null)
        {
            return null;
        }

        var copilotData = inputs.Copilot switch
        {
            SourceResult<CopilotSnapshot>.Ok ok => ok.Value,
            SourceResult<CopilotSnapshot>.Failed failed => failed.LastValue,
            _ => null,
        };

        var claudeStatus = inputs.ClaudeCodeConnected
            ? new SourceStatus(SourceStatusKind.Ok, inputs.ClaudeCodeLastEventAt)
            : new SourceStatus(SourceStatusKind.NotConnected);
        var copilotStatus = inputs.Copilot switch
        {
            null => new SourceStatus(SourceStatusKind.NotConnected),
            SourceResult<CopilotSnapshot>.Ok ok => new SourceStatus(SourceStatusKind.Ok, ok.At),
            SourceResult<CopilotSnapshot>.Failed failed => new SourceStatus(SourceStatusKind.Error, failed.LastOkAt),
            _ => new SourceStatus(SourceStatusKind.Error),
        };

        if (claudeStatus.Status == SourceStatusKind.NotConnected && copilotStatus.Status == SourceStatusKind.NotConnected)
        {
            return null;
        }

        // Claude Code pushes, so it cannot fail; only Copilot can leave the section without any data.
        if (claudeStatus.Status == SourceStatusKind.NotConnected && copilotData is null)
        {
            return Section.Unavailable<Agents>(UnavailableReason.SourceError, copilotStatus.LastOkAt);
        }

        var sessions = inputs.ClaudeCode
            .Where(s => inputs.ClaudeCodeConnected)
            .Select(s => new AgentSession(s.Id, AgentSource.ClaudeCode, s.Project, s.State, s.Since, s.UpdatedAt, s.Detail, s.Title))
            .Concat(copilotData is null ? [] : Copilot(copilotData))
            .Select(s => Age(s, now))
            .OfType<AgentSession>()
            .OrderBy(s => s.State.NeedsOwner() ? 0 : (int)s.State)
            .ThenByDescending(s => s.UpdatedAt)
            .ThenBy(s => s.Id, StringComparer.Ordinal)
            .ToList();

        var waiting = sessions.Count(s => s.State.NeedsOwner());
        var failedCount = sessions.Count(s => s.State == AgentState.Failed);
        var working = sessions.Count(s => s.State == AgentState.Working);
        var hero = waiting > 0 ? AgentHero.NeedYou : failedCount > 0 ? AgentHero.Failed : working > 0 ? AgentHero.Working : AgentHero.Sessions;

        return Section.Ok(new Agents(hero, waiting, failedCount, working, sessions.Count, new AgentSources(claudeStatus, copilotStatus), sessions.Take(MaxSessions).ToList()));
    }

    /// <summary>Retention: drop after 24 h, finished → idle after 30 min, silent working → idle after 15 min.</summary>
    public static AgentSession? Age(AgentSession session, DateTimeOffset now)
    {
        ArgumentNullException.ThrowIfNull(session);
        var quiet = now - session.UpdatedAt;
        if (quiet >= Window)
        {
            return null;
        }

        var idle = session.State switch
        {
            AgentState.Done or AgentState.Failed => quiet >= FinishedShownFor,
            AgentState.Working => quiet >= Silence,
            _ => false,
        };

        return idle ? session with { State = AgentState.Idle, Since = session.UpdatedAt, Detail = null } : session;
    }

    /// <summary>
    /// Copilot coding-agent work, from what GitHub documents: assigned to an issue, Copilot opens a draft pull
    /// request linked to it and requests a review from the assignee when it is finished.
    /// </summary>
    public static IEnumerable<AgentSession> Copilot(CopilotSnapshot data)
    {
        ArgumentNullException.ThrowIfNull(data);
        foreach (var pr in data.PullRequests)
        {
            var detail = $"PR #{pr.Number}";
            var (state, at) = pr switch
            {
                { Open: false, Merged: true } => (AgentState.Done, pr.ClosedAt ?? pr.UpdatedAt),
                { Open: false } => (AgentState.Done, pr.ClosedAt ?? pr.UpdatedAt),
                // A check can fail long after the last push: the failure is the news, so it counts from then.
                { ChecksFailed: true } => (AgentState.Failed, Latest(pr.UpdatedAt, pr.ChecksFailedAt)),
                { ReviewRequestedFromOwner: true } or { Draft: false } => (AgentState.NeedsReview, pr.UpdatedAt),
                _ => (AgentState.Working, pr.UpdatedAt),
            };
            if (!pr.Open)
            {
                detail += pr.Merged ? " merged" : " closed";
            }
            else if (state == AgentState.Failed)
            {
                detail += " checks";
            }

            yield return new AgentSession(Id(pr.Repo, pr.Number), AgentSource.Copilot, Name(pr.Repo), state, at, at, detail);
        }

        // An issue Copilot is assigned to and has no pull request for yet: Copilot is starting on it. Once its
        // draft pull request exists (linked in the issue's timeline), that pull request stands for the work.
        foreach (var issue in data.Issues)
        {
            if (issue.LinkedPullRequests is { } linked && data.PullRequests.Any(p => p.Repo == issue.Repo && linked.Contains(p.Number)))
            {
                continue;
            }

            yield return new AgentSession(Id(issue.Repo, issue.Number), AgentSource.Copilot, Name(issue.Repo), AgentState.Working, issue.UpdatedAt, issue.UpdatedAt, $"issue #{issue.Number}");
        }
    }

    private static DateTimeOffset Latest(DateTimeOffset a, DateTimeOffset? b) => b is { } x && x > a ? x : a;

    /// <summary>`name#number`, at most 40 characters (the owner part is dropped; it is the same installation).</summary>
    private static string Id(string repo, int number)
    {
        var id = $"{Name(repo)}#{number}";
        return id.Length > ClaudeCodeEvents.MaxText ? id[^ClaudeCodeEvents.MaxText..] : id;
    }

    private static string Name(string repo)
    {
        var slash = repo.LastIndexOf('/');
        var name = slash >= 0 ? repo[(slash + 1)..] : repo;
        return name.Length > ClaudeCodeEvents.MaxText ? name[..ClaudeCodeEvents.MaxText] : name;
    }
}
