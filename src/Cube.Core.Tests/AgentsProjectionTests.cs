using Cube.Core.Projection;
using Cube.Core.Sources;
using Cube.Core.State;
using Xunit;

namespace Cube.Core.Tests;

public sealed class AgentsProjectionTests
{
    private static readonly DateTimeOffset Now = Fixtures.Now;

    private static ClaudeCodeSession Claude(string id, AgentState state, int minutesAgo, string? detail = null, string project = "cube") =>
        new(id, project, state, Now.AddMinutes(-minutesAgo), Now.AddMinutes(-minutesAgo), detail);

    private static CopilotPullRequest Pr(int number, bool open = true, bool draft = true, bool merged = false, bool review = false, bool failed = false, int minutesAgo = 5) =>
        new("example/app", number, open, draft, merged, review, failed, Now.AddHours(-1), Now.AddMinutes(-minutesAgo), open ? null : Now.AddMinutes(-minutesAgo));

    private static AgentInputs Inputs(IReadOnlyList<ClaudeCodeSession>? claude = null, SourceResult<CopilotSnapshot>? copilot = null, bool connected = true) =>
        new(connected, connected ? Now.AddMinutes(-1) : null, claude ?? [], copilot);

    private static Agents Ok(AgentInputs inputs) =>
        Assert.IsType<Section<Agents>.Available>(AgentsProjection.Project(inputs, Now)).Value;

    [Fact]
    public void No_connected_source_leaves_the_section_out()
    {
        Assert.Null(AgentsProjection.Project(null, Now));
        Assert.Null(AgentsProjection.Project(Inputs(connected: false), Now));
        Assert.Null(CubeProjection.Project(Fixtures.Inputs()).Agents);
    }

    [Fact]
    public void Copilot_failure_without_claude_code_and_without_earlier_data_is_unavailable()
    {
        var section = AgentsProjection.Project(Inputs(connected: false, copilot: SourceResult.Failed<CopilotSnapshot>(Now.AddHours(-1))), Now);

        var unavailable = Assert.IsType<Section<Agents>.NotAvailable>(section);
        Assert.Equal(UnavailableReason.SourceError, unavailable.Reason);
        Assert.Equal(Now.AddHours(-1), unavailable.AsOf);
    }

    [Fact]
    public void Copilot_failure_keeps_the_last_good_work_and_says_error()
    {
        var kept = new CopilotSnapshot([Pr(41)], []);

        var agents = Ok(Inputs(connected: false, copilot: SourceResult.Failed(Now.AddMinutes(-3), kept)));

        Assert.Equal(SourceStatusKind.Error, agents.Sources.Copilot.Status);
        Assert.Equal(SourceStatusKind.NotConnected, agents.Sources.ClaudeCode.Status);
        Assert.Single(agents.Sessions);
    }

    [Fact]
    public void Sessions_are_sorted_waiting_first_then_failed_working_done_idle()
    {
        var agents = Ok(Inputs(
        [
            Claude("idle", AgentState.Idle, 2),
            Claude("done", AgentState.Done, 1),
            Claude("work", AgentState.Working, 1, "Edit"),
            Claude("fail", AgentState.Failed, 3, "rate_limit"),
            Claude("ask", AgentState.NeedsAnswer, 9),
            Claude("approve", AgentState.NeedsApproval, 4, "Bash"),
        ]));

        Assert.Equal(["approve", "ask", "fail", "work"], agents.Sessions.Select(s => s.Id));
        Assert.Equal(6, agents.Total);
        Assert.Equal(2, agents.Waiting);
        Assert.Equal(1, agents.Failed);
        Assert.Equal(1, agents.Working);
        Assert.Equal(AgentHero.NeedYou, agents.Hero);
    }

    [Theory]
    [InlineData(AgentState.Failed, AgentHero.Failed)]
    [InlineData(AgentState.Working, AgentHero.Working)]
    [InlineData(AgentState.Done, AgentHero.Sessions)]
    public void Hero_shows_the_most_urgent_count(AgentState state, AgentHero hero)
    {
        Assert.Equal(hero, Ok(Inputs([Claude("a", state, 1), Claude("b", AgentState.Idle, 1)])).Hero);
    }

    [Fact]
    public void Retention_turns_finished_and_silent_sessions_idle_and_drops_old_ones()
    {
        var agents = Ok(Inputs(
        [
            Claude("done-recent", AgentState.Done, 29),
            Claude("done-old", AgentState.Done, 31),
            Claude("failed-old", AgentState.Failed, 45, "server_error"),
            Claude("working-silent", AgentState.Working, 16, "Bash"),
            Claude("working", AgentState.Working, 14, "Bash"),
            Claude("approval-waiting", AgentState.NeedsApproval, 120, "Bash"),
            Claude("gone", AgentState.NeedsApproval, 24 * 60),
        ]));

        var byId = agents.Sessions.ToDictionary(s => s.Id);
        Assert.Equal(6, agents.Total);
        Assert.DoesNotContain("gone", byId.Keys);
        Assert.Equal(AgentState.NeedsApproval, byId["approval-waiting"].State);
        Assert.Equal(AgentState.Working, byId["working"].State);
        Assert.Equal(AgentState.Done, byId["done-recent"].State);

        var aged = AgentsProjection.Age(new AgentSession("x", AgentSource.ClaudeCode, "cube", AgentState.Working, Now.AddMinutes(-40), Now.AddMinutes(-16), "Bash"), Now)!;
        Assert.Equal(AgentState.Idle, aged.State);
        Assert.Null(aged.Detail);
        Assert.Equal(Now.AddMinutes(-16), aged.Since);
        Assert.Equal(AgentState.Idle, AgentsProjection.Age(new AgentSession("y", AgentSource.ClaudeCode, "cube", AgentState.Failed, Now.AddMinutes(-31), Now.AddMinutes(-31)), Now)!.State);
    }

    [Fact]
    public void At_most_four_sessions_are_listed_and_the_total_counts_the_rest()
    {
        var agents = Ok(Inputs(Enumerable.Range(1, 7).Select(i => Claude($"s{i}", AgentState.Working, i)).ToList()));

        Assert.Equal(AgentsProjection.MaxSessions, agents.Sessions.Count);
        Assert.Equal(7, agents.Total);
        Assert.Equal(["s1", "s2", "s3", "s4"], agents.Sessions.Select(s => s.Id));
    }

    [Fact]
    public void Copilot_pull_requests_map_to_working_review_failed_and_done()
    {
        var snapshot = new CopilotSnapshot(
        [
            Pr(1),
            Pr(2, review: true),
            Pr(3, draft: false),
            Pr(4, failed: true, review: true),
            Pr(5, open: false, merged: true),
            Pr(6, open: false),
        ], []);

        var sessions = AgentsProjection.Copilot(snapshot).ToDictionary(s => s.Detail!.Split(' ')[1]);

        Assert.Equal(AgentState.Working, sessions["#1"].State);
        Assert.Equal(AgentState.NeedsReview, sessions["#2"].State);
        Assert.Equal(AgentState.NeedsReview, sessions["#3"].State);
        Assert.Equal(AgentState.Failed, sessions["#4"].State);
        Assert.Equal("PR #4 checks", sessions["#4"].Detail);
        Assert.Equal(AgentState.Done, sessions["#5"].State);
        Assert.Equal("PR #5 merged", sessions["#5"].Detail);
        Assert.Equal("PR #6 closed", sessions["#6"].Detail);
        Assert.All(sessions.Values, s => Assert.Equal("app", s.Project));
        Assert.All(sessions.Values, s => Assert.Equal(AgentSource.Copilot, s.Source));
        Assert.Equal("app#1", sessions["#1"].Id);
    }

    [Fact]
    public void Copilot_issue_counts_as_working_only_until_its_linked_pull_request_exists()
    {
        var issue = new CopilotIssue("example/app", 12, Now.AddHours(-2), Now.AddMinutes(-3), [13]);

        var before = AgentsProjection.Copilot(new CopilotSnapshot([], [issue])).Single();
        var after = AgentsProjection.Copilot(new CopilotSnapshot([Pr(13)], [issue])).ToList();

        Assert.Equal(AgentState.Working, before.State);
        Assert.Equal("issue #12", before.Detail);
        Assert.Single(after);
        Assert.Equal("PR #13", after[0].Detail);
    }

    [Fact]
    public void A_pull_request_for_another_issue_does_not_hide_an_assigned_issue()
    {
        var older = new CopilotIssue("example/app", 12, Now.AddHours(-5), Now.AddMinutes(-3), []);
        var other = new CopilotIssue("example/app", 10, Now.AddHours(-6), Now.AddMinutes(-4), [13]);

        var sessions = AgentsProjection.Copilot(new CopilotSnapshot([Pr(13)], [older, other])).Select(s => s.Detail).ToList();

        Assert.Equal(["PR #13", "issue #12"], sessions);
    }

    [Fact]
    public void A_check_failing_long_after_the_last_push_counts_from_the_failure()
    {
        var pr = Pr(41, failed: true, minutesAgo: 90) with { ChecksFailedAt = Now.AddMinutes(-2) };

        var agents = Ok(Inputs(connected: false, copilot: SourceResult.Ok(new CopilotSnapshot([pr], []), Now)));

        Assert.Equal(AgentState.Failed, agents.Sessions.Single().State);
        Assert.Equal(Now.AddMinutes(-2), agents.Sessions.Single().Since);
        Assert.Equal(AgentHero.Failed, agents.Hero);
    }

    [Fact]
    public void Claude_code_sessions_are_left_out_when_the_hook_token_was_revoked()
    {
        var agents = Ok(Inputs([Claude("a", AgentState.Working, 1)], copilot: SourceResult.Ok(new CopilotSnapshot([], []), Now), connected: false));

        Assert.Empty(agents.Sessions);
        Assert.Equal(0, agents.Total);
        Assert.Equal(AgentHero.Sessions, agents.Hero);
    }

    [Fact]
    public void Projected_state_carries_the_agents_section_and_round_trips()
    {
        var inputs = Fixtures.Inputs() with { Agents = Inputs([Claude("a", AgentState.NeedsApproval, 2, "Bash")], SourceResult.Ok(new CopilotSnapshot([Pr(41, review: true)], []), Now)) };

        var state = CubeProjection.Project(inputs);
        var again = CubeStateJson.Deserialize(CubeStateJson.Serialize(state));

        var agents = Assert.IsType<Section<Agents>.Available>(again.Agents).Value;
        Assert.Equal(2, agents.Waiting);
        Assert.Equal(AgentSource.ClaudeCode, agents.Sessions[0].Source);
        Assert.Contains("\"agents\":{\"state\":\"ok\",\"hero\":\"need_you\"", CubeStateJson.Serialize(state), StringComparison.Ordinal);
    }
}
