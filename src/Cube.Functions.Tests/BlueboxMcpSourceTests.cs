using System.Net;
using System.Text;
using System.Text.Json.Nodes;
using Cube.Core.Sources;
using Cube.Functions.Sources;
using Xunit;

namespace Cube.Functions.Tests;

public sealed class BlueboxMcpSourceTests
{
    private static JsonNode Payload(string name) => JsonNode.Parse(File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "payloads", name)))!;

    [Fact]
    public void Investigations_parse_tolerantly()
    {
        var list = BlueboxMcpSource.ParseInvestigations(Payload("list_investigations.json"));

        Assert.Equal(3, list.Count);
        Assert.Equal(BlueboxInvestigationStatus.Investigating, list[0].Status);
        Assert.Equal(BlueboxSeverity.High, list[1].Severity);
        Assert.Equal(BlueboxInvestigationStatus.Open, list[2].Status);
        Assert.Null(list[2].Severity);
        Assert.Equal(list[2].CreatedAt, list[2].UpdatedAt);
    }

    [Fact]
    public void Report_sections_are_keyed_and_truncation_is_detected()
    {
        var report = BlueboxMcpSource.ParseReport(Payload("get_investigation.json"))!;

        Assert.Equal("inv-0001", report.Header.Id);
        Assert.Contains("applyDiscount", report.RootCause, StringComparison.Ordinal);
        Assert.Contains("issues/3", report.TrackingIssue, StringComparison.Ordinal);
        Assert.True(report.Truncated);
        Assert.Null(report.Impact);
    }

    [Fact]
    public void Services_with_unknown_health_are_unknown_not_dropped()
    {
        var services = BlueboxMcpSource.ParseServices(Payload("list_services.json"));

        Assert.Equal(3, services.Count);
        Assert.Equal(BlueboxHealth.Degraded, services[0].Health);
        Assert.Equal(BlueboxHealth.Unknown, services[2].Health);
        Assert.Equal("mystery", services[2].Name);
    }

    [Fact]
    public async Task The_first_page_has_no_cursor_key_and_the_next_pages_follow_next_cursor()
    {
        var server = new StrictServer((_, args) => args["cursor"]?.GetValue<string>() switch
        {
            null => """{"investigations":[{"investigation_id":"a","investigation_status":"open"}],"next_cursor":"c2"}""",
            "c2" => """{"investigations":[{"investigation_id":"b","investigation_status":"investigating"}]}""",
            _ => throw new InvalidOperationException("unexpected cursor"),
        });

        var list = await Source(server).ListInvestigationsAsync(TimeSpan.FromDays(30), TestContext.Current.CancellationToken);

        Assert.Equal(["a", "b"], list.Select(i => i.Id));
        Assert.Equal(2, server.Calls.Count);
        Assert.False(server.Calls[0].Arguments.ContainsKey("cursor"));
        Assert.Equal("30d", server.Calls[0].Arguments["since"]!.GetValue<string>());
        Assert.Equal("c2", server.Calls[1].Arguments["cursor"]!.GetValue<string>());
    }

    [Fact]
    public async Task List_services_sends_has_problems_only_when_filtering()
    {
        var server = new StrictServer((_, _) => """{"services":[]}""");
        var source = Source(server);

        await source.ListServicesAsync(withProblemsOnly: false, TestContext.Current.CancellationToken);
        await source.ListServicesAsync(withProblemsOnly: true, TestContext.Current.CancellationToken);

        Assert.False(server.Calls[0].Arguments.ContainsKey("has_problems"));
        Assert.True(server.Calls[1].Arguments["has_problems"]!.GetValue<bool>());
    }

    [Fact]
    public async Task Paging_stops_after_the_last_allowed_page()
    {
        var server = new StrictServer((_, args) => $$"""{"investigations":[{"investigation_id":"{{args["cursor"]?.GetValue<string>() ?? "p0"}}"}],"next_cursor":"more"}""");

        var list = await Source(server).ListInvestigationsAsync(TimeSpan.FromDays(30), TestContext.Current.CancellationToken);

        Assert.Equal(BlueboxMcpSource.MaxPages, server.Calls.Count);
        Assert.Equal(BlueboxMcpSource.MaxPages, list.Count);
    }

    [Fact]
    public void The_agent_run_status_is_not_taken_for_the_investigation_status()
    {
        var list = BlueboxMcpSource.ParseInvestigations(JsonNode.Parse("""{"investigations":[{"investigation_id":"x","status":"completed"}]}""")!);

        Assert.Equal(BlueboxInvestigationStatus.Open, list[0].Status);
    }

    private static BlueboxMcpSource Source(StrictServer server) =>
        new(new McpHttpClient(new HttpClient(server) { BaseAddress = new Uri("https://mcp.invalid/v1/mcp") }));

    /// <summary>
    /// Answers tools/call like the Bluebox server: an argument that is null fails schema validation and the call
    /// comes back with isError (the cause of the empty cube). Records every call's arguments.
    /// </summary>
    private sealed class StrictServer(Func<string, JsonObject, string> result) : HttpMessageHandler
    {
        public List<(string Tool, JsonObject Arguments)> Calls { get; } = [];

        protected override async Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
        {
            var sent = JsonNode.Parse(await request.Content!.ReadAsStringAsync(cancellationToken))!;
            if (sent["id"] is null)
            {
                return new HttpResponseMessage(HttpStatusCode.Accepted);
            }

            var answer = "{}";
            if (sent["method"]!.GetValue<string>() == "tools/call")
            {
                var tool = sent["params"]!["name"]!.GetValue<string>();
                var arguments = sent["params"]!["arguments"]!.DeepClone().AsObject();
                Calls.Add((tool, arguments));
                var nulls = arguments.Where(a => a.Value is null).Select(a => a.Key).ToList();
                answer = nulls.Count > 0
                    ? $$"""{"isError":true,"content":[{"type":"text","text":"validating /properties/{{nulls[0]}}: has type \"null\""}]}"""
                    : $$"""{"structuredContent":{{result(tool, arguments)}}}""";
            }

            var body = $$"""{"jsonrpc":"2.0","id":{{sent["id"]!.GetValue<int>()}},"result":{{answer}}}""";
            var response = new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent(body, Encoding.UTF8, "application/json") };
            response.Headers.Add("Mcp-Session-Id", "session-1");
            return response;
        }
    }

    [Theory]
    [InlineData("escalated", BlueboxInvestigationStatus.Escalated)]
    [InlineData("CANCELED", BlueboxInvestigationStatus.Cancelled)]
    [InlineData("done", BlueboxInvestigationStatus.Completed)]
    [InlineData(null, BlueboxInvestigationStatus.Open)]
    public void Status_mapping_is_case_insensitive_and_defaults_to_open(string? raw, BlueboxInvestigationStatus expected) =>
        Assert.Equal(expected, BlueboxMcpSource.ParseStatus(raw));
}
