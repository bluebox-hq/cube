using System.Globalization;
using System.Text;
using Cube.Core.State;

namespace Cube.Core.Voice;

/// <summary>
/// The facts a spoken answer may use (ADR 0008): the cube's projected state for one device, as its twin holds
/// it, plus the time. Plain text, a few hundred tokens at most. It carries what the screens show and nothing
/// else: no ids, SHAs, LED colours, sparklines, URLs or tokens, and only the first items of every list.
/// </summary>
public static class VoiceContext
{
    public const int MaxInvestigations = 5;
    public const int MaxFindings = 5;
    public const int MaxPullRequests = 8;
    public const int MaxIssues = 6;
    public const int MaxAgentSessions = 6;
    public const int MaxTitle = 120;

    /// <param name="state">The twin's <c>desired.cube</c>; null when the cube has no state yet.</param>
    /// <param name="now">The current time.</param>
    /// <param name="zone">The owner's time zone; clock times are given in it.</param>
    public static string Build(CubeState? state, DateTimeOffset now, TimeZoneInfo zone) =>
        NowLine(now, zone) + Facts(state, now, zone);

    /// <summary>The current time in the owner's time zone, as the first line of every context.</summary>
    public static string NowLine(DateTimeOffset now, TimeZoneInfo zone)
    {
        var local = TimeZoneInfo.ConvertTime(now, zone);
        return string.Create(CultureInfo.InvariantCulture, $"Now: {local:yyyy-MM-dd HH:mm} ({local.DayOfWeek}), time zone {zone.Id}.\n");
    }

    /// <summary>The state's facts without the time line; ages are relative to <paramref name="asOf"/>.</summary>
    public static string Facts(CubeState? state, DateTimeOffset asOf, TimeZoneInfo zone)
    {
        var text = new Writer(asOf, zone);
        if (state is null)
        {
            text.Line("The cube has no state yet: it is not paired, or the cloud has not read any source for it.");
            return text.ToString();
        }

        text.Line($"Cube state as of {text.When(state.UpdatedAt)}.");
        Sources(text, state.Sources);
        if (state.Mode == CubeMode.Incident && state.Incident is { } incident)
        {
            text.Line($"INCIDENT: {Clip(incident.Title)} on {Clip(incident.Entity)}, since {text.When(incident.Since)}{(incident.Detail is { } detail ? $"; {Clip(detail).TrimEnd('.')}" : string.Empty)}.");
        }

        if (state.AutoMergePaused)
        {
            text.Line("Auto-merge is paused by the owner.");
        }

        Investigations(text, state.Investigations);
        Findings(text, state.Findings);
        Routines(text, state.Routines);
        Environment(text, state.Environment);
        Pickup(text, state.Pickup);
        GitHub(text, state.GitHub, state.History);
        Agents(text, state.Agents);
        return text.ToString();
    }

    private static void Sources(Writer text, State.Sources sources)
    {
        text.Line($"Sources: Bluebox {Status(text, sources.Bluebox)}; GitHub {Status(text, sources.GitHub)}; Dynatrace {Status(text, sources.Dynatrace)}.");
        if (sources.Workspace is { } workspace)
        {
            text.Line($"Bluebox workspace: {Clip(workspace)}.");
        }
    }

    private static string Status(Writer text, SourceStatus status) => status.Status switch
    {
        SourceStatusKind.Ok => "ok",
        SourceStatusKind.NotConnected => "not connected",
        _ => status.LastOkAt is { } at ? $"failing (last good read {text.Ago(at)})" : "failing",
    };

    private static bool Unavailable<T>(Writer text, string name, Section<T> section, out T value)
        where T : class
    {
        switch (section)
        {
            case Section<T>.Available available:
                value = available.Value;
                return false;
            case Section<T>.NotAvailable missing:
                var why = missing.Reason switch
                {
                    UnavailableReason.NotSupportedBySource => "not available from the connected sources",
                    UnavailableReason.DynatraceNotConnected => "needs Dynatrace, which is not connected",
                    _ => "unknown: the source failed",
                };
                text.Line($"{name}: {why}.");
                break;
        }

        value = null!;
        return true;
    }

    private static void Investigations(Writer text, Section<Investigations> section)
    {
        if (Unavailable(text, "Bluebox investigations", section, out var value))
        {
            return;
        }

        text.Line($"Bluebox investigations (last 7 days): {value.Total} total, {value.New} new.");
        foreach (var item in value.Items.Take(MaxInvestigations))
        {
            var status = item.Status switch
            {
                InvestigationStatus.NeedsYou => "needs the owner",
                InvestigationStatus.Resolved => "resolved",
                _ => "investigating",
            };
            text.Line($"- \"{Clip(item.Title)}\"{On(item.Entity)}: {status}{Severity(item.Severity)}, updated {text.Ago(item.UpdatedAt)}{(item.IsNew ? ", new" : string.Empty)}.");
        }

        More(text, value.Items.Count, MaxInvestigations);
    }

    private static void Findings(Writer text, Section<Findings> section)
    {
        if (Unavailable(text, "Findings", section, out var value))
        {
            return;
        }

        var basis = value.Basis == FindingsBasis.DynatraceProblems ? "Dynatrace problems" : "Bluebox investigations by severity";
        text.Line($"Findings ({basis}): {value.Total} total, {value.New} new{(value.AutoInvestigations is true ? "; Bluebox investigates them automatically" : string.Empty)}.");
        var items = value.Featured is { } featured ? value.Items.Prepend(featured).DistinctBy(f => f.Id) : value.Items;
        var count = 0;
        foreach (var item in items.Take(MaxFindings))
        {
            count++;
            var status = item.Status switch
            {
                FindingStatus.Investigating => ", being investigated",
                FindingStatus.Resolved => ", resolved",
                FindingStatus.Open => ", open",
                _ => string.Empty,
            };
            text.Line($"- \"{Clip(item.Title)}\"{On(item.Entity)}: {item.Severity.ToString().ToLowerInvariant()} severity{status}, started {text.Ago(item.StartedAt)}.");
        }

        More(text, items.Count(), MaxFindings);
    }

    private static void Routines(Writer text, Section<Routines> section)
    {
        if (section is not Section<Routines>.Available { Value: var value })
        {
            return; // Routines are not on any source yet; saying so adds nothing to an answer.
        }

        var failed = value.Items.Where(r => r.LastStatus == RoutineStatus.Failed).Select(r => Clip(r.Name)).ToList();
        text.Line($"Bluebox routines: {value.Runs24h} runs in 24 h{(failed.Count > 0 ? $"; last run failed: {string.Join(", ", failed.Take(5))}" : string.Empty)}.");
    }

    private static void Environment(Writer text, State.Environment environment)
    {
        if (environment.Attention is Section<Attention>.Available { Value: var attention })
        {
            text.Line($"Services needing attention: {attention.Services.N} of {attention.Services.Of}{(attention.Entities is { } e ? $"; entities {e.N} of {e.Of}" : string.Empty)}.");
        }

        if (environment.Traffic is Section<Traffic>.Available { Value: var traffic })
        {
            text.Line($"Traffic: {Number(traffic.RequestsPerMin)} requests per minute.");
        }

        if (environment.Telemetry is Section<Telemetry>.Available { Value: var telemetry })
        {
            text.Line($"Telemetry: {Number(telemetry.EventsPerMin)} events per minute{(telemetry.LastEventAt is { } last ? $", last event {text.Ago(last)}" : string.Empty)}.");
        }

        if (environment.Services is Section<Services>.Available { Value: var services } && services.Items.Count > 0)
        {
            text.Line($"Top services in the last hour ({services.Healthy} more healthy):");
            foreach (var service in services.Items)
            {
                var p95 = service.P95Ms is { } ms ? $", p95 {Number(ms)} ms" : string.Empty;
                text.Line($"- {Clip(service.Name)}: {service.Status.ToString().ToLowerInvariant()}, {Number(service.RequestsPerMin)} requests per minute, {Number(service.ErrorRate * 100)}% errors{p95}.");
            }
        }
    }

    private static void Pickup(Writer text, Pickup pickup)
    {
        text.Line($"Bluebox pull requests in 30 days: {pickup.Merged} of {pickup.Total} merged automatically ({Math.Round(pickup.Autonomy * 100).ToString(CultureInfo.InvariantCulture)}% autonomy), {pickup.Reverted} reverted.");
        if (pickup.Away is { } away)
        {
            text.Line($"While the owner was away (since {text.When(away.Since)}): {away.Findings} findings, {away.Reports} reports, {away.Prs} pull requests.");
        }
    }

    private static void GitHub(Writer text, State.GitHub github, History history)
    {
        text.Line($"GitHub, last {history.Days} days: {history.PrsMerged} PRs merged, {history.PrsOpen} open; {history.IssuesOpened} issues opened, {history.IssuesClosed} closed.");
        text.Line($"Open pull requests on the cube: {github.Prs.Count}.");
        foreach (var pr in github.Prs.Take(MaxPullRequests))
        {
            var status = pr.Status switch
            {
                PullRequestStatus.Ready => "ready to merge",
                PullRequestStatus.Running => "checks running",
                PullRequestStatus.ChangesRequested => "changes requested",
                PullRequestStatus.Review => "waiting for review",
                PullRequestStatus.Draft => "draft",
                _ => "merge conflict",
            };
            var details = new List<string> { status };
            if (pr.Checks is { } checks)
            {
                details.Add($"checks {checks.N} of {checks.Of} passed");
            }

            if (pr.Approvals is { } approvals)
            {
                details.Add($"{approvals.N} of {approvals.Of} approvals");
            }

            if (pr.Risk is { } risk)
            {
                details.Add($"{risk.ToString().ToLowerInvariant()} risk");
            }

            if (pr.ByBluebox)
            {
                details.Add("by Bluebox");
            }

            text.Line($"- {Clip(pr.Repo)} #{pr.Number} \"{Clip(pr.Title)}\": {string.Join(", ", details)}; updated {text.Ago(pr.UpdatedAt)}.");
        }

        More(text, github.Prs.Count, MaxPullRequests);
        text.Line($"Issues for the owner: {github.Issues.Count}.");
        foreach (var issue in github.Issues.Take(MaxIssues))
        {
            var kind = issue.Kind == IssueKind.ReviewRequested ? "review requested" : "assigned";
            text.Line($"- {Clip(issue.Repo)} #{issue.Number} \"{Clip(issue.Title)}\": {kind}{Severity(issue.Severity)}{(issue.ByBluebox ? ", by Bluebox" : string.Empty)}; updated {text.Ago(issue.UpdatedAt)}.");
        }

        More(text, github.Issues.Count, MaxIssues);
    }

    private static void Agents(Writer text, Section<Agents>? section)
    {
        if (section is not Section<Agents>.Available { Value: var agents })
        {
            return;
        }

        text.Line($"Coding agents: {agents.Total} sessions, {agents.Waiting} waiting for the owner, {agents.Working} working, {agents.Failed} failed.");
        foreach (var session in agents.Sessions.Take(MaxAgentSessions))
        {
            var source = session.Source == AgentSource.ClaudeCode ? "Claude Code" : "Copilot";
            var state = session.State switch
            {
                AgentState.NeedsApproval => "waiting for the owner's approval",
                AgentState.NeedsAnswer => "waiting for an answer from the owner",
                AgentState.NeedsReview => "waiting for the owner's review",
                AgentState.Failed => "failed",
                AgentState.Working => "working",
                AgentState.Done => "done",
                _ => "idle",
            };
            var title = session.Title is { } t ? $" \"{Clip(t)}\"" : string.Empty;
            text.Line($"- {source} on {Clip(session.Project)}{title}: {state}, for {text.Ago(session.Since).Replace(" ago", string.Empty, StringComparison.Ordinal)}{(session.Detail is { } detail ? $" ({Clip(detail)})" : string.Empty)}.");
        }

        More(text, agents.Sessions.Count, MaxAgentSessions);
    }

    private static void More(Writer text, int count, int shown)
    {
        if (count > shown)
        {
            text.Line($"- and {count - shown} more not listed.");
        }
    }

    private static string On(string? entity) => entity is null ? string.Empty : $" on {Clip(entity)}";

    private static string Severity(Severity? severity) => severity is { } s ? $", {s.ToString().ToLowerInvariant()} severity" : string.Empty;

    private static string Number(double value) => value >= 100
        ? Math.Round(value).ToString("N0", CultureInfo.InvariantCulture)
        : Math.Round(value, 1).ToString(CultureInfo.InvariantCulture);

    /// <summary>
    /// One line of untrusted text (a PR title, an entity name): no line breaks or quotes, links replaced by
    /// "(link)" (a URL can carry a token in its query), at most <see cref="MaxTitle"/> characters.
    /// </summary>
    public static string Clip(string value)
    {
        value = VoicePrompt.WithoutLinks(value, "(link)");
        var flat = new StringBuilder(Math.Min(value.Length, MaxTitle));
        foreach (var c in value)
        {
            if (flat.Length == MaxTitle)
            {
                break;
            }

            flat.Append(char.IsControl(c) || c is '"' ? ' ' : c);
        }

        var clipped = flat.ToString().Trim();
        return value.Length > MaxTitle ? clipped + "…" : clipped;
    }

    private sealed class Writer(DateTimeOffset now, TimeZoneInfo zone)
    {
        private readonly StringBuilder text = new();

        public void Line(string line) => text.Append(line).Append('\n');

        /// <summary>A local clock time with its age, e.g. "13:40 (25 min ago)".</summary>
        public string When(DateTimeOffset at)
        {
            var local = TimeZoneInfo.ConvertTime(at, zone);
            var today = TimeZoneInfo.ConvertTime(now, zone).Date;
            var clock = local.Date == today ? local.ToString("HH:mm", CultureInfo.InvariantCulture) : local.ToString("yyyy-MM-dd HH:mm", CultureInfo.InvariantCulture);
            return $"{clock} ({Ago(at)})";
        }

        public string Ago(DateTimeOffset at)
        {
            var age = now - at;
            if (age < TimeSpan.FromMinutes(1))
            {
                return age < TimeSpan.FromSeconds(-60) ? "in the future" : "just now";
            }

            return age switch
            {
                { TotalHours: < 1 } => $"{(int)age.TotalMinutes} min ago",
                { TotalDays: < 2 } => $"{(int)age.TotalHours} h ago",
                _ => $"{(int)age.TotalDays} days ago",
            };
        }

        public override string ToString() => text.ToString();
    }
}
