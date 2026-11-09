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

    [Fact]
    public async Task Returns_as_soon_as_the_response_arrives_on_a_stream_left_open()
    {
        var mcp = new McpHttpClient(new HttpClient(new OpenStreamServer()) { BaseAddress = new Uri("https://mcp.invalid/v1/mcp") });

        var call = mcp.CallToolAsync("list_services", new { }, CancellationToken.None);
        var finished = await Task.WhenAny(call, Task.Delay(TimeSpan.FromSeconds(10), TestContext.Current.CancellationToken));

        Assert.Same(call, finished);
        Assert.Equal(3, (await call)["count"]!.GetValue<int>());
    }

    [Fact]
    public async Task The_media_type_is_compared_without_case()
    {
        var mcp = Client(id => ($"event: message\ndata: {Response(id, Result)}\n\n", "Text/Event-Stream"));

        var result = await mcp.CallToolAsync("list_services", new { }, CancellationToken.None);

        Assert.Equal(3, result["count"]!.GetValue<int>());
    }

    [Fact]
    public async Task Unicode_line_separators_inside_json_strings_are_kept()
    {
        const string Text = "a\u2028b\u2029c\u0085d";
        // Raw characters, not \u escapes: that is what a server may send inside a JSON string.
        var payload = "{\"structuredContent\":{\"title\":\"" + Text + "\"}}";
        Assert.Contains('\u2028', payload);
        var mcp = Client(id => ($"data: {Response(id, payload)}\n\n", "text/event-stream"));

        var result = await mcp.CallToolAsync("list_services", new { }, CancellationToken.None);

        Assert.Equal(Text, result["title"]!.GetValue<string>());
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

    /// <summary>Sends each response as an event, then keeps the stream open until the client goes away.</summary>
    private sealed class OpenStreamServer : HttpMessageHandler
    {
        protected override async Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
        {
            var sent = JsonNode.Parse(await request.Content!.ReadAsStringAsync(cancellationToken))!;
            if (sent["id"] is null)
            {
                return new HttpResponseMessage(HttpStatusCode.Accepted);
            }

            var first = Encoding.UTF8.GetBytes($"event: message\ndata: {Response(sent["id"]!.GetValue<int>(), Result)}\n\n");
            var response = new HttpResponseMessage(HttpStatusCode.OK) { Content = new StreamContent(new NeverEndingStream(first)) };
            response.Content.Headers.ContentType = new System.Net.Http.Headers.MediaTypeHeaderValue("text/event-stream");
            response.Headers.Add("Mcp-Session-Id", "session-1");
            return response;
        }
    }

    private sealed class NeverEndingStream(byte[] first) : Stream
    {
        private int position;

        public override bool CanRead => true;

        public override bool CanSeek => false;

        public override bool CanWrite => false;

        public override long Length => throw new NotSupportedException();

        public override long Position { get => throw new NotSupportedException(); set => throw new NotSupportedException(); }

        public override async ValueTask<int> ReadAsync(Memory<byte> buffer, CancellationToken cancellationToken = default)
        {
            if (position < first.Length)
            {
                var n = Math.Min(buffer.Length, first.Length - position);
                first.AsMemory(position, n).CopyTo(buffer);
                position += n;
                return n;
            }

            await Task.Delay(Timeout.Infinite, cancellationToken);
            return 0;
        }

        public override Task<int> ReadAsync(byte[] buffer, int offset, int count, CancellationToken cancellationToken) =>
            ReadAsync(buffer.AsMemory(offset, count), cancellationToken).AsTask();

        public override int Read(byte[] buffer, int offset, int count) => ReadAsync(buffer, offset, count).GetAwaiter().GetResult();

        public override void Flush()
        {
        }

        public override long Seek(long offset, SeekOrigin origin) => throw new NotSupportedException();

        public override void SetLength(long value) => throw new NotSupportedException();

        public override void Write(byte[] buffer, int offset, int count) => throw new NotSupportedException();
    }
}
