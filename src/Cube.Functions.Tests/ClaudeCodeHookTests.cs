using System.Diagnostics;
using System.Text.Json;
using Cube.Core.Projection;
using Cube.Core.Sources;
using Cube.Core.State;
using Cube.Functions.Functions;
using Cube.Functions.Infrastructure;
using Cube.Functions.Pairing;
using Xunit;

namespace Cube.Functions.Tests;

public sealed class ClaudeCodeHookTests
{
    [Fact]
    public void Parse_accepts_the_fields_the_hook_script_sends()
    {
        var (request, error) = ClaudeCodeHook.Parse("""{"event":"PermissionRequest","session":"s-1","project":"cube","tool":"Bash","notification":"permission_prompt","kind":"startup"}""");

        Assert.Null(error);
        Assert.Equal("s-1", request!.Session);
        Assert.Equal("cube", request.Project);
        Assert.Equal(new ClaudeCodeEvent("PermissionRequest", "Bash", "permission_prompt", "startup"), request.Event);
    }

    [Fact]
    public void Parse_refuses_claude_codes_raw_payload_so_prompts_and_commands_are_never_stored()
    {
        const string raw = """{"session_id":"s-1","hook_event_name":"PreToolUse","tool_name":"Bash","tool_input":{"command":"echo synthetic"},"prompt":"synthetic"}""";
        const string mixed = """{"event":"PreToolUse","session":"s-1","tool_input":{"command":"echo synthetic"}}""";

        Assert.Null(ClaudeCodeHook.Parse(raw).Request);
        Assert.Null(ClaudeCodeHook.Parse(mixed).Request);
        Assert.Contains("tool_input", ClaudeCodeHook.Parse(mixed).Error, StringComparison.Ordinal);
    }

    [Fact]
    public void Parse_accepts_the_title_prompt_and_answer_and_shortens_and_redacts_them()
    {
        var token = "ghp_" + new string('a', 30);
        var body = JsonSerializer.Serialize(new Dictionary<string, string>
        {
            ["event"] = "UserPromptSubmit",
            ["session"] = "s-1",
            ["title"] = new string('t', 100),
            ["prompt"] = $"Use {token} and see https://example.com/x?token=abc please " + new string('x', 900),
            ["answer"] = "Done.",
        });

        var (request, error) = ClaudeCodeHook.Parse(body);

        Assert.Null(error);
        Assert.Equal(ClaudeCodeEvents.MaxTitle, request!.Event.Title!.Length);
        Assert.Contains("(redacted)", request.Event.Prompt, StringComparison.Ordinal);
        Assert.Contains("(link)", request.Event.Prompt, StringComparison.Ordinal);
        Assert.DoesNotContain(token, request.Event.Prompt, StringComparison.Ordinal);
        Assert.True(request.Event.Prompt!.Length <= ClaudeCodeEvents.MaxPrompt);
        Assert.Equal("Done.", request.Event.Answer);
    }

    [Fact]
    public void Parse_redacts_a_credential_in_the_title_because_the_title_reaches_the_cube()
    {
        var body = JsonSerializer.Serialize(new Dictionary<string, string> { ["event"] = "SessionStart", ["session"] = "s", ["title"] = "Deploy ghp_" + new string('c', 30) });

        var title = ClaudeCodeHook.Parse(body).Request!.Event.Title;

        Assert.DoesNotContain("ghp_", title, StringComparison.Ordinal);
        Assert.Contains("(redacted)", title, StringComparison.Ordinal);
    }

    [Fact]
    public void Parse_still_refuses_tool_input_and_output_fields()
    {
        Assert.Null(ClaudeCodeHook.Parse("""{"event":"PostToolUse","session":"s","tool_response":"synthetic"}""").Request);
        Assert.Null(ClaudeCodeHook.Parse("""{"event":"PostToolUse","session":"s","title":{"a":1}}""").Request);
    }

    [Theory]
    [InlineData("""{"event":"FileChanged","session":"s"}""")]
    [InlineData("""{"event":"Stop"}""")]
    [InlineData("""{"event":"Stop","session":""}""")]
    [InlineData("""{"event":"Stop","session":"s","tool":{"name":"Bash"}}""")]
    [InlineData("""["Stop"]""")]
    [InlineData("not json")]
    public void Parse_rejects_anything_else(string body)
    {
        var (request, error) = ClaudeCodeHook.Parse(body);

        Assert.Null(request);
        Assert.NotNull(error);
    }

    [Fact]
    public void Parse_reads_the_hook_time_for_ordering()
    {
        Assert.Equal(1762700000123, ClaudeCodeHook.Parse("""{"event":"Stop","session":"s","at":"1762700000123"}""").Request!.EventAt);
        Assert.Equal(0, ClaudeCodeHook.Parse("""{"event":"Stop","session":"s"}""").Request!.EventAt);
        Assert.Null(ClaudeCodeHook.Parse("""{"event":"Stop","session":"s","at":"-5"}""").Request);
        Assert.Null(ClaudeCodeHook.Parse("""{"event":"Stop","session":"s","at":"soon"}""").Request);
    }

    [Fact]
    public void The_twin_patch_carries_the_state_itself()
    {
        var state = CubeProjection.Project(new Cube.Core.Projection.Inputs(
            DateTimeOffset.UnixEpoch, DateTimeOffset.UnixEpoch, null,
            SourceResult.Failed<BlueboxSnapshot>(), null, SourceResult.Failed<GitHubSnapshot>(), new DeviceReported(), null));

        var desired = TwinWriter.DesiredPatch(TwinWriter.PatchJson(state)).ToJson();

        var cube = System.Text.Json.Nodes.JsonNode.Parse(desired)!["cube"]!;
        Assert.Equal(1, cube["v"]!.GetValue<int>());
        Assert.NotNull(cube["sources"]);
    }

    [Fact]
    public void The_patch_repairs_a_legacy_twin_once_merged()
    {
        var state = CubeProjection.Project(new Cube.Core.Projection.Inputs(
            DateTimeOffset.UnixEpoch, DateTimeOffset.UnixEpoch, null,
            SourceResult.Failed<BlueboxSnapshot>(), null, SourceResult.Failed<GitHubSnapshot>(), new DeviceReported(), null));
        var legacy = System.Text.Json.Nodes.JsonNode.Parse("""{"cube":{"ValueKind":1}}""")!.AsObject();
        var patch = System.Text.Json.Nodes.JsonNode.Parse(TwinWriter.DesiredPatch(TwinWriter.PatchJson(state)).ToJson())!.AsObject();

        var merged = MergePatch(legacy, patch);

        var cube = merged["cube"]!.AsObject();
        Assert.False(cube.ContainsKey("ValueKind"));
        Assert.False(cube.ContainsKey("agents"));
        Assert.Equal(1, cube["v"]!.GetValue<int>());

        // IoT Hub merges twin patches recursively and removes keys patched with null.
        static System.Text.Json.Nodes.JsonObject MergePatch(System.Text.Json.Nodes.JsonObject target, System.Text.Json.Nodes.JsonObject patch)
        {
            foreach (var (key, value) in patch.ToList())
            {
                if (value is null)
                {
                    target.Remove(key);
                }
                else if (value is System.Text.Json.Nodes.JsonObject child && target[key] is System.Text.Json.Nodes.JsonObject existing)
                {
                    MergePatch(existing, child);
                }
                else
                {
                    target[key] = value.DeepClone();
                }
            }

            return target;
        }
    }

    [Fact]
    public void A_vanished_agents_section_is_removed_from_the_twin()
    {
        var state = CubeProjection.Project(Inputs(null));
        var connected = CubeProjection.Project(Inputs(new AgentInputs(true, null, [], null)));

        var removed = System.Text.Json.Nodes.JsonNode.Parse(TwinWriter.PatchJson(state))!.AsObject();
        Assert.True(removed.ContainsKey("agents"));
        Assert.Null(removed["agents"]);
        Assert.DoesNotContain("\"agents\"", Cube.Core.State.CubeStateJson.Serialize(state), StringComparison.Ordinal);
        Assert.Equal("ok", System.Text.Json.Nodes.JsonNode.Parse(TwinWriter.PatchJson(connected))!["agents"]!["state"]!.GetValue<string>());

        static Cube.Core.Projection.Inputs Inputs(AgentInputs? agents) => new(
            DateTimeOffset.UnixEpoch, DateTimeOffset.UnixEpoch, null,
            SourceResult.Failed<BlueboxSnapshot>(), null, SourceResult.Failed<GitHubSnapshot>(), new DeviceReported(), agents);
    }

    [Fact]
    public void Parse_cleans_the_project_name_and_defaults_it()
    {
        Assert.Equal("homeusecret", ClaudeCodeHook.Parse("""{"event":"Stop","session":"s","project":"/home/u/secret"}""").Request!.Project);
        Assert.Equal("claude", ClaudeCodeHook.Parse("""{"event":"Stop","session":"s"}""").Request!.Project);
    }

    [Fact]
    public void Only_changes_in_waiting_or_failed_write_the_twin_at_once()
    {
        Assert.Equal(ClaudeCodeHook.Urgent(AgentState.Working), ClaudeCodeHook.Urgent(AgentState.Done));
        Assert.Equal(ClaudeCodeHook.Urgent(null), ClaudeCodeHook.Urgent(AgentState.Working));
        Assert.NotEqual(ClaudeCodeHook.Urgent(AgentState.Working), ClaudeCodeHook.Urgent(AgentState.NeedsApproval));
        Assert.Equal(ClaudeCodeHook.Urgent(AgentState.NeedsApproval), ClaudeCodeHook.Urgent(AgentState.NeedsReview));
        Assert.NotEqual(ClaudeCodeHook.Urgent(AgentState.Working), ClaudeCodeHook.Urgent(AgentState.Failed));
    }

    [Fact]
    public void Hook_tokens_are_random_prefixed_and_stored_as_a_hash()
    {
        var a = AgentStore.NewToken();
        var b = AgentStore.NewToken();

        Assert.NotEqual(a, b);
        Assert.True(AgentStore.LooksLikeToken(a));
        Assert.False(AgentStore.LooksLikeToken("cubecc_short"));
        Assert.False(AgentStore.LooksLikeToken(a.Replace("cubecc_", "other__", StringComparison.Ordinal)));
        Assert.Matches("^[0-9A-F]{64}$", AgentStore.Hash(a));
        Assert.DoesNotContain(a, AgentStore.Hash(a), StringComparison.Ordinal);
    }

    [Fact]
    public void Session_ids_are_hashed_per_owner()
    {
        var id = AgentStore.SessionId("owner-1", "session-1");

        Assert.Matches("^[0-9a-f]{16}$", id);
        Assert.Equal(id, AgentStore.SessionId("owner-1", "session-1"));
        Assert.NotEqual(id, AgentStore.SessionId("owner-2", "session-1"));
    }

    [Fact]
    public void Pairing_page_offers_connect_claude_code_with_the_csrf_header()
    {
        var page = PairingPage.Render(null);

        Assert.Contains("Connect Claude Code", page, StringComparison.Ordinal);
        Assert.Contains($"'{ClaudeCodeConnect.RequestHeader}':'1'", page, StringComparison.Ordinal);
    }

    [Fact]
    public void Example_settings_subscribe_only_to_events_the_cloud_knows()
    {
        foreach (var name in new[] { "settings.example.json", "settings.windows.example.json" })
        {
            using var doc = JsonDocument.Parse(File.ReadAllText(Path.Combine(RepoRoot(), "docs", "hooks", name)));
            foreach (var hookEvent in doc.RootElement.GetProperty("hooks").EnumerateObject())
            {
                Assert.Contains(hookEvent.Name, ClaudeCodeEvents.Known);
                foreach (var group in hookEvent.Value.EnumerateArray())
                {
                    foreach (var hook in group.GetProperty("hooks").EnumerateArray())
                    {
                        Assert.Contains("cube-hook", hook.GetProperty("command").GetString(), StringComparison.Ordinal);
                    }
                }
            }
        }
    }

    // The privacy promise of ADR 0007, end to end on the real script: a payload with a prompt and a command goes
    // in, only allowed fields come out, and neither the token nor the body is on curl's command line.
    [Fact]
    public async Task Hook_script_sends_only_allowed_fields_and_exits_zero()
    {
        Assert.SkipUnless(OperatingSystem.IsLinux() || OperatingSystem.IsMacOS(), "POSIX shell only");
        var ct = TestContext.Current.CancellationToken;
        var dir = Directory.CreateTempSubdirectory("cube-hook-");
        try
        {
            var bin = Directory.CreateDirectory(Path.Combine(dir.FullName, "bin"));
            var log = Path.Combine(dir.FullName, "curl.log");
            var fakeCurl = Path.Combine(bin.FullName, "curl");
            // Written aside and renamed: the hook runs curl in the background, so the test must never see a half-written log.
            await File.WriteAllTextAsync(fakeCurl, "#!/bin/sh\n{ printf 'ARGS:'; printf ' %s' \"$@\"; printf '\\nCONF:'; cat; } > \"$CURL_LOG.tmp\" && mv \"$CURL_LOG.tmp\" \"$CURL_LOG\"\n", ct);
            if (!OperatingSystem.IsWindows())
            {
                File.SetUnixFileMode(fakeCurl, UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute);
            }

            var start = new ProcessStartInfo("/bin/sh", [Path.Combine(RepoRoot(), "docs", "hooks", "cube-hook.sh")])
            {
                RedirectStandardInput = true,
                RedirectStandardOutput = true,
                RedirectStandardError = true,
            };
            start.Environment["PATH"] = bin.FullName + ":" + System.Environment.GetEnvironmentVariable("PATH");
            start.Environment["CURL_LOG"] = log;
            start.Environment["HOME"] = dir.FullName;
            start.Environment["CUBE_HOOK_URL"] = "https://example.invalid/api/agents/claude-code/events";
            start.Environment["CUBE_HOOK_TOKEN"] = "synthetic-test-token";
            start.Environment["CLAUDE_PROJECT_DIR"] = "/home/someone/work/demo-project";

            using var process = Process.Start(start)!;
            await process.StandardInput.WriteAsync("""{"session_id":"s-1","transcript_path":"/home/someone/.claude/t.jsonl","cwd":"/home/someone/work/demo-project/src","hook_event_name":"PreToolUse","tool_name":"Bash","tool_input":{"command":"echo PRIVATE-COMMAND"},"prompt":"PRIVATE-PROMPT"}""");
            process.StandardInput.Close();
            await process.WaitForExitAsync(ct);
            Assert.Equal(0, process.ExitCode);

            for (var i = 0; i < 50 && !File.Exists(log); i++)
            {
                await Task.Delay(100, ct);
            }

            Assert.SkipUnless(File.Exists(log), "neither jq nor python3 on this machine; the script sends nothing then");
            var sent = await File.ReadAllTextAsync(log, ct);
            Assert.DoesNotContain("PRIVATE", sent, StringComparison.Ordinal);
            Assert.DoesNotContain("transcript", sent, StringComparison.Ordinal);
            Assert.DoesNotContain("/home/someone", sent, StringComparison.Ordinal);
            // Neither the token nor the body (it can hold a prompt) is on curl's command line: both come on stdin.
            var parts = sent.Split("\nCONF:");
            var args = parts[0];
            var conf = parts[1];
            Assert.DoesNotContain("synthetic-test-token", args, StringComparison.Ordinal);
            Assert.DoesNotContain("demo-project", args, StringComparison.Ordinal);
            Assert.Contains("synthetic-test-token", conf, StringComparison.Ordinal);

            const string dataLine = "data-binary = \"";
            var data = conf.Split('\n').First(l => l.StartsWith(dataLine, StringComparison.Ordinal));
            var json = System.Text.RegularExpressions.Regex.Unescape(data[dataLine.Length..^1]);
            var (request, error) = ClaudeCodeHook.Parse(json);
            Assert.Null(error);
            Assert.Equal(new ClaudeCodeEvent("PreToolUse", "Bash"), request!.Event);
            Assert.Equal("demo-project", request.Project);
        }
        finally
        {
            dir.Delete(recursive: true);
        }
    }

    private static string RepoRoot()
    {
        var dir = new DirectoryInfo(AppContext.BaseDirectory);
        while (dir is not null && !File.Exists(Path.Combine(dir.FullName, "BlueboxCube.sln")))
        {
            dir = dir.Parent;
        }

        return dir?.FullName ?? throw new InvalidOperationException("repository root not found");
    }
}
