using System.Text.RegularExpressions;

namespace Cube.Functions.Functions;

/// <summary>Turns markdown report sections into what a 1.75" screen and a voice can carry.</summary>
public static partial class ReportText
{
    public const int MaxChars = 600;

    public static string? Excerpt(string? markdown)
    {
        if (string.IsNullOrWhiteSpace(markdown))
        {
            return null;
        }

        var text = Link().Replace(markdown, "${t}");
        text = MarkdownNoise().Replace(text, string.Empty);
        text = Whitespace().Replace(text, " ").Trim();
        return text.Length <= MaxChars ? text : string.Concat(text.AsSpan(0, MaxChars - 1), "…");
    }

    /// <summary>First GitHub issue or PR URL in the section (L9).</summary>
    public static object? ParseTrackingIssue(string? markdown)
    {
        if (markdown is null)
        {
            return null;
        }

        var m = IssueUrl().Match(markdown);
        return m.Success ? new { repo = $"{m.Groups["owner"].Value}/{m.Groups["repo"].Value}", number = int.Parse(m.Groups["number"].Value, System.Globalization.CultureInfo.InvariantCulture), url = m.Value } : null;
    }

    [GeneratedRegex(@"https://github\.com/(?<owner>[\w.-]+)/(?<repo>[\w.-]+)/(?:issues|pull)/(?<number>\d+)")]
    private static partial Regex IssueUrl();

    [GeneratedRegex(@"\[(?<t>[^\]]*)\]\([^)]*\)")]
    private static partial Regex Link();

    [GeneratedRegex(@"[`*_#>]")]
    private static partial Regex MarkdownNoise();

    [GeneratedRegex(@"\s+")]
    private static partial Regex Whitespace();
}
