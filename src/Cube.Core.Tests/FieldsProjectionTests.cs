using Cube.Core.Projection;
using Cube.Core.Sources;
using Cube.Core.State;
using Xunit;

namespace Cube.Core.Tests;

/// <summary>The three top fields (ADR 0010), through the full projection.</summary>
public sealed class FieldsProjectionTests
{
    private static readonly DateTimeOffset Now = Fixtures.Now;

    private static readonly Field Grey = new(FieldColor.Grey, LedPattern.Solid);
    private static readonly Field Calm = new(FieldColor.Blue, LedPattern.Breathe);
    private static readonly Field Dark = new(FieldColor.Off, LedPattern.Solid);

    private static DynatraceSnapshot Critical() => Fixtures.Dynatrace() with
    {
        OpenProblems = [new DynatraceProblem("P-2", "Outage", "svc", "AVAILABILITY", BlueboxSeverity.Critical, Now.AddHours(-1), true)],
    };

    private static SourceResult<BlueboxSnapshot> Quiet() =>
        SourceResult.Ok(Fixtures.Bluebox(Fixtures.Investigation(status: BlueboxInvestigationStatus.Resolved)), Now);

    private static LedFields Fields(Inputs inputs) => CubeProjection.Project(inputs).Leds.Fields!;

    private static LedFields Repo(params GitHubPullRequest[] prs) =>
        Fields(Fixtures.Inputs(github: SourceResult.Ok(Fixtures.GitHub(prs), Now)));

    private static LedFields Coding(params (AgentState State, int MinutesAgo)[] sessions) =>
        Fields(Fixtures.Inputs() with
        {
            Agents = new AgentInputs(true, Now, sessions.Select((s, i) => new ClaudeCodeSession($"s{i}", "cube", s.State, Now.AddMinutes(-s.MinutesAgo), Now.AddMinutes(-s.MinutesAgo))).ToList(), null),
        });

    [Fact]
    public void Incident_turns_every_field_red()
    {
        var inputs = Fixtures.Inputs(bluebox: SourceResult.Ok(Fixtures.Bluebox(Fixtures.Investigation(status: BlueboxInvestigationStatus.Escalated)), Now));

        var red = new Field(FieldColor.Red, LedPattern.Breathe);
        Assert.Equal(new LedFields(red, red, red), Fields(inputs));
    }

    // ---- observe ---------------------------------------------------------------------------

    [Fact]
    public void Observe_spins_white_while_bluebox_investigates()
    {
        Assert.Equal(new Field(FieldColor.White, LedPattern.Spin), Fields(Fixtures.Inputs()).Observe);
    }

    [Fact]
    public void Observe_breathes_blue_when_all_is_well()
    {
        Assert.Equal(Calm, Fields(Fixtures.Inputs(bluebox: Quiet())).Observe);
    }

    [Fact]
    public void Observe_breathes_red_for_a_critical_finding_nobody_works_on()
    {
        var fields = Fields(Fixtures.Inputs(bluebox: Quiet(), dynatrace: SourceResult.Ok(Critical(), Now)));

        Assert.Equal(new Field(FieldColor.Red, LedPattern.Breathe), fields.Observe);
    }

    [Fact]
    public void Observe_alternates_red_and_white_for_a_critical_finding_while_bluebox_investigates()
    {
        var fields = Fields(Fixtures.Inputs(dynatrace: SourceResult.Ok(Critical(), Now)));

        Assert.Equal(new Field(FieldColor.Red, LedPattern.Pulse, FieldColor.White), fields.Observe);
    }

    [Fact]
    public void Observe_is_grey_when_bluebox_fails_and_red_if_a_critical_finding_is_open()
    {
        var failed = SourceResult.Failed(Now.AddMinutes(-10), Fixtures.Bluebox(Fixtures.Investigation()));

        Assert.Equal(Grey, Fields(Fixtures.Inputs(bluebox: failed)).Observe);
        Assert.Equal(new Field(FieldColor.Red, LedPattern.Breathe), Fields(Fixtures.Inputs(bluebox: failed, dynatrace: SourceResult.Ok(Critical(), Now))).Observe);
    }

    [Fact]
    public void Observe_is_grey_when_findings_are_unavailable_unless_bluebox_investigates()
    {
        var dynatraceDown = SourceResult.Failed<DynatraceSnapshot>(Now.AddMinutes(-10));

        Assert.Equal(Grey, Fields(Fixtures.Inputs(bluebox: Quiet(), dynatrace: dynatraceDown)).Observe);
        Assert.Equal(new Field(FieldColor.White, LedPattern.Spin), Fields(Fixtures.Inputs(dynatrace: dynatraceDown)).Observe);
    }

    // ---- repo ------------------------------------------------------------------------------

    [Fact]
    public void Repo_breathes_green_for_a_ready_pull_request()
    {
        Assert.Equal(new Field(FieldColor.Green, LedPattern.Breathe), Repo(Fixtures.Pr(4, GitHubPullRequestStatus.Ready)).Repo);
    }

    [Fact]
    public void Repo_breathes_amber_for_a_review_or_an_assigned_issue()
    {
        var issue = new GitHubIssue("example/app", 12, "Bug", null, GitHubIssueKind.Assigned, false, Now);
        var withIssue = Fields(Fixtures.Inputs(github: SourceResult.Ok(Fixtures.GitHub() with { Issues = [issue] }, Now)));

        Assert.Equal(new Field(FieldColor.Amber, LedPattern.Breathe), Repo(Fixtures.Pr(4, GitHubPullRequestStatus.Review)).Repo);
        Assert.Equal(new Field(FieldColor.Amber, LedPattern.Breathe), withIssue.Repo);
    }

    [Fact]
    public void Repo_spins_white_while_checks_run_and_breathes_red_for_failing_checks()
    {
        Assert.Equal(new Field(FieldColor.White, LedPattern.Spin), Repo(Fixtures.Pr(4, GitHubPullRequestStatus.Running)).Repo);
        Assert.Equal(new Field(FieldColor.Red, LedPattern.Breathe), Repo(Fixtures.Pr(4, GitHubPullRequestStatus.ChangesRequested)).Repo);
    }

    [Fact]
    public void Repo_breathes_blue_with_nothing_to_do()
    {
        Assert.Equal(Calm, Repo().Repo);
        Assert.Equal(Calm, Repo(Fixtures.Pr(4, GitHubPullRequestStatus.Draft), Fixtures.Pr(5, GitHubPullRequestStatus.Conflict)).Repo);
    }

    [Fact]
    public void Repo_alternates_green_and_red_for_a_ready_pull_request_next_to_a_failing_one()
    {
        var fields = Repo(Fixtures.Pr(4, GitHubPullRequestStatus.Ready), Fixtures.Pr(5, GitHubPullRequestStatus.ChangesRequested));

        Assert.Equal(new Field(FieldColor.Green, LedPattern.Pulse, FieldColor.Red), fields.Repo);
    }

    [Fact]
    public void Repo_shows_the_two_most_important_states_when_more_apply()
    {
        var all = Repo(
            Fixtures.Pr(4, GitHubPullRequestStatus.Running),
            Fixtures.Pr(5, GitHubPullRequestStatus.Review),
            Fixtures.Pr(6, GitHubPullRequestStatus.Ready),
            Fixtures.Pr(7, GitHubPullRequestStatus.ChangesRequested));
        var noReady = Repo(Fixtures.Pr(4, GitHubPullRequestStatus.Running), Fixtures.Pr(5, GitHubPullRequestStatus.Review));

        Assert.Equal(new Field(FieldColor.Green, LedPattern.Pulse, FieldColor.Red), all.Repo);
        Assert.Equal(new Field(FieldColor.Amber, LedPattern.Pulse, FieldColor.White), noReady.Repo);
    }

    [Fact]
    public void Repo_is_amber_solid_while_auto_merge_is_paused_and_grey_when_github_fails()
    {
        Assert.Equal(new Field(FieldColor.Amber, LedPattern.Solid), Fields(Fixtures.Inputs(paused: true)).Repo);
        Assert.Equal(Grey, Fields(Fixtures.Inputs(github: SourceResult.Failed(Now.AddMinutes(-5), Fixtures.GitHub(Fixtures.Pr(4, GitHubPullRequestStatus.Ready))))).Repo);
    }

    // ---- coding ----------------------------------------------------------------------------

    [Fact]
    public void Coding_is_dark_without_an_agent_source_or_sessions_and_grey_when_the_source_fails()
    {
        var unavailable = Fixtures.Inputs() with
        {
            Agents = new AgentInputs(false, null, [], SourceResult.Failed<CopilotSnapshot>(Now.AddHours(-1))),
        };

        Assert.Equal(Dark, Fields(Fixtures.Inputs()).Coding);
        Assert.Equal(Dark, Coding().Coding);
        Assert.Equal(Grey, Fields(unavailable).Coding);
    }

    [Fact]
    public void Coding_pulses_amber_when_a_session_waits_for_the_owner()
    {
        Assert.Equal(new Field(FieldColor.Amber, LedPattern.Pulse), Coding((AgentState.NeedsApproval, 1)).Coding);
    }

    [Fact]
    public void Coding_breathes_red_for_a_failed_session_and_spins_white_while_one_works()
    {
        Assert.Equal(new Field(FieldColor.Red, LedPattern.Breathe), Coding((AgentState.Failed, 1)).Coding);
        Assert.Equal(new Field(FieldColor.White, LedPattern.Spin), Coding((AgentState.Working, 1)).Coding);
    }

    [Fact]
    public void Coding_flashes_green_for_two_minutes_after_a_session_finished()
    {
        Assert.Equal(new Field(FieldColor.Green, LedPattern.Pulse), Coding((AgentState.Done, 1)).Coding);
        Assert.Equal(Dark, Coding((AgentState.Done, 3)).Coding);
    }

    [Fact]
    public void Coding_alternates_amber_and_red_for_a_waiting_and_a_failed_session()
    {
        Assert.Equal(new Field(FieldColor.Amber, LedPattern.Pulse, FieldColor.Red), Coding((AgentState.Failed, 2), (AgentState.NeedsAnswer, 1)).Coding);
    }

    [Fact]
    public void Coding_shows_the_two_most_important_states_when_more_apply()
    {
        Assert.Equal(new Field(FieldColor.Amber, LedPattern.Pulse, FieldColor.Red), Coding((AgentState.Done, 1), (AgentState.Working, 1), (AgentState.Failed, 2), (AgentState.NeedsReview, 1)).Coding);
        Assert.Equal(new Field(FieldColor.White, LedPattern.Pulse, FieldColor.Green), Coding((AgentState.Done, 1), (AgentState.Working, 1)).Coding);
    }

    // ---- serialisation ---------------------------------------------------------------------

    [Fact]
    public void Twin_without_fields_still_reads_and_writes_without_them()
    {
        var json = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "examples", "tier-mcp-only.json"));
        var node = System.Text.Json.Nodes.JsonNode.Parse(json)!;
        node["leds"]!.AsObject().Remove("fields");

        var state = CubeStateJson.Deserialize(node.ToJsonString());

        Assert.Null(state.Leds.Fields);
        Assert.DoesNotContain("\"fields\"", CubeStateJson.Serialize(state), StringComparison.Ordinal);
    }

    [Fact]
    public void Field_serialises_alt_only_when_it_alternates()
    {
        var single = System.Text.Json.JsonSerializer.Serialize(Grey, CubeStateJson.Options);
        var pair = System.Text.Json.JsonSerializer.Serialize(new Field(FieldColor.Green, LedPattern.Pulse, FieldColor.Red), CubeStateJson.Options);

        Assert.Equal("""{"color":"grey","pattern":"solid"}""", single);
        Assert.Equal("""{"color":"green","pattern":"pulse","alt":"red"}""", pair);
    }
}
