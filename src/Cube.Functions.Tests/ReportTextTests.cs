using Cube.Functions.Functions;
using Xunit;

namespace Cube.Functions.Tests;

public sealed class ReportTextTests
{
    [Fact]
    public void Excerpt_strips_markdown_and_caps_length()
    {
        var text = ReportText.Excerpt("Guest checkouts return **HTTP 500** since the `v1.4.2` deploy.\n\nSee [trace](https://x/y).");

        Assert.Equal("Guest checkouts return HTTP 500 since the v1.4.2 deploy. See trace.", text);
        Assert.Equal(ReportText.MaxChars, ReportText.Excerpt(new string('a', 2000))!.Length);
        Assert.Null(ReportText.Excerpt("  "));
    }

    [Fact]
    public void Tracking_issue_url_is_parsed_from_markdown()
    {
        var tracking = ReportText.ParseTrackingIssue("Filed as https://github.com/example/fabulous-app/issues/3 for the agent.");

        Assert.NotNull(tracking);
        Assert.Contains("\"number\":3", System.Text.Json.JsonSerializer.Serialize(tracking), StringComparison.Ordinal);
        Assert.Null(ReportText.ParseTrackingIssue("no link here"));
    }
}
