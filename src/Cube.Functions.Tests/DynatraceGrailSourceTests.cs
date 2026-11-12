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
    public void Telemetry_counts_hosts_that_sent_logs_in_the_last_five_minutes_and_skips_hostless_logs()
    {
        var now = new DateTimeOffset(2026, 11, 8, 10, 0, 0, TimeSpan.Zero);
        var telemetry = DynatraceGrailSource.ParseTelemetry(Payload("dt_log_series.json"), Payload("dt_log_sources.json"), now);

        Assert.Equal(41, telemetry.EventsPerMinute);
        Assert.Equal(1, telemetry.SourcesOk); // B1 at 09:58:30; B2 is 40 minutes old
        Assert.Equal(2, telemetry.SourcesTotal); // the hostless group is not a source
        Assert.Equal(new DateTimeOffset(2026, 11, 8, 9, 59, 10, TimeSpan.Zero), telemetry.LastEventAt); // but its time still counts
    }

    [Fact]
    public async Task Telemetry_is_read_once_per_interval()
    {
        var key = "test:" + Guid.NewGuid().ToString("N");
        var calls = 0;
        Task<JsonArray> Query(string dql, CancellationToken ct)
        {
            calls++;
            return Task.FromResult(dql.Contains("makeTimeseries", StringComparison.Ordinal) ? Payload("dt_log_series.json") : Payload("dt_log_sources.json"));
        }

        try
        {
            var first = await new DynatraceGrailSource(Query, key).GetTelemetryAsync(TimeSpan.FromHours(1), CancellationToken.None);
            var second = await new DynatraceGrailSource(Query, key).GetTelemetryAsync(TimeSpan.FromHours(1), CancellationToken.None);

            Assert.Equal(2, calls); // the series and the sources query, once
            Assert.Same(first, second);
        }
        finally
        {
            DynatraceGrailSource.ForgetTelemetry(key);
        }
    }

    [Fact]
    public async Task Telemetry_failure_serves_the_last_good_value_and_starts_a_new_interval()
    {
        var key = "test:" + Guid.NewGuid().ToString("N");
        var calls = 0;
        var fail = false;
        Task<JsonArray> Query(string dql, CancellationToken ct)
        {
            calls++;
            return fail
                ? throw new GrailQueryException("synthetic outage")
                : Task.FromResult(dql.Contains("makeTimeseries", StringComparison.Ordinal) ? Payload("dt_log_series.json") : Payload("dt_log_sources.json"));
        }

        try
        {
            var good = await new DynatraceGrailSource(Query, key).GetTelemetryAsync(TimeSpan.FromHours(1), CancellationToken.None);
            DynatraceGrailSource.ExpireTelemetry(key);
            fail = true;

            var stale = await new DynatraceGrailSource(Query, key).GetTelemetryAsync(TimeSpan.FromHours(1), CancellationToken.None);
            Assert.Same(good, stale);
            Assert.Equal(3, calls); // the series query failed; the sources query never ran

            await new DynatraceGrailSource(Query, key).GetTelemetryAsync(TimeSpan.FromHours(1), CancellationToken.None);
            Assert.Equal(3, calls); // the failure started a new interval: no new scan
        }
        finally
        {
            DynatraceGrailSource.ForgetTelemetry(key);
        }
    }

    [Fact]
    public async Task Telemetry_failure_without_an_earlier_value_is_reported_once_per_interval()
    {
        var key = "test:" + Guid.NewGuid().ToString("N");
        var calls = 0;
        Task<JsonArray> Query(string dql, CancellationToken ct)
        {
            calls++;
            throw new GrailQueryException("synthetic outage");
        }

        try
        {
            await Assert.ThrowsAsync<GrailQueryException>(() => new DynatraceGrailSource(Query, key).GetTelemetryAsync(TimeSpan.FromHours(1), CancellationToken.None));
            var again = await Assert.ThrowsAsync<GrailQueryException>(() => new DynatraceGrailSource(Query, key).GetTelemetryAsync(TimeSpan.FromHours(1), CancellationToken.None));

            Assert.Equal(1, calls); // the second refresh did not scan again
            Assert.Contains("next attempt after", again.Message, StringComparison.Ordinal);
        }
        finally
        {
            DynatraceGrailSource.ForgetTelemetry(key);
        }
    }

    [Fact]
    public void Telemetry_cache_key_separates_credentials_and_never_contains_the_token()
    {
        var environment = new Uri("https://abc12345.live.dynatrace.com");
        var a = SourceFactory.TelemetryCacheKey(environment, "dt0s16.SYNTHETIC-A");
        var b = SourceFactory.TelemetryCacheKey(environment, "dt0s16.SYNTHETIC-B");

        Assert.StartsWith("abc12345.apps.dynatrace.com:", a, StringComparison.Ordinal);
        Assert.NotEqual(a, b);
        Assert.DoesNotContain("SYNTHETIC", a, StringComparison.Ordinal);
    }

    [Fact]
    public void Problems_query_keeps_the_most_severe_if_it_is_ever_cut()
    {
        Assert.Contains("sort event.severity asc", DynatraceGrailSource.ProblemsQuery, StringComparison.Ordinal);
        Assert.Contains($"limit {DynatraceGrailSource.MaxProblems}", DynatraceGrailSource.ProblemsQuery, StringComparison.Ordinal);
    }

    [Theory]
    [InlineData("", "11111111-1111-1111-1111-111111111111", false)]
    [InlineData("11111111-1111-1111-1111-111111111111", "11111111-1111-1111-1111-111111111111", true)]
    [InlineData("aaaaaaaa-1111-1111-1111-111111111111", "AAAAAAAA-1111-1111-1111-111111111111", true)]
    [InlineData("11111111-1111-1111-1111-111111111111", "22222222-2222-2222-2222-222222222222", false)]
    [InlineData("11111111-1111-1111-1111-111111111111", null, false)]
    public void Install_defaults_belong_to_the_install_owner_only(string configured, string? signedIn, bool expected) =>
        Assert.Equal(expected, new Cube.Functions.Infrastructure.OwnerOptions { ObjectId = configured }.IsOwner(signedIn));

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

    [Fact]
    public void Service_metrics_parse_per_service_in_milliseconds()
    {
        var records = System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "payloads", "dt_service_metrics.json")))!.AsArray();

        var services = DynatraceGrailSource.ParseServiceMetrics(records, ["SERVICE-0000000000000002"]);

        Assert.Equal(3, services.Count);
        Assert.Equal("checkout-service", services[0].Name);
        Assert.Equal(316, services[0].Failures);
        Assert.Equal(800, services[0].P95Ms);
        Assert.Equal(5, services[0].IntervalMinutes);
        Assert.False(services[0].HasOpenProblem);
        Assert.Equal(1800, services[1].P95Ms);
        Assert.True(services[1].HasOpenProblem);
        Assert.Equal("SERVICE-0000000000000003", services[2].Name);
        Assert.Null(services[2].P95Ms);
    }
}

