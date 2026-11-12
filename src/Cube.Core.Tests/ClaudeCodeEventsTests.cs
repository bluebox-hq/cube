using Cube.Core.Projection;
using Cube.Core.Sources;
using Cube.Core.State;
using Xunit;
using static Cube.Core.Projection.ClaudeCodeEvents;

namespace Cube.Core.Tests;

public sealed class ClaudeCodeEventsTests
{
    private static readonly DateTimeOffset Now = Fixtures.Now;

    private static ClaudeCodeSession Session(AgentState state, string? detail = null, int sinceMinutes = 10) =>
        new("s1", "cube", state, Now.AddMinutes(-sinceMinutes), Now.AddMinutes(-1), detail);

    private static ClaudeCodeSession? After(ClaudeCodeSession? current, ClaudeCodeEvent e) => Apply(current, "s1", "cube", e, Now).Session;

    [Theory]
    [InlineData("UserPromptSubmit", null, null, AgentState.Working, null)]
    [InlineData("PreToolUse", "Bash", null, AgentState.Working, "Bash")]
    [InlineData("PreToolUse", "AskUserQuestion", null, AgentState.NeedsAnswer, null)]
    [InlineData("PermissionRequest", "Bash", null, AgentState.NeedsApproval, "Bash")]
    [InlineData("PostToolUse", "Edit", null, AgentState.Working, "Edit")]
    [InlineData("PostToolUseFailure", "Bash", null, AgentState.Working, "Bash")]
    [InlineData("PermissionDenied", "Bash", null, AgentState.Working, "Bash")]
    [InlineData("Notification", null, "elicitation_dialog", AgentState.NeedsAnswer, null)]
    [InlineData("Notification", null, "agent_needs_input", AgentState.NeedsAnswer, null)]
    [InlineData("Notification", null, "elicitation_complete", AgentState.Working, null)]
    [InlineData("Elicitation", null, null, AgentState.NeedsAnswer, null)]
    [InlineData("Stop", null, null, AgentState.Done, null)]
    [InlineData("SessionStart", null, null, AgentState.Idle, null)]
    public void Event_sets_state_and_detail(string name, string? tool, string? notification, AgentState state, string? detail)
    {
        var session = After(Session(AgentState.Working, "Read"), new ClaudeCodeEvent(name, tool, notification));

        Assert.NotNull(session);
        Assert.Equal(state, session!.State);
        Assert.Equal(detail, session.Detail);
        Assert.Equal(Now, session.UpdatedAt);
    }

    [Fact]
    public void Permission_prompt_notification_keeps_the_tool_of_the_pending_call()
    {
        var session = After(Session(AgentState.Working, "Bash"), new ClaudeCodeEvent("Notification", Notification: "permission_prompt"));

        Assert.Equal(AgentState.NeedsApproval, session!.State);
        Assert.Equal("Bash", session.Detail);
        Assert.Equal(Now, session.Since);
    }

    [Fact]
    public void Idle_prompt_does_not_turn_a_finished_session_into_a_question()
    {
        var done = Session(AgentState.Done);

        var (outcome, session) = Apply(done, "s1", "cube", new ClaudeCodeEvent("Notification", Notification: "idle_prompt"), Now);

        Assert.Equal(Outcome.Ignore, outcome);
        Assert.Equal(done, session);
    }

    [Fact]
    public void Staying_in_a_state_keeps_since_and_a_new_state_resets_it()
    {
        var working = Session(AgentState.Working, "Read", sinceMinutes: 12);

        var still = After(working, new ClaudeCodeEvent("PreToolUse", "Edit"))!;
        var asking = After(working, new ClaudeCodeEvent("PermissionRequest", "Bash"))!;

        Assert.Equal(Now.AddMinutes(-12), still.Since);
        Assert.Equal("Edit", still.Detail);
        Assert.Equal(Now, asking.Since);
    }

    [Fact]
    public void Stop_failure_is_failed_with_the_error_kind()
    {
        var session = After(Session(AgentState.Working), new ClaudeCodeEvent("StopFailure", Kind: "rate_limit"))!;

        Assert.Equal(AgentState.Failed, session.State);
        Assert.Equal("rate_limit", session.Detail);
        Assert.Equal("error", After(null, new ClaudeCodeEvent("StopFailure"))!.Detail);
    }

    [Fact]
    public void Compaction_does_not_reset_a_working_session()
    {
        var working = Session(AgentState.Working, "Bash");

        var session = After(working, new ClaudeCodeEvent("SessionStart", Kind: "compact"))!;

        Assert.Equal(AgentState.Working, session.State);
        Assert.Equal("Bash", session.Detail);
    }

    [Fact]
    public void Session_end_removes_the_session()
    {
        Assert.Equal(Outcome.Remove, Apply(Session(AgentState.Done), "s1", "cube", new ClaudeCodeEvent("SessionEnd", Kind: "prompt_input_exit"), Now).Outcome);
        Assert.Equal(Outcome.Ignore, Apply(null, "s1", "cube", new ClaudeCodeEvent("SessionEnd"), Now).Outcome);
    }

    [Fact]
    public void Subagent_stop_only_refreshes_a_working_session()
    {
        Assert.Equal(Now, After(Session(AgentState.Working), new ClaudeCodeEvent("SubagentStop"))!.UpdatedAt);
        Assert.Equal(Outcome.Ignore, Apply(Session(AgentState.NeedsApproval), "s1", "cube", new ClaudeCodeEvent("SubagentStop"), Now).Outcome);
    }

    [Fact]
    public void Unknown_events_change_nothing()
    {
        Assert.Equal(Outcome.Ignore, Apply(Session(AgentState.Working), "s1", "cube", new ClaudeCodeEvent("FileChanged"), Now).Outcome);
        Assert.DoesNotContain("FileChanged", Known);
    }

    [Theory]
    [InlineData("Bash", "Bash")]
    [InlineData("  mcp__memory__read  ", "mcp__memory__read")]
    [InlineData("/home/someone/projects/secret", "homesomeoneprojectssecret")]
    [InlineData("a\nb\u0007c", "abc")]
    [InlineData("   ", null)]
    [InlineData(null, null)]
    public void Clean_keeps_printable_text_without_paths(string? input, string? expected)
    {
        Assert.Equal(expected, Clean(input));
    }

    [Fact]
    public void Clean_caps_text_at_forty_characters()
    {
        Assert.Equal(MaxText, Clean(new string('x', 100))!.Length);
    }

    // ---- ADR 0023: title, prompt and answer ----------------------------------------------------

    [Fact]
    public void A_title_sticks_until_a_newer_one_arrives()
    {
        var named = After(Session(AgentState.Working) with { Title = "Repo familiarization" }, new ClaudeCodeEvent("PreToolUse", "Bash"))!;
        var renamed = After(named, new ClaudeCodeEvent("UserPromptSubmit", Title: "Public repo prep"))!;

        Assert.Equal("Repo familiarization", named.Title);
        Assert.Equal("Public repo prep", renamed.Title);
    }

    [Fact]
    public void A_title_is_cut_to_the_cubes_limit()
    {
        var session = After(null, new ClaudeCodeEvent("SessionStart", Title: new string('a', 200)))!;

        Assert.Equal(MaxTitle, session.Title!.Length);
    }

    [Fact]
    public void Without_a_title_the_first_prompt_stands_in_and_a_real_title_replaces_it()
    {
        var first = After(null, new ClaudeCodeEvent("UserPromptSubmit", Prompt: "Prepare the repository for going public\nand check the docs"))!;
        var second = After(first, new ClaudeCodeEvent("UserPromptSubmit", Prompt: "Now the license"))!;
        var named = After(second, new ClaudeCodeEvent("UserPromptSubmit", Title: "Public repo prep", Prompt: "More"))!;

        Assert.Equal("Prepare the repository for going public", first.Title);
        Assert.Equal("Prepare the repository for going public", second.Title);
        Assert.Equal("Public repo prep", named.Title);
    }

    [Fact]
    public void The_prompt_is_kept_until_the_next_one_and_the_answer_belongs_to_the_exchange_it_ends()
    {
        var asked = After(Session(AgentState.Idle) with { Answer = "Old answer." }, new ClaudeCodeEvent("UserPromptSubmit", Prompt: "Fix the build"))!;
        var working = After(asked, new ClaudeCodeEvent("PreToolUse", "Bash"))!;
        var done = After(working, new ClaudeCodeEvent("Stop", Answer: "The build is fixed."))!;
        var noAnswer = After(done, new ClaudeCodeEvent("Notification", Notification: "permission_prompt"))!;

        Assert.Equal("Fix the build", asked.Prompt);
        Assert.Null(asked.Answer);
        Assert.Equal("Fix the build", working.Prompt);
        Assert.Equal("The build is fixed.", done.Answer);
        Assert.Equal("The build is fixed.", noAnswer.Answer);
    }

    [Fact]
    public void A_title_fits_the_cubes_byte_buffer_and_is_never_cut_inside_a_character()
    {
        var polish = new string('ł', 60) + "ą";

        var session = After(null, new ClaudeCodeEvent("SessionStart", Title: polish))!;

        Assert.True(System.Text.Encoding.UTF8.GetByteCount(session.Title!) <= MaxTitleBytes);
        Assert.Equal(47, session.Title!.Length);
        Assert.All(session.Title, c => Assert.Equal('ł', c));
    }
}
