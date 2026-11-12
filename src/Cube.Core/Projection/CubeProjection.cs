using Cube.Core.Sources;
using Cube.Core.State;

namespace Cube.Core.Projection;

/// <summary>
/// The only place that decides what the cube shows. Pure function of <see cref="Inputs"/>;
/// every rule here is covered by a test in Cube.Core.Tests.
/// </summary>
public static class CubeProjection
{
    private const int MaxListItems = 6;
    private const int MaxFindings = 4;
    private const int SparklinePoints = 18;
    private static readonly TimeSpan RecentWindow = TimeSpan.FromDays(7);

    private static readonly GitHubSnapshot NoGitHub = new([], [], new GitHubHistory(30, 0, 0, 0, 0, 0, 0, new int[30], new int[30]));

    public static CubeState Project(Inputs inputs)
    {
        ArgumentNullException.ThrowIfNull(inputs);

        var bluebox = inputs.Bluebox;
        var github = inputs.GitHub;
        var dynatrace = inputs.Dynatrace;

        var blueboxData = Current(bluebox);
        // A GitHub failure with no earlier snapshot (first poll after a restart, rate limit, revoked
        // installation) must not stop the whole state: GitHub shows empty with `sources.github = error`,
        // and Bluebox keeps updating.
        var githubData = Current(github) ?? NoGitHub;
        var dynatraceData = dynatrace is null ? null : Current(dynatrace);

        var investigations = ProjectInvestigations(bluebox, blueboxData, inputs.AwaySince);
        var incident = FindIncident(blueboxData);
        var findings = ProjectFindings(bluebox, blueboxData, dynatrace, dynatraceData, inputs.AwaySince);
        var environment = ProjectEnvironment(bluebox, blueboxData, dynatrace, dynatraceData);
        var gitHub = ProjectGitHub(githubData, inputs.AwaySince);
        var pickup = ProjectPickup(githubData.History, investigations, findings, gitHub, inputs.AwaySince);
        var mode = incident is null ? CubeMode.Normal : CubeMode.Incident;
        var agents = AgentsProjection.Project(inputs.Agents, inputs.Now);
        var observe = new FieldsProjection.Observe(
            CriticalOpen(findings),
            bluebox is SourceResult<BlueboxSnapshot>.Ok && Investigating(blueboxData),
            bluebox is SourceResult<BlueboxSnapshot>.Failed || findings is Section<Findings>.NotAvailable);

        return new CubeState
        {
            UpdatedAt = inputs.Now,
            Mode = mode,
            AutoMergePaused = inputs.Device.AutoMergePaused,
            Leds = ProjectLeds(mode, bluebox, investigations, findings, gitHub, inputs.Device.AutoMergePaused) with
            {
                Fields = FieldsProjection.Project(mode, inputs.Device.AutoMergePaused, observe, gitHub, github is SourceResult<GitHubSnapshot>.Failed, agents, inputs.Now),
            },
            Sources = new State.Sources(Status(bluebox), Status(github), dynatrace is null ? new SourceStatus(SourceStatusKind.NotConnected) : Status(dynatrace), inputs.Workspace),
            Pickup = pickup,
            Investigations = investigations,
            Findings = findings,
            Routines = Section.Unavailable<Routines>(UnavailableReason.NotSupportedBySource),
            Environment = environment,
            History = ProjectHistory(githubData.History),
            GitHub = gitHub,
            Incident = incident,
            Agents = agents,
        };
    }

    // ---- investigations -------------------------------------------------------------------

    private static Section<Investigations> ProjectInvestigations(SourceResult<BlueboxSnapshot> result, BlueboxSnapshot? data, DateTimeOffset awaySince)
    {
        if (data is null)
        {
            return Unavailable<Investigations>(result);
        }

        var visible = data.Investigations
            .Where(i => MapStatus(i.Status) is not null)
            .OrderByDescending(i => i.UpdatedAt)
            .ToList();

        var items = visible
            .Take(MaxListItems)
            .Select(i => new InvestigationItem(
                i.Id,
                i.Title,
                MapStatus(i.Status)!.Value,
                i.UpdatedAt,
                i.EntityName,
                i.Severity is { } s ? MapSeverity(s) : null,
                IsNew: i.CreatedAt > awaySince))
            .ToList();

        return Section.Ok(new Investigations(visible.Count, visible.Count(i => i.CreatedAt > awaySince), items));
    }

    private static InvestigationStatus? MapStatus(BlueboxInvestigationStatus status) => status switch
    {
        BlueboxInvestigationStatus.Open or BlueboxInvestigationStatus.Investigating => InvestigationStatus.Investigating,
        BlueboxInvestigationStatus.Resolved or BlueboxInvestigationStatus.Completed => InvestigationStatus.Resolved,
        BlueboxInvestigationStatus.Escalated => InvestigationStatus.NeedsYou,
        _ => null,
    };

    private static Severity MapSeverity(BlueboxSeverity severity) => severity switch
    {
        BlueboxSeverity.Low => Severity.Low,
        BlueboxSeverity.Medium => Severity.Medium,
        BlueboxSeverity.High => Severity.High,
        _ => Severity.Critical,
    };

    /// <summary>An escalated investigation is the only thing that turns the cube red: the agent gave up and nobody picked it up.</summary>
    private static Incident? FindIncident(BlueboxSnapshot? data)
    {
        var escalated = data?.Investigations
            .Where(i => i.Status == BlueboxInvestigationStatus.Escalated)
            .OrderByDescending(i => i.Severity)
            .ThenByDescending(i => i.UpdatedAt)
            .FirstOrDefault();

        return escalated is null
            ? null
            : new Incident(escalated.EntityName ?? "unknown", escalated.Title, escalated.UpdatedAt, InvestigationId: escalated.Id);
    }

    // ---- findings --------------------------------------------------------------------------

    private static Section<Findings> ProjectFindings(
        SourceResult<BlueboxSnapshot> blueboxResult, BlueboxSnapshot? bluebox,
        SourceResult<DynatraceSnapshot>? dynatraceResult, DynatraceSnapshot? dynatrace,
        DateTimeOffset awaySince)
    {
        if (dynatraceResult is not null)
        {
            if (dynatrace is null)
            {
                return Unavailable<Findings>(dynatraceResult);
            }

            var problems = dynatrace.OpenProblems
                .OrderByDescending(p => p.Severity)
                .ThenByDescending(p => p.StartedAt)
                .Select(p => new Finding(p.Id, p.Title, MapSeverity(p.Severity), p.StartedAt, p.EntityName, Category(p.Category), p.Open ? FindingStatus.Open : FindingStatus.Resolved))
                .ToList();

            return Section.Ok(new Findings(
                FindingsBasis.DynatraceProblems,
                problems.Count,
                dynatrace.OpenProblems.Count(p => p.StartedAt > awaySince),
                problems.Skip(1).Take(MaxFindings).ToList(),
                problems.FirstOrDefault(),
                AutoInvestigations: true));
        }

        if (bluebox is null)
        {
            return Unavailable<Findings>(blueboxResult);
        }

        var open = bluebox.Investigations
            .Where(i => i.Status is BlueboxInvestigationStatus.Open or BlueboxInvestigationStatus.Investigating or BlueboxInvestigationStatus.Escalated)
            .OrderByDescending(i => i.Severity)
            .ThenByDescending(i => i.CreatedAt)
            .Select(i => new Finding(
                i.Id,
                i.EntityName is null ? i.Title : $"{i.EntityName}: {i.Title}",
                i.Severity is { } s ? MapSeverity(s) : Severity.Medium,
                i.CreatedAt,
                i.EntityName,
                Status: i.Status == BlueboxInvestigationStatus.Escalated ? FindingStatus.Open : FindingStatus.Investigating,
                InvestigationId: i.Id))
            .ToList();

        return Section.Ok(new Findings(
            FindingsBasis.InvestigationsBySeverity,
            open.Count,
            open.Count(f => f.StartedAt > awaySince),
            open.Skip(1).Take(MaxFindings).ToList(),
            open.FirstOrDefault(),
            AutoInvestigations: true));
    }

    /// <summary>
    /// Dynatrace problem categories (AVAILABILITY, ERROR, SLOWDOWN, RESOURCE_CONTENTION, CUSTOM_ALERT, …) and
    /// free text from older sources, folded into the five badges of the design (ADR 0019). Anything else that
    /// is not empty is <see cref="FindingCategory.Custom"/>; nothing is no badge.
    /// </summary>
    public static FindingCategory? Category(string? raw)
    {
        if (string.IsNullOrWhiteSpace(raw))
        {
            return null;
        }

        var c = raw.ToUpperInvariant();
        return c.Contains("AVAILAB", StringComparison.Ordinal) || c.Contains("UNAVAILABLE", StringComparison.Ordinal) ? FindingCategory.Availability
            : c.Contains("ERROR", StringComparison.Ordinal) || c.Contains("FAILURE", StringComparison.Ordinal) ? FindingCategory.Error
            : c.Contains("SLOW", StringComparison.Ordinal) || c.Contains("LATENCY", StringComparison.Ordinal) || c.Contains("RESPONSE TIME", StringComparison.Ordinal) ? FindingCategory.Slowdown
            : c.Contains("RESOURCE", StringComparison.Ordinal) || c.Contains("SATURATION", StringComparison.Ordinal) ? FindingCategory.Resource
            : FindingCategory.Custom;
    }

    // ---- environment -----------------------------------------------------------------------

    private static State.Environment ProjectEnvironment(
        SourceResult<BlueboxSnapshot> blueboxResult, BlueboxSnapshot? bluebox,
        SourceResult<DynatraceSnapshot>? dynatraceResult, DynatraceSnapshot? dynatrace)
    {
        if (dynatraceResult is null)
        {
            var attention = bluebox is null
                ? Unavailable<Attention>(blueboxResult)
                : Section.Ok(new Attention(
                    AttentionBasis.BlueboxServices,
                    new Ratio(bluebox.Services.Count(s => s.ProblemCount > 0 || s.Health == BlueboxHealth.Degraded), bluebox.Services.Count)));

            return new State.Environment(
                attention,
                Section.Unavailable<Traffic>(UnavailableReason.DynatraceNotConnected),
                Section.Unavailable<Telemetry>(UnavailableReason.DynatraceNotConnected));
        }

        if (dynatrace is null)
        {
            return new State.Environment(
                Unavailable<Attention>(dynatraceResult),
                Unavailable<Traffic>(dynatraceResult),
                Unavailable<Telemetry>(dynatraceResult),
                Unavailable<Services>(dynatraceResult));
        }

        var a = dynatrace.Attention;
        return new State.Environment(
            Section.Ok(new Attention(AttentionBasis.DynatraceEntities, new Ratio(a.ServicesNeedingAttention, a.ServicesTotal), new Ratio(a.EntitiesNeedingAttention, a.EntitiesTotal), a.KubernetesEntities)),
            Section.Ok(new Traffic(dynatrace.Traffic.RequestsPerMinute, Sparkline(dynatrace.Traffic.Series))),
            Section.Ok(new Telemetry(dynatrace.Telemetry.EventsPerMinute, Sparkline(dynatrace.Telemetry.Series), dynatrace.Telemetry.LastEventAt, new Ratio(dynatrace.Telemetry.SourcesOk, dynatrace.Telemetry.SourcesTotal))),
            dynatrace.Services is { } services ? Section.Ok(TopServices(services)) : Section.Unavailable<Services>(UnavailableReason.SourceError));
    }

    /// <summary>A failed share of requests at or above this is failing (ADR 0021).</summary>
    public const double FailingErrorRate = 0.05;

    /// <summary>A p95 response time at or above this is slow (ADR 0021).</summary>
    public const double SlowP95Ms = 1000;

    public const int MaxServices = 3;

    /// <summary>
    /// The Environment screen's services (ADR 0021): measured ones only (requests in the hour), failing, then
    /// slow, then by traffic; at most <see cref="MaxServices"/>, and how many of the rest are ok.
    /// </summary>
    public static Services TopServices(IReadOnlyList<DynatraceServiceMetrics> metrics)
    {
        var measured = metrics
            .Select(m => (m, Total: m.Requests.Sum()))
            .Where(x => x.Total > 0)
            .Select(x =>
            {
                var errorRate = x.m.Failures / x.Total;
                var status = errorRate >= FailingErrorRate ? ServiceStatus.Failing
                    : x.m.P95Ms >= SlowP95Ms || x.m.HasOpenProblem ? ServiceStatus.Slow
                    : ServiceStatus.Ok;
                var interval = Math.Max(1, x.m.IntervalMinutes);
                var lastComplete = x.m.Requests.Count >= 2 ? x.m.Requests[^2] : x.m.Requests[^1];
                var perMinute = x.m.Requests.Select(r => r / interval).ToList();
                return new ServiceHealth(x.m.Name, status, Math.Round(lastComplete / interval, 1), Math.Round(errorRate, 4), x.m.P95Ms is { } p ? Math.Round(p) : null, Sparkline(perMinute));
            })
            .OrderByDescending(s => s.Status)
            .ThenByDescending(s => s.RequestsPerMin)
            .ToList();

        var top = measured.Take(MaxServices).ToList();
        return new Services(top, measured.Skip(MaxServices).Count(s => s.Status == ServiceStatus.Ok));
    }

    /// <summary>Downsamples to a fixed number of points and normalises to 0–1 so the device never scales.</summary>
    public static IReadOnlyList<double> Sparkline(IReadOnlyList<double> series)
    {
        if (series.Count == 0)
        {
            return Enumerable.Repeat(0d, SparklinePoints).ToList();
        }

        var buckets = new double[SparklinePoints];
        for (var i = 0; i < SparklinePoints; i++)
        {
            var from = i * series.Count / SparklinePoints;
            var to = Math.Max(from + 1, (i + 1) * series.Count / SparklinePoints);
            buckets[i] = series.Skip(from).Take(to - from).Average();
        }

        var max = buckets.Max();
        return max <= 0 ? buckets.Select(_ => 0d).ToList() : buckets.Select(b => Math.Round(b / max, 3)).ToList();
    }

    // ---- github ----------------------------------------------------------------------------

    private static State.GitHub ProjectGitHub(GitHubSnapshot data, DateTimeOffset awaySince)
    {
        var prs = data.OpenPullRequests
            .OrderBy(p => Rank(p.Status))
            .ThenByDescending(p => p.UpdatedAt)
            .Take(MaxListItems)
            .Select(p => new PullRequest(
                p.Repo, p.Number, p.Title, MapPrStatus(p.Status), p.HeadSha, p.UpdatedAt,
                Approvals: p.ApprovalsRequired > 0 ? new Ratio(p.Approvals, p.ApprovalsRequired) : null,
                Checks: p.ChecksTotal > 0 ? new Ratio(p.ChecksPassed, p.ChecksTotal) : null,
                Additions: p.Additions, Deletions: p.Deletions, Files: p.Files,
                Risk: p.Risk is { } r ? MapRisk(r) : null,
                ByBluebox: p.ByBluebox,
                IsNew: p.UpdatedAt > awaySince,
                ChecksState: p.ChecksState switch
                {
                    GitHubChecksState.Failing => ChecksState.Failing,
                    GitHubChecksState.Running => ChecksState.Running,
                    GitHubChecksState.Passing => ChecksState.Passing,
                    _ => null,
                },
                Comments: p.Comments))
            .ToList();

        // "For you" (screen set v2): review requests first, then issues by severity and age.
        var issues = data.Issues
            .OrderBy(i => i.Kind == GitHubIssueKind.ReviewRequested ? 0 : 1)
            .ThenByDescending(i => i.Severity ?? BlueboxSeverity.Low)
            .ThenByDescending(i => i.UpdatedAt)
            .Take(MaxListItems)
            .Select(i => new Issue(
                i.Repo, i.Number, i.Title, i.UpdatedAt,
                i.Severity is { } s ? MapSeverity(s) : null,
                i.Kind == GitHubIssueKind.Assigned ? IssueKind.Assigned : IssueKind.ReviewRequested,
                i.ByBluebox,
                IsNew: i.UpdatedAt > awaySince,
                Type: i.Kind == GitHubIssueKind.Assigned ? i.Type : null))
            .ToList();

        return new State.GitHub(prs, issues);
    }

    private static int Rank(GitHubPullRequestStatus status) => status switch
    {
        GitHubPullRequestStatus.Ready => 0,
        GitHubPullRequestStatus.Review => 1,
        GitHubPullRequestStatus.Running => 2,
        GitHubPullRequestStatus.ChangesRequested => 3,
        GitHubPullRequestStatus.Conflict => 4,
        _ => 5,
    };

    private static PullRequestStatus MapPrStatus(GitHubPullRequestStatus status) => status switch
    {
        GitHubPullRequestStatus.Ready => PullRequestStatus.Ready,
        GitHubPullRequestStatus.Running => PullRequestStatus.Running,
        GitHubPullRequestStatus.ChangesRequested => PullRequestStatus.ChangesRequested,
        GitHubPullRequestStatus.Review => PullRequestStatus.Review,
        GitHubPullRequestStatus.Conflict => PullRequestStatus.Conflict,
        _ => PullRequestStatus.Draft,
    };

    private static Risk MapRisk(GitHubRisk risk) => risk switch
    {
        GitHubRisk.Low => Risk.Low,
        GitHubRisk.Medium => Risk.Medium,
        _ => Risk.High,
    };

    private static History ProjectHistory(GitHubHistory h) =>
        new(h.IssuesOpened, h.IssuesClosed, h.PullRequestsMerged, h.PullRequestsOpen, h.IssuesPerDay, h.PullRequestsMergedPerDay) { Days = h.Days };

    // ---- pickup ----------------------------------------------------------------------------

    private static Pickup ProjectPickup(GitHubHistory history, Section<Investigations> investigations, Section<Findings> findings, State.GitHub gitHub, DateTimeOffset awaySince)
    {
        var autonomy = history.PullRequestsMerged == 0 ? 0 : (double)history.AutoMerged / history.PullRequestsMerged;
        var reports = investigations is Section<Investigations>.Available inv ? inv.Value.Items.Count(i => i.IsNew && i.Status == InvestigationStatus.Resolved) : 0;
        var newFindings = findings is Section<Findings>.Available f ? f.Value.New : 0;
        var newPrs = gitHub.Prs.Count(p => p.IsNew);

        return new Pickup(Math.Round(autonomy, 2), history.AutoMerged, history.PullRequestsMerged, history.Reverted, new Away(awaySince, newFindings, reports, newPrs));
    }

    private static bool CriticalOpen(Section<Findings> findings) =>
        findings is Section<Findings>.Available f &&
        new[] { f.Value.Featured }.Concat(f.Value.Items).Any(x => x is { Severity: Severity.Critical, Status: FindingStatus.Open });

    private static bool Investigating(BlueboxSnapshot? data) =>
        data?.Investigations.Any(i => i.Status is BlueboxInvestigationStatus.Open or BlueboxInvestigationStatus.Investigating) == true;

    // ---- leds ------------------------------------------------------------------------------

    private static Leds ProjectLeds(CubeMode mode, SourceResult<BlueboxSnapshot> bluebox, Section<Investigations> investigations, Section<Findings> findings, State.GitHub gitHub, bool paused)
    {
        if (mode == CubeMode.Incident)
        {
            var red = new Led(LedColor.Red, LedPattern.Breathe);
            return new Leds(red, red, red, red);
        }

        // A critical finding that no agent is working on needs a human: the Bluebox lights go red (not the
        // whole cube; that stays for an escalated investigation). While Bluebox investigates, they spin white.
        var investigating = Investigating(Current(bluebox));
        var front = CriticalOpen(findings) && (!investigating || bluebox is SourceResult<BlueboxSnapshot>.Failed)
            ? new Led(LedColor.Red, LedPattern.Breathe)
            : bluebox is SourceResult<BlueboxSnapshot>.Failed
                ? new Led(LedColor.Off, LedPattern.Solid)
                : investigating
                    ? new Led(LedColor.White, LedPattern.Spin)
                    : new Led(LedColor.Blue, LedPattern.Breathe);

        var back = paused
            ? new Led(LedColor.Amber, LedPattern.Solid)
            : gitHub.Prs.Any(p => p.Status == PullRequestStatus.Ready)
                ? new Led(LedColor.Green, LedPattern.Breathe)
                : gitHub.Prs.Any(p => p.Status == PullRequestStatus.Review) || gitHub.Issues.Count > 0
                    ? new Led(LedColor.Amber, LedPattern.Breathe)
                    : gitHub.Prs.Any(p => p.Status == PullRequestStatus.Running)
                        ? new Led(LedColor.White, LedPattern.Spin)
                        : new Led(LedColor.Blue, LedPattern.Breathe);

        var ambient = new Led(front.Color == LedColor.Off ? LedColor.Blue : front.Color == LedColor.White ? LedColor.Blue : front.Color, LedPattern.Breathe);
        return new Leds(front, back, ambient, ambient);
    }

    // ---- helpers ---------------------------------------------------------------------------

    private static T? Current<T>(SourceResult<T> result)
        where T : class => result switch
        {
            SourceResult<T>.Ok ok => ok.Value,
            SourceResult<T>.Failed failed => failed.LastValue,
            _ => null,
        };

    private static SourceStatus Status<T>(SourceResult<T> result)
        where T : class => result switch
        {
            SourceResult<T>.Ok ok => new SourceStatus(SourceStatusKind.Ok, ok.At),
            SourceResult<T>.Failed failed => new SourceStatus(SourceStatusKind.Error, failed.LastOkAt),
            _ => new SourceStatus(SourceStatusKind.Error),
        };

    private static Section<TSection> Unavailable<TSection>(SourceResult<BlueboxSnapshot> result)
        where TSection : class =>
        Section.Unavailable<TSection>(UnavailableReason.SourceError, (result as SourceResult<BlueboxSnapshot>.Failed)?.LastOkAt);

    private static Section<TSection> Unavailable<TSection>(SourceResult<DynatraceSnapshot> result)
        where TSection : class =>
        Section.Unavailable<TSection>(UnavailableReason.SourceError, (result as SourceResult<DynatraceSnapshot>.Failed)?.LastOkAt);
}
