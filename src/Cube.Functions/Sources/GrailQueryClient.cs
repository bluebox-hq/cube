using System.Net;
using System.Net.Http.Headers;
using System.Net.Http.Json;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Cube.Functions.Sources;

/// <summary>
/// Read-only DQL over the Grail query API (Platform Storage Query v1):
/// <c>POST /platform/storage/query/v1/query:execute</c>, then <c>GET .../query:poll</c> while the
/// state is RUNNING. Authenticated with a platform token (<c>Authorization: Bearer</c>).
/// Documented at https://docs.dynatrace.com/docs/dynatrace-api/platform-api/platform-storage-query-v1.
/// </summary>
public sealed class GrailQueryClient
{
    private const string BasePath = "platform/storage/query/v1/";
    private static readonly TimeSpan MaxWait = TimeSpan.FromSeconds(25);
    private readonly HttpClient http;

    public GrailQueryClient(HttpClient http, Uri environment, string platformToken)
    {
        this.http = http;
        http.BaseAddress = PlatformUri(environment);
        http.DefaultRequestHeaders.Authorization = new AuthenticationHeaderValue("Bearer", platformToken);
        http.DefaultRequestHeaders.Accept.Add(new MediaTypeWithQualityHeaderValue("application/json"));
    }

    /// <summary>
    /// The platform APIs live on the "apps" host. Owners often paste the classic environment URL
    /// (<c>https://abc12345.live.dynatrace.com</c>); map it to <c>https://abc12345.apps.dynatrace.com</c>.
    /// </summary>
    public static Uri PlatformUri(Uri environment)
    {
        var host = environment.Host;
        if (host.EndsWith(".live.dynatrace.com", StringComparison.OrdinalIgnoreCase))
        {
            host = host[..^".live.dynatrace.com".Length] + ".apps.dynatrace.com";
        }

        return new UriBuilder(Uri.UriSchemeHttps, host).Uri;
    }

    /// <summary>Runs one query and returns its records. Throws <see cref="GrailQueryException"/> on any failure.</summary>
    public async Task<JsonArray> QueryAsync(string dql, CancellationToken ct)
    {
        var body = new { query = dql, requestTimeoutMilliseconds = 8000, maxResultRecords = DynatraceGrailSource.MaxProblems, timezone = "UTC" };
        using var execute = await http.PostAsJsonAsync(BasePath + "query:execute", body, ct);
        var state = await ReadAsync(execute, ct);
        var deadline = DateTimeOffset.UtcNow + MaxWait;
        // The token comes with the execute answer; poll answers need not repeat it.
        var token = state["requestToken"]?.GetValue<string>();
        while (IsRunning(state))
        {
            if (token is null)
            {
                throw new GrailQueryException("query running without a request token");
            }

            if (DateTimeOffset.UtcNow > deadline)
            {
                throw new GrailQueryException("query took too long");
            }

            using var poll = await http.GetAsync($"{BasePath}query:poll?request-token={Uri.EscapeDataString(token)}&request-timeout-milliseconds=5000", ct);
            state = await ReadAsync(poll, ct);
        }

        var final = state["state"]?.GetValue<string>();
        if (!string.Equals(final, "SUCCEEDED", StringComparison.OrdinalIgnoreCase))
        {
            throw new GrailQueryException($"query ended in state {final ?? "unknown"}");
        }

        return state["result"]?["records"] as JsonArray ?? [];
    }

    private static bool IsRunning(JsonNode state) =>
        state["state"]?.GetValue<string>() is "RUNNING" or "NOT_STARTED";

    private static async Task<JsonNode> ReadAsync(HttpResponseMessage response, CancellationToken ct)
    {
        if (response.StatusCode is HttpStatusCode.Unauthorized or HttpStatusCode.Forbidden)
        {
            throw new GrailQueryException($"Dynatrace refused the platform token ({(int)response.StatusCode}); check its scopes");
        }

        if (!response.IsSuccessStatusCode)
        {
            throw new GrailQueryException($"Dynatrace answered {(int)response.StatusCode}");
        }

        try
        {
            return await response.Content.ReadFromJsonAsync<JsonNode>(ct) ?? throw new GrailQueryException("empty response");
        }
        catch (JsonException e)
        {
            throw new GrailQueryException("response is not JSON", e);
        }
    }
}

public sealed class GrailQueryException : Exception
{
    public GrailQueryException(string message)
        : base(message)
    {
    }

    public GrailQueryException(string message, Exception inner)
        : base(message, inner)
    {
    }

    public GrailQueryException()
    {
    }
}
