using System.Globalization;
using System.Text.Json.Nodes;
using Cube.Core.Sources;
using Microsoft.Extensions.Logging;

namespace Cube.Functions.Sources;

/// <summary>
/// IBlueboxSource over the public Bluebox MCP server (contracts/sources.md). Parsing is tolerant:
/// unknown fields are ignored, missing optional fields become null, unknown enum values map to
/// the safest option (L8).
/// </summary>
public sealed class BlueboxMcpSource(McpHttpClient mcp, ILogger? log = null) : IBlueboxSource
{
    private const int PageSize = 50;
    public const int MaxPages = 6;

    public async Task<IReadOnlyList<BlueboxInvestigation>> ListInvestigationsAsync(TimeSpan since, CancellationToken cancellationToken)
    {
        var result = new List<BlueboxInvestigation>();
        string? cursor = null;
        for (var page = 0; page < MaxPages; page++)
        {
            // The first page has no cursor key at all: the server refuses "cursor": null (McpHttpClient leaves nulls out).
            var node = await mcp.CallToolAsync("list_investigations", new { since = SinceArgument(since), limit = PageSize, cursor }, cancellationToken);
            result.AddRange(ParseInvestigations(node));
            cursor = node["next_cursor"]?.GetValue<string>() ?? node["cursor"]?.GetValue<string>();
            if (string.IsNullOrEmpty(cursor))
            {
                return result;
            }
        }

        // Newest first (created_at): what is left out are the oldest investigations of the window.
        log?.LogWarning("list_investigations has more than {Max} investigations in {Since}; the oldest are left out", MaxPages * PageSize, SinceArgument(since));
        return result;
    }

    public async Task<BlueboxReport?> GetInvestigationAsync(string investigationId, CancellationToken cancellationToken)
    {
        var node = await mcp.CallToolAsync("get_investigation", new { investigation_id = investigationId }, cancellationToken);
        return ParseReport(node);
    }

    public async Task<IReadOnlyList<BlueboxService>> ListServicesAsync(bool withProblemsOnly, CancellationToken cancellationToken)
    {
        object arguments = withProblemsOnly ? new { has_problems = true, limit = PageSize } : new { limit = PageSize };
        var node = await mcp.CallToolAsync("list_services", arguments, cancellationToken);
        return ParseServices(node);
    }

    // ---- parsing (public for tests) -------------------------------------------------------

    public static IReadOnlyList<BlueboxInvestigation> ParseInvestigations(JsonNode node)
    {
        var items = node["investigations"]?.AsArray() ?? node["items"]?.AsArray() ?? [];
        var list = new List<BlueboxInvestigation>();
        foreach (var item in items)
        {
            if (item is null || Str(item, "investigation_id") is not { } id)
            {
                continue;
            }

            list.Add(new BlueboxInvestigation(
                id,
                Str(item, "title") ?? "(untitled)",
                // Only the triage stage: "status" is the agent run's state (completed, failed, running), not whether
                // the investigation is still open, so it is never used in its place.
                ParseStatus(Str(item, "investigation_status")),
                ParseSeverity(Str(item, "severity")),
                item["signals_count"]?.GetValue<int>() ?? 0,
                Time(item, "created_at") ?? DateTimeOffset.UnixEpoch,
                Time(item, "updated_at") ?? Time(item, "created_at") ?? DateTimeOffset.UnixEpoch,
                Time(item, "resolved_at"),
                Str(item, "entity_name") ?? Str(item, "entity") ?? Str(item, "service_name")));
        }

        return list;
    }

    public static BlueboxReport? ParseReport(JsonNode node)
    {
        var headers = ParseInvestigations(new JsonObject { ["investigations"] = new JsonArray(node.DeepClone()) });
        if (headers.Count == 0)
        {
            return null;
        }

        var header = headers[0];

        var sections = new Dictionary<string, (string? Text, bool Truncated)>(StringComparer.OrdinalIgnoreCase);
        foreach (var section in node["report_sections"]?.AsArray() ?? [])
        {
            if (section is null || Str(section, "key") is not { } key)
            {
                continue;
            }

            sections[key] = (Str(section, "markdown") ?? Str(section, "content") ?? Str(section, "text"), section["markdown_truncated"]?.GetValue<bool>() ?? false);
        }

        string? Section(string key) => sections.TryGetValue(key, out var s) ? s.Text : null;
        return new BlueboxReport(header, Section("summary"), Section("impact"), Section("root_cause"), Section("recommendation"), Section("tracking_issue"), sections.Values.Any(s => s.Truncated));
    }

    public static IReadOnlyList<BlueboxService> ParseServices(JsonNode node)
    {
        var items = node["services"]?.AsArray() ?? node["items"]?.AsArray() ?? [];
        var list = new List<BlueboxService>();
        foreach (var item in items)
        {
            if (item is null || Str(item, "entity_id") is not { } id)
            {
                continue;
            }

            list.Add(new BlueboxService(id, Str(item, "service_name") ?? id, Str(item, "environment"), ParseHealth(Str(item, "health")), item["problem_count"]?.GetValue<int>() ?? 0));
        }

        return list;
    }

    public static BlueboxInvestigationStatus ParseStatus(string? value) => value?.ToUpperInvariant() switch
    {
        "OPEN" => BlueboxInvestigationStatus.Open,
        "INVESTIGATING" or "RUNNING" or "IN_PROGRESS" => BlueboxInvestigationStatus.Investigating,
        "RESOLVED" => BlueboxInvestigationStatus.Resolved,
        "ESCALATED" => BlueboxInvestigationStatus.Escalated,
        "ARCHIVED" => BlueboxInvestigationStatus.Archived,
        "CANCELLED" or "CANCELED" => BlueboxInvestigationStatus.Cancelled,
        "COMPLETED" or "DONE" => BlueboxInvestigationStatus.Completed,
        _ => BlueboxInvestigationStatus.Open,
    };

    public static BlueboxSeverity? ParseSeverity(string? value) => value?.ToUpperInvariant() switch
    {
        "LOW" or "INFO" => BlueboxSeverity.Low,
        "MEDIUM" or "WARNING" or "WARN" => BlueboxSeverity.Medium,
        "HIGH" or "ERROR" => BlueboxSeverity.High,
        "CRITICAL" or "FATAL" => BlueboxSeverity.Critical,
        _ => null,
    };

    private static BlueboxHealth ParseHealth(string? value) => value?.ToUpperInvariant() switch
    {
        "HEALTHY" or "OK" => BlueboxHealth.Healthy,
        "DEGRADED" or "UNHEALTHY" => BlueboxHealth.Degraded,
        _ => BlueboxHealth.Unknown,
    };

    private static string SinceArgument(TimeSpan since) => since.TotalDays >= 1 ? $"{(int)Math.Ceiling(since.TotalDays)}d" : $"{(int)Math.Ceiling(since.TotalHours)}h";

    private static string? Str(JsonNode item, string key) => item[key] is { } n && n.GetValueKind() == System.Text.Json.JsonValueKind.String ? n.GetValue<string>() : null;

    private static DateTimeOffset? Time(JsonNode item, string key) =>
        Str(item, key) is { } s && DateTimeOffset.TryParse(s, CultureInfo.InvariantCulture, DateTimeStyles.AssumeUniversal, out var t) ? t : null;
}
