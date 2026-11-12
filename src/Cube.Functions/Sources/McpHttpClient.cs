using System.Globalization;
using System.Net.Http.Headers;
using System.Net.Http.Json;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.Json.Serialization;

namespace Cube.Functions.Sources;

/// <summary>
/// Minimal MCP client over Streamable HTTP: initialize once, then tools/call. JSON-RPC 2.0. A server
/// may answer with plain JSON or with an event stream; both are read. Kept dependency-free so
/// upstream SDK churn cannot break the poll.
/// </summary>
public sealed class McpHttpClient(HttpClient http)
{
    private const string ProtocolVersion = "2025-06-18";
    private string? sessionId;
    private int nextId;

    public async Task<JsonNode> CallToolAsync(string tool, object arguments, CancellationToken ct)
    {
        if (sessionId is null)
        {
            await InitializeAsync(ct);
        }

        var result = await RpcAsync("tools/call", new { name = tool, arguments }, ct);
        if (result["isError"]?.GetValue<bool>() == true)
        {
            throw new McpException($"{tool}: {result["content"]?[0]?["text"]?.GetValue<string>() ?? "tool error"}");
        }

        // Structured content when the server provides it; otherwise parse the first text block as JSON.
        if (result["structuredContent"] is { } structured)
        {
            return structured;
        }

        var text = result["content"]?.AsArray().FirstOrDefault(c => c?["type"]?.GetValue<string>() == "text")?["text"]?.GetValue<string>()
            ?? throw new McpException($"{tool}: empty result");
        return JsonNode.Parse(text) ?? throw new McpException($"{tool}: result is not JSON");
    }

    private async Task InitializeAsync(CancellationToken ct)
    {
        var result = await RpcAsync("initialize", new
        {
            protocolVersion = ProtocolVersion,
            capabilities = new { },
            clientInfo = new { name = "bluebox-cube", version = "0.1" },
        }, ct);
        _ = result;
        await NotifyAsync("notifications/initialized", ct);
    }

    private async Task<JsonNode> RpcAsync(string method, object @params, CancellationToken ct)
    {
        var id = Interlocked.Increment(ref nextId);
        using var request = NewRequest(new { jsonrpc = "2.0", id, method, @params });
        // Headers only: an event stream may stay open after the response, so the body is read as it arrives.
        using var response = await http.SendAsync(request, HttpCompletionOption.ResponseHeadersRead, ct);
        if (response.Headers.TryGetValues("Mcp-Session-Id", out var ids))
        {
            sessionId = ids.FirstOrDefault();
        }

        response.EnsureSuccessStatusCode();

        // HttpClient.Timeout stops at the headers when the body is streamed; keep the same bound on the body.
        using var read = CancellationTokenSource.CreateLinkedTokenSource(ct);
        if (http.Timeout != Timeout.InfiniteTimeSpan)
        {
            read.CancelAfter(http.Timeout);
        }

        var stream = string.Equals(response.Content.Headers.ContentType?.MediaType, "text/event-stream", StringComparison.OrdinalIgnoreCase);
        var envelope = (stream
            ? await FromEventStreamAsync(await response.Content.ReadAsStreamAsync(read.Token), id, read.Token)
            : JsonNode.Parse(await response.Content.ReadAsStringAsync(read.Token)))
            ?? throw new McpException($"{method}: empty JSON-RPC response");
        if (envelope["error"] is { } error)
        {
            throw new McpException($"{method}: {error["message"]?.GetValue<string>() ?? error.ToJsonString()}");
        }

        return envelope["result"] ?? throw new McpException($"{method}: no result");
    }

    /// <summary>
    /// Reads events until the one carrying the response to request <paramref name="id"/> and returns it
    /// without waiting for the stream to end; a server may send notifications before it. Lines end at
    /// CR, LF or CRLF only (as SSE defines), so U+2028 and friends inside JSON strings stay intact.
    /// </summary>
    private static async Task<JsonNode?> FromEventStreamAsync(Stream body, int id, CancellationToken ct)
    {
        using var reader = new StreamReader(body);
        var data = new List<string>();
        var expected = id.ToString(CultureInfo.InvariantCulture);
        while (true)
        {
            var line = await reader.ReadLineAsync(ct);
            if (line is not null && line.StartsWith("data:", StringComparison.Ordinal))
            {
                data.Add(line[5..].TrimStart(' '));
                continue;
            }

            if ((line is null || line.Length == 0) && data.Count > 0)
            {
                var message = JsonNode.Parse(string.Join('\n', data));
                if (message?["id"]?.ToJsonString() == expected)
                {
                    return message;
                }

                data.Clear();
            }

            if (line is null)
            {
                return null;
            }
        }
    }

    private async Task NotifyAsync(string method, CancellationToken ct)
    {
        using var request = NewRequest(new { jsonrpc = "2.0", method });
        using var response = await http.SendAsync(request, ct);
        _ = response;
    }

    private HttpRequestMessage NewRequest(object body)
    {
        var request = new HttpRequestMessage(HttpMethod.Post, string.Empty) { Content = JsonContent.Create(body, options: Json) };
        request.Headers.Accept.Add(new MediaTypeWithQualityHeaderValue("application/json"));
        request.Headers.Accept.Add(new MediaTypeWithQualityHeaderValue("text/event-stream"));
        request.Headers.Add("MCP-Protocol-Version", ProtocolVersion);
        if (sessionId is not null)
        {
            request.Headers.Add("Mcp-Session-Id", sessionId);
        }

        return request;
    }

    // Null properties are left out, never sent as null: the server validates arguments against the tool's input
    // schema first ("cursor": {"type": "string"}), and an explicit null fails the whole call with isError.
    private static readonly JsonSerializerOptions Json = new(JsonSerializerDefaults.Web) { DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull };
}

public sealed class McpException(string message) : Exception(message);
