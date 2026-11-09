using System.Net;
using System.Text;
using System.Text.Json.Nodes;
using Cube.Functions.Sources;
using Xunit;

namespace Cube.Functions.Tests;

public sealed class McpHttpClientTests
{
    private const string Result = """{"structuredContent":{"count":3}}""";

    [Fact]
    public async Task Reads_a_result_sent_as_an_event_stream()
    {
        var mcp = Client(id => ($"event: message\ndata: {Response(id, Result)}\n\n", "text/event-stream"));

        var result = await mcp.CallToolAsync("list_services", new { }, CancellationToken.None);

        Assert.Equal(3, result["count"]!.GetValue<int>());
    }

    [Fact]
    public async Task Reads_a_result_sent_as_plain_json()
    {
        var mcp = Client(id => (Response(id, Result), "application/json"));

        var result = await mcp.CallToolAsync("list_services", new { }, CancellationToken.None);

        Assert.Equal(3, result["count"]!.GetValue<int>());
    }

    [Fact]
    public async Task Skips_notifications_sent_before_the_response()
    {
        const string Progress = """{"jsonrpc":"2.0","method":"notifications/progress","params":{"progress":1}}""";
        var mcp = Client(id => ($"event: message\ndata: {Progress}\n\nevent: message\ndata: {Response(id, Result)}\n\n", "text/event-stream"));

        var result = await mcp.CallToolAsync("list_services", new { }, CancellationToken.None);

        Assert.Equal(3, result["count"]!.GetValue<int>());
    }

    [Fact]
    public async Task Reads_a_stream_with_crlf_and_no_final_blank_line()
    {
        var mcp = Client(id => ($"event: message\r\ndata:{Response(id, Result)}", "text/event-stream"));

        var result = await mcp.CallToolAsync("list_services", new { }, CancellationToken.None);

        Assert.Equal(3, result["count"]!.GetValue<int>());
    }

    [Fact]
    public async Task Reports_an_error_sent_in_the_stream()
    {
        var mcp = Client(id => id == 1
            ? ($"data: {Response(id, "{}")}\n\n", "text/event-stream")
            : ($$$"""data: {"jsonrpc":"2.0","id":{{{id}}},"error":{"code":-32000,"message":"nope"}}""" + "\n\n", "text/event-stream"));

        var e = await Assert.ThrowsAsync<McpException>(() => mcp.CallToolAsync("list_services", new { }, CancellationToken.None));

        Assert.Contains("nope", e.Message, StringComparison.Ordinal);
    }

    [Fact]
    public async Task A_stream_without_the_response_is_an_error()
    {
        var mcp = Client(_ => ("event: ping\n\n", "text/event-stream"));

        await Assert.ThrowsAsync<McpException>(() => mcp.CallToolAsync("list_services", new { }, CancellationToken.None));
    }

    private static string Response(int id, string result) => $$"""{"jsonrpc":"2.0","id":{{id}},"result":{{result}}}""";

    private static McpHttpClient Client(Func<int, (string Body, string MediaType)> respond) =>
        new(new HttpClient(new FakeServer(respond)) { BaseAddress = new Uri("https://mcp.invalid/v1/mcp") });

    private sealed class FakeServer(Func<int, (string Body, string MediaType)> respond) : HttpMessageHandler
    {
        protected override async Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
        {
            var sent = JsonNode.Parse(await request.Content!.ReadAsStringAsync(cancellationToken))!;
            if (sent["id"] is null)
            {
                return new HttpResponseMessage(HttpStatusCode.Accepted);
            }

            var (body, mediaType) = respond(sent["id"]!.GetValue<int>());
            var response = new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent(body, Encoding.UTF8, mediaType) };
            response.Headers.Add("Mcp-Session-Id", "session-1");
            return response;
        }
    }
}
