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

    [Theory]
    [InlineData("escalated", BlueboxInvestigationStatus.Escalated)]
    [InlineData("CANCELED", BlueboxInvestigationStatus.Cancelled)]
    [InlineData("done", BlueboxInvestigationStatus.Completed)]
    [InlineData(null, BlueboxInvestigationStatus.Open)]
    public void Status_mapping_is_case_insensitive_and_defaults_to_open(string? raw, BlueboxInvestigationStatus expected) =>
        Assert.Equal(expected, BlueboxMcpSource.ParseStatus(raw));
}
