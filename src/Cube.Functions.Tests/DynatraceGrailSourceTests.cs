using System.Net;
using System.Text;
using System.Text.Json.Nodes;
using Cube.Core.Sources;
using Cube.Functions.Sources;
using Xunit;

namespace Cube.Functions.Tests;

public sealed class DynatraceGrailSourceTests
{
    private static JsonArray Payload(string name) => JsonNode.Parse(File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "payloads", name)))!.AsArray();

    [Fact]
    public void Problems_parse_tolerantly()
    {
        var problems = DynatraceGrailSource.ParseProblems(Payload("dt_problems.json"));

        Assert.Equal(3, problems.Count);
        Assert.Equal("P-0000001", problems[0].Id);
        Assert.Equal("checkout-service", problems[0].EntityName);
        Assert.Equal(BlueboxSeverity.High, problems[0].Severity);
        Assert.Equal(new DateTimeOffset(2026, 11, 8, 9, 12, 0, TimeSpan.Zero), problems[0].StartedAt);
        Assert.Equal(BlueboxSeverity.Medium, problems[1].Severity); // no severity: the category decides
        Assert.Null(problems[1].EntityName);
        Assert.Equal("3333333333333333333_1700000000000", problems[2].Id); // no display id: the event id
        Assert.Equal(BlueboxSeverity.Critical, problems[2].Severity); // severity sent as a string
        Assert.All(problems, p => Assert.True(p.Open));
    }

    [Fact]
    public void Attention_counts_distinct_affected_services_and_hosts_within_totals()
    {
        var affected = DynatraceGrailSource.AffectedEntities(Payload("dt_problems.json"));
        var attention = DynatraceGrailSource.Attention(affected, services: 10, hosts: 4, kubernetes: 1);

        Assert.Equal(3, affected.Count); // A1 twice counts once; the malformed list is skipped
        Assert.Equal(2, attention.ServicesNeedingAttention);
        Assert.Equal(10, attention.ServicesTotal);
        Assert.Equal(3, attention.EntitiesNeedingAttention);
        Assert.Equal(14, attention.EntitiesTotal);
        Assert.Equal(1, attention.KubernetesEntities);
    }

    [Fact]
    public void Attention_never_exceeds_the_totals()
    {
        var attention = DynatraceGrailSource.Attention(["SERVICE-1", "SERVICE-2"], services: 1, hosts: 0, kubernetes: 0);
        Assert.Equal(1, attention.ServicesNeedingAttention);
        Assert.Equal(1, attention.EntitiesNeedingAttention);
    }

    [Fact]
    public void Traffic_reports_the_last_complete_minute_and_zero_fills_gaps()
    {
        var traffic = DynatraceGrailSource.ParseTraffic(Payload("dt_traffic.json"));

        Assert.Equal(130, traffic.RequestsPerMinute);
        Assert.Equal([120, 118, 0, 130, 12], traffic.Series);
    }

    [Fact]
    public void Telemetry_counts_sources_that_sent_logs_in_the_last_five_minutes()
    {
        var now = new DateTimeOffset(2026, 11, 8, 10, 0, 0, TimeSpan.Zero);
        var telemetry = DynatraceGrailSource.ParseTelemetry(Payload("dt_log_series.json"), Payload("dt_log_sources.json"), now);

        Assert.Equal(41, telemetry.EventsPerMinute);
        Assert.Equal(2, telemetry.SourcesOk);
        Assert.Equal(3, telemetry.SourcesTotal);
        Assert.Equal(new DateTimeOffset(2026, 11, 8, 9, 59, 10, TimeSpan.Zero), telemetry.LastEventAt);
    }

    [Fact]
    public void Empty_results_are_zero_not_errors()
    {
        Assert.Equal(0, DynatraceGrailSource.Count([]));
        Assert.Empty(DynatraceGrailSource.ParseTraffic([]).Series);
        Assert.Empty(DynatraceGrailSource.ParseProblems([]));
    }

    [Theory]
    [InlineData("https://abc12345.live.dynatrace.com", "https://abc12345.apps.dynatrace.com/")]
    [InlineData("https://abc12345.apps.dynatrace.com/ui/apps", "https://abc12345.apps.dynatrace.com/")]
    [InlineData("https://dt.example.com/e/env-id", "https://dt.example.com/")]
    public void Classic_environment_urls_map_to_the_platform_host(string input, string expected) =>
        Assert.Equal(expected, GrailQueryClient.PlatformUri(new Uri(input)).ToString());

    [Fact]
    public async Task Query_polls_until_succeeded_and_sends_the_platform_token()
    {
        var handler = new ScriptedHandler(
            (HttpStatusCode.Accepted, """{"state":"RUNNING","requestToken":"tok/1+2"}"""),
            (HttpStatusCode.OK, """{"state":"RUNNING"}"""),
            (HttpStatusCode.OK, """{"state":"SUCCEEDED","result":{"records":[{"n":7}],"types":[]}}"""));
        var client = new GrailQueryClient(new HttpClient(handler), new Uri("https://abc12345.live.dynatrace.com"), "dt0s16.SYNTHETIC");

        var records = await client.QueryAsync("fetch dt.entity.service | summarize n = count()", CancellationToken.None);

        Assert.Equal(7, DynatraceGrailSource.Count(records));
        Assert.Equal("https://abc12345.apps.dynatrace.com/platform/storage/query/v1/query:execute", handler.Requests[0].Uri);
        Assert.StartsWith("https://abc12345.apps.dynatrace.com/platform/storage/query/v1/query:poll?request-token=tok%2F1%2B2", handler.Requests[1].Uri, StringComparison.Ordinal);
        Assert.All(handler.Requests, r => Assert.Equal("Bearer dt0s16.SYNTHETIC", r.Authorization));
        Assert.Contains("\"query\":\"fetch dt.entity.service", handler.Requests[0].Body, StringComparison.Ordinal);
    }

    [Theory]
    [InlineData(HttpStatusCode.Forbidden, "{}")]
    [InlineData(HttpStatusCode.OK, """{"state":"FAILED"}""")]
    public async Task Query_failures_throw(HttpStatusCode status, string body)
    {
        var client = new GrailQueryClient(new HttpClient(new ScriptedHandler((status, body))), new Uri("https://abc.apps.dynatrace.com"), "t");
        await Assert.ThrowsAsync<GrailQueryException>(() => client.QueryAsync("fetch x", CancellationToken.None));
    }

    private sealed class ScriptedHandler(params (HttpStatusCode Status, string Body)[] responses) : HttpMessageHandler
    {
        private int next;

        public List<(string Uri, string? Authorization, string? Body)> Requests { get; } = [];

        protected override async Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
        {
            var body = request.Content is null ? null : await request.Content.ReadAsStringAsync(cancellationToken);
            Requests.Add((request.RequestUri!.ToString(), request.Headers.Authorization?.ToString(), body));
            var (status, text) = responses[Math.Min(next++, responses.Length - 1)];
            return new HttpResponseMessage(status) { Content = new StringContent(text, Encoding.UTF8, "application/json") };
        }
    }
}
