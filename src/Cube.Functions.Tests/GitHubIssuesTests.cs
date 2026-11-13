using System.Text;
using Cube.Functions.Sources;
using Xunit;

namespace Cube.Functions.Tests;

/// <summary>Synthetic REST payloads; nothing here comes from a real repository.</summary>
public sealed class GitHubIssuesTests
{
    private const string Payload = """
        [
          { "number": 12, "title": "Checkout fails on empty cart", "user": { "login": "octo" }, "labels": [ { "name": "P1" } ],
            "updated_at": "2026-11-12T08:00:00Z", "type": { "id": 1, "name": "Bug" } },
          { "number": 13, "title": "Dark mode", "user": { "login": "octo" }, "labels": [ { "name": "enhancement" } ],
            "created_at": "2026-11-11T08:00:00Z", "type": null },
          { "number": 14, "title": "A pull request", "user": { "login": "octo" }, "labels": [], "pull_request": { "url": "x" },
            "updated_at": "2026-11-12T09:00:00Z" },
          { "title": "no number, skipped" }
        ]
        """;

    [Fact]
    public void Issues_parse_with_their_type_and_labels()
    {
        var issues = GitHubAppSource.ParseIssues(Encoding.UTF8.GetBytes(Payload));

        Assert.Equal(3, issues.Count);
        Assert.Equal("Bug", issues[0].TypeName);
        Assert.Equal(["P1"], issues[0].Labels);
        Assert.Equal("octo", issues[0].UserLogin);
        Assert.Null(issues[1].TypeName);
        Assert.Equal(new DateTimeOffset(2026, 11, 11, 8, 0, 0, TimeSpan.Zero), issues[1].UpdatedAt);
        Assert.True(issues[2].IsPullRequest);
    }

    [Fact]
    public void An_empty_or_odd_body_is_no_issues()
    {
        Assert.Empty(GitHubAppSource.ParseIssues(null));
        Assert.Empty(GitHubAppSource.ParseIssues(Encoding.UTF8.GetBytes("{\"message\":\"Not Found\"}")));
    }

    [Fact]
    public void A_json_body_that_Octokit_read_as_text_still_parses()
    {
        // What GitHub really sends: application/json, which Octokit keeps as a string, so GetRaw's Body is null.
        var issues = GitHubAppSource.ParseIssues(GitHubAppSource.BodyBytes(null, Payload));

        Assert.NotEmpty(issues);
    }

    [Theory]
    [InlineData("Bug", new string[0], "Bug")]
    [InlineData("SRE investigation", new[] { "bug" }, "SRE investigation")]
    [InlineData(null, new[] { "bug" }, "Bug")]
    [InlineData(null, new[] { "Enhancement" }, "Feature")]
    [InlineData(null, new[] { "feature" }, "Feature")]
    [InlineData(null, new[] { "task" }, "Task")]
    [InlineData(null, new[] { "code-fix", "sre-investigation" }, null)]
    [InlineData(" ", new string[0], null)]
    public void The_type_comes_from_issue_types_then_labels(string? typeName, string[] labels, string? expected) =>
        Assert.Equal(expected, GitHubAppSource.IssueType(typeName, labels));
}
