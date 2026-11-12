using Cube.Core.Projection;
using Cube.Core.Sources;
using Cube.Core.State;
using Xunit;

namespace Cube.Core.Tests;

public sealed class CubeProjectionTests
{
    [Fact]
    public void Mcp_only_tier_marks_dynatrace_backed_sections_unavailable()
    {
        var state = CubeProjection.Project(Fixtures.Inputs());

        Assert.Equal(SourceStatusKind.NotConnected, state.Sources.Dynatrace.Status);
        var traffic = Assert.IsType<Section<Traffic>.NotAvailable>(state.Environment.Traffic);
        Assert.Equal(UnavailableReason.DynatraceNotConnected, traffic.Reason);
        var attention = Assert.IsType<Section<Attention>.Available>(state.Environment.Attention);
        Assert.Equal(AttentionBasis.BlueboxServices, attention.Value.Basis);
        Assert.Equal(new Ratio(1, 2), attention.Value.Services);
    }

    [Fact]
    public void Routines_are_always_unavailable_until_bluebox_exposes_them()
    {
        var state = CubeProjection.Project(Fixtures.Inputs(dynatrace: SourceResult.Ok(Fixtures.Dynatrace(), Fixtures.Now)));

        var routines = Assert.IsType<Section<Routines>.NotAvailable>(state.Routines);
        Assert.Equal(UnavailableReason.NotSupportedBySource, routines.Reason);
    }

    [Fact]
    public void Findings_use_dynatrace_problems_when_connected_and_investigations_otherwise()
    {
        var mcpOnly = CubeProjection.Project(Fixtures.Inputs());
        var withDynatrace = CubeProjection.Project(Fixtures.Inputs(dynatrace: SourceResult.Ok(Fixtures.Dynatrace(), Fixtures.Now)));

        Assert.Equal(FindingsBasis.InvestigationsBySeverity, Assert.IsType<Section<Findings>.Available>(mcpOnly.Findings).Value.Basis);
        var dt = Assert.IsType<Section<Findings>.Available>(withDynatrace.Findings).Value;
        Assert.Equal(FindingsBasis.DynatraceProblems, dt.Basis);
        Assert.Equal("P-1", dt.Featured?.Id);
    }

    [Fact]
    public void Escalated_investigation_turns_the_cube_into_incident_mode_with_red_leds()
    {
        var inputs = Fixtures.Inputs(bluebox: SourceResult.Ok(Fixtures.Bluebox(Fixtures.Investigation(status: BlueboxInvestigationStatus.Escalated)), Fixtures.Now));

        var state = CubeProjection.Project(inputs);

        Assert.Equal(CubeMode.Incident, state.Mode);
        Assert.NotNull(state.Incident);
        Assert.Equal("inv-1", state.Incident!.InvestigationId);
        Assert.All(new[] { state.Leds.Front, state.Leds.Back, state.Leds.Left, state.Leds.Right }, led => Assert.Equal(LedColor.Red, led.Color));
    }

    [Fact]
    public void Critical_finding_with_no_investigation_running_turns_the_bluebox_lights_red()
    {
        var critical = Fixtures.Dynatrace() with
        {
            OpenProblems = [new DynatraceProblem("P-26096", "Browser monitor global outage", "DynaRide", "AVAILABILITY", BlueboxSeverity.Critical, Fixtures.Now.AddDays(-9), true)],
        };
        var reportReady = Fixtures.Bluebox(Fixtures.Investigation(status: BlueboxInvestigationStatus.Resolved));

        var state = CubeProjection.Project(Fixtures.Inputs(bluebox: SourceResult.Ok(reportReady, Fixtures.Now), dynatrace: SourceResult.Ok(critical, Fixtures.Now)));

        Assert.Equal(CubeMode.Normal, state.Mode);
        Assert.Equal(new Led(LedColor.Red, LedPattern.Breathe), state.Leds.Front);
        Assert.Equal(LedColor.Red, state.Leds.Left.Color);
        Assert.Equal(LedColor.Red, state.Leds.Right.Color);
        Assert.NotEqual(LedColor.Red, state.Leds.Back.Color);
    }

    [Fact]
    public void Critical_finding_being_investigated_spins_white_and_a_high_one_stays_blue()
    {
        var critical = Fixtures.Dynatrace() with
        {
            OpenProblems = [new DynatraceProblem("P-2", "Outage", "svc", "AVAILABILITY", BlueboxSeverity.Critical, Fixtures.Now.AddHours(-1), true)],
        };
        var investigating = CubeProjection.Project(Fixtures.Inputs(dynatrace: SourceResult.Ok(critical, Fixtures.Now)));
        var highOnly = CubeProjection.Project(Fixtures.Inputs(
            bluebox: SourceResult.Ok(Fixtures.Bluebox(Fixtures.Investigation(status: BlueboxInvestigationStatus.Resolved)), Fixtures.Now),
            dynatrace: SourceResult.Ok(Fixtures.Dynatrace(), Fixtures.Now)));

        Assert.Equal(new Led(LedColor.White, LedPattern.Spin), investigating.Leds.Front);
        Assert.Equal(LedColor.Blue, highOnly.Leds.Front.Color);
    }

    [Fact]
    public void Critical_finding_turns_bluebox_lights_red_when_poll_fails_with_cached_investigation()
    {
        var critical = Fixtures.Dynatrace() with
        {
            OpenProblems = [new DynatraceProblem("P-2", "Outage", "svc", "AVAILABILITY", BlueboxSeverity.Critical, Fixtures.Now.AddHours(-1), true)],
        };
        var last = Fixtures.Bluebox(Fixtures.Investigation());
        var inputs = Fixtures.Inputs(
            bluebox: SourceResult.Failed(Fixtures.Now.AddMinutes(-10), last),
            dynatrace: SourceResult.Ok(critical, Fixtures.Now));

        var state = CubeProjection.Project(inputs);

        Assert.Equal(new Led(LedColor.Red, LedPattern.Breathe), state.Leds.Front);
        Assert.Equal(LedColor.Red, state.Leds.Left.Color);
        Assert.Equal(LedColor.Red, state.Leds.Right.Color);
    }

    [Fact]
    public void Archived_and_cancelled_investigations_are_not_shown()
    {
        var inputs = Fixtures.Inputs(bluebox: SourceResult.Ok(Fixtures.Bluebox(
            Fixtures.Investigation("a", BlueboxInvestigationStatus.Archived),
            Fixtures.Investigation("b", BlueboxInvestigationStatus.Cancelled),
            Fixtures.Investigation("c", BlueboxInvestigationStatus.Resolved)), Fixtures.Now));

        var inv = Assert.IsType<Section<Investigations>.Available>(CubeProjection.Project(inputs).Investigations).Value;

        Assert.Equal(1, inv.Total);
        Assert.Equal("c", Assert.Single(inv.Items).Id);
        Assert.Equal(InvestigationStatus.Resolved, inv.Items[0].Status);
    }

    [Fact]
    public void Bluebox_poll_failure_keeps_last_value_but_reports_error_and_dark_front_window()
    {
        var last = Fixtures.Bluebox(Fixtures.Investigation());
        var inputs = Fixtures.Inputs(bluebox: SourceResult.Failed(Fixtures.Now.AddMinutes(-10), last));

        var state = CubeProjection.Project(inputs);

        Assert.Equal(SourceStatusKind.Error, state.Sources.Bluebox.Status);
        Assert.Equal(Fixtures.Now.AddMinutes(-10), state.Sources.Bluebox.LastOkAt);
        Assert.IsType<Section<Investigations>.Available>(state.Investigations);
        Assert.Equal(LedColor.Off, state.Leds.Front.Color);
    }

    [Fact]
    public void Bluebox_poll_failure_without_last_value_marks_sections_source_error()
    {
        var state = CubeProjection.Project(Fixtures.Inputs(bluebox: SourceResult.Failed<BlueboxSnapshot>(Fixtures.Now.AddMinutes(-10))));

        var inv = Assert.IsType<Section<Investigations>.NotAvailable>(state.Investigations);
        Assert.Equal(UnavailableReason.SourceError, inv.Reason);
        Assert.Equal(Fixtures.Now.AddMinutes(-10), inv.AsOf);
    }

    [Fact]
    public void GitHub_poll_failure_without_last_value_still_projects_and_reports_error()
    {
        var state = CubeProjection.Project(Fixtures.Inputs(github: SourceResult.Failed<GitHubSnapshot>()));

        Assert.Equal(SourceStatusKind.Error, state.Sources.GitHub.Status);
        Assert.Empty(state.GitHub.Prs);
        Assert.Empty(state.GitHub.Issues);
        Assert.Equal(30, state.History.IssuesPerDay.Count);
        Assert.Equal(0, state.Pickup.Total);
        Assert.IsType<Section<Investigations>.Available>(state.Investigations);
    }

    [Fact]
    public void GitHub_poll_failure_keeps_last_value_and_reports_error()
    {
        var last = Fixtures.GitHub(Fixtures.Pr(4, GitHubPullRequestStatus.Ready));
        var state = CubeProjection.Project(Fixtures.Inputs(github: SourceResult.Failed(Fixtures.Now.AddMinutes(-10), last)));

        Assert.Equal(SourceStatusKind.Error, state.Sources.GitHub.Status);
        Assert.Equal(Fixtures.Now.AddMinutes(-10), state.Sources.GitHub.LastOkAt);
        Assert.Equal(4, Assert.Single(state.GitHub.Prs).Number);
    }

    [Fact]
    public void Ready_pr_lights_the_github_window_green_and_sorts_first()
    {
        var inputs = Fixtures.Inputs(github: SourceResult.Ok(Fixtures.GitHub(
            Fixtures.Pr(5, GitHubPullRequestStatus.Running, Fixtures.Now),
            Fixtures.Pr(4, GitHubPullRequestStatus.Ready, Fixtures.Now.AddHours(-3))), Fixtures.Now));

        var state = CubeProjection.Project(inputs);

        Assert.Equal(LedColor.Green, state.Leds.Back.Color);
        Assert.Equal(4, state.GitHub.Prs[0].Number);
        Assert.Equal(PullRequestStatus.Ready, state.GitHub.Prs[0].Status);
    }

    [Fact]
    public void Paused_device_forces_amber_github_window_and_echoes_the_flag()
    {
        var state = CubeProjection.Project(Fixtures.Inputs(paused: true));

        Assert.True(state.AutoMergePaused);
        Assert.Equal(new Led(LedColor.Amber, LedPattern.Solid), state.Leds.Back);
    }

    [Fact]
    public void Pickup_autonomy_is_auto_merged_over_merged_and_away_counts_what_is_new()
    {
        var inputs = Fixtures.Inputs(
            bluebox: SourceResult.Ok(Fixtures.Bluebox(
                Fixtures.Investigation("new", BlueboxInvestigationStatus.Resolved, createdAt: Fixtures.Now.AddMinutes(-30)),
                Fixtures.Investigation("old", BlueboxInvestigationStatus.Resolved, createdAt: Fixtures.Now.AddDays(-1))), Fixtures.Now),
            github: SourceResult.Ok(Fixtures.GitHub(Fixtures.Pr(4, GitHubPullRequestStatus.Ready, Fixtures.Now.AddMinutes(-5))), Fixtures.Now));

        var pickup = CubeProjection.Project(inputs).Pickup;

        Assert.Equal(0.76, pickup.Autonomy);
        Assert.Equal(29, pickup.Merged);
        Assert.Equal(1, pickup.Reverted);
        Assert.Equal(1, pickup.Away!.Reports);
        Assert.Equal(1, pickup.Away.Prs);
    }

    [Fact]
    public void Sparkline_is_normalised_to_a_fixed_length()
    {
        var line = CubeProjection.Sparkline(Enumerable.Range(1, 60).Select(i => (double)i).ToList());

        Assert.Equal(18, line.Count);
        Assert.Equal(1, line.Max());
        Assert.True(line.SequenceEqual(line.OrderBy(x => x)));
    }

    [Fact]
    public void Projected_state_round_trips_through_the_contract_json()
    {
        var state = CubeProjection.Project(Fixtures.Inputs(dynatrace: SourceResult.Ok(Fixtures.Dynatrace(), Fixtures.Now)));

        var json = CubeStateJson.Serialize(state);
        var back = CubeStateJson.Deserialize(json);

        Assert.Equal(json, CubeStateJson.Serialize(back));
        Assert.InRange(json.Length, 1, 8 * 1024);
    }

    [Theory]
    [InlineData("AVAILABILITY", FindingCategory.Availability)]
    [InlineData("MONITORING_UNAVAILABLE", FindingCategory.Availability)]
    [InlineData("ERROR", FindingCategory.Error)]
    [InlineData("Error rate anomaly", FindingCategory.Error)]
    [InlineData("SLOWDOWN", FindingCategory.Slowdown)]
    [InlineData("RESOURCE_CONTENTION", FindingCategory.Resource)]
    [InlineData("CUSTOM_ALERT", FindingCategory.Custom)]
    [InlineData("INFO", FindingCategory.Custom)]
    [InlineData(null, null)]
    [InlineData(" ", null)]
    public void Finding_categories_fold_into_the_five_badges(string? raw, FindingCategory? expected) =>
        Assert.Equal(expected, CubeProjection.Category(raw));

    [Fact]
    public void Dynatrace_findings_carry_their_badge_category()
    {
        var state = CubeProjection.Project(Fixtures.Inputs(dynatrace: SourceResult.Ok(Fixtures.Dynatrace(), Fixtures.Now)));

        var findings = Assert.IsType<Section<Findings>.Available>(state.Findings).Value;
        Assert.Equal(FindingCategory.Error, (findings.Featured ?? findings.Items[0]).Category);
    }

    [Fact]
    public void Review_requests_come_first_and_only_issues_carry_a_type()
    {
        var github = new GitHubSnapshot(
            [],
            [
                new GitHubIssue("example/app", 1, "A bug", BlueboxSeverity.High, GitHubIssueKind.Assigned, false, Fixtures.Now.AddMinutes(-5), "Bug"),
                new GitHubIssue("example/app", 2, "Please review", null, GitHubIssueKind.ReviewRequested, false, Fixtures.Now.AddHours(-3), "Bug"),
            ],
            Fixtures.History());

        var issues = CubeProjection.Project(Fixtures.Inputs(github: SourceResult.Ok(github, Fixtures.Now))).GitHub.Issues;

        Assert.Equal([2, 1], issues.Select(i => i.Number));
        Assert.Null(issues[0].Type);
        Assert.Equal("Bug", issues[1].Type);
    }

    [Fact]
    public void Pull_requests_carry_their_checks_state_and_comment_count()
    {
        var running = Fixtures.Pr(4, GitHubPullRequestStatus.Running) with { ChecksState = GitHubChecksState.Running, Comments = 3 };
        var noChecks = Fixtures.Pr(5, GitHubPullRequestStatus.Review);

        var state = CubeProjection.Project(Fixtures.Inputs(github: SourceResult.Ok(Fixtures.GitHub(running, noChecks), Fixtures.Now)));
        var json = CubeStateJson.Serialize(state);

        var a = state.GitHub.Prs.Single(p => p.Number == 4);
        var b = state.GitHub.Prs.Single(p => p.Number == 5);
        Assert.Equal(ChecksState.Running, a.ChecksState);
        Assert.Equal(3, a.Comments);
        Assert.Null(b.ChecksState);
        Assert.Equal(0, b.Comments);
        Assert.Contains("\"checksState\":\"running\"", json, StringComparison.Ordinal);
    }

    private static DynatraceServiceMetrics Svc(string name, double perInterval, double failures, double? p95, bool problem = false) =>
        new($"SERVICE-{name}", name, Enumerable.Repeat(perInterval, 12).ToList(), failures, p95, 5, problem);

    [Fact]
    public void Top_services_are_the_worst_first_and_count_the_healthy_rest()
    {
        var services = CubeProjection.TopServices([
            Svc("busy-ok", 6000, 0, 120),
            Svc("slow", 500, 0, 1800),
            Svc("failing", 100, 120, 200),
            Svc("quiet-ok", 50, 0, 80),
            Svc("problem", 300, 0, 200, problem: true),
            Svc("unmeasured", 0, 0, null),
        ]);

        Assert.Equal(["failing", "slow", "problem"], services.Items.Select(s => s.Name));
        Assert.Equal([ServiceStatus.Failing, ServiceStatus.Slow, ServiceStatus.Slow], services.Items.Select(s => s.Status));
        Assert.Equal(2, services.Healthy);
        Assert.Equal(20, services.Items[0].RequestsPerMin);
        Assert.Equal(0.1, services.Items[0].ErrorRate);
        Assert.All(services.Items, s => Assert.Equal(18, s.Sparkline.Count));
    }

    [Fact]
    public void Without_service_metrics_the_section_is_a_source_error()
    {
        var state = CubeProjection.Project(Fixtures.Inputs(dynatrace: SourceResult.Ok(Fixtures.Dynatrace(), Fixtures.Now)));

        var services = Assert.IsType<Section<Services>.NotAvailable>(state.Environment.Services);
        Assert.Equal(UnavailableReason.SourceError, services.Reason);
    }
}

