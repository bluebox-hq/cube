using System.Globalization;
using System.Text;
using System.Text.RegularExpressions;
using Cube.Core.Projection;
using Cube.Core.Sources;
using Cube.Core.State;

namespace Cube.Core.Voice;

/// <summary>
/// The facts a spoken answer may use when the cloud has them (ADR 0011): the cube's projected state, as
/// <see cref="VoiceContext"/> writes it, plus the Bluebox reports of the open investigations (summary, impact,
/// root cause, recommendation), so the cube can tell what an outage is about. Built by each refresh, read by the
/// voice endpoint. Plain text, at most <see cref="MaxChars"/> characters; no ids, URLs or anything that looks
/// like a secret.
/// </summary>
public static partial class VoiceBriefing
{
    /// <summary>Hard limit of the whole briefing, about 2 000 tokens.</summary>
    public const int MaxChars = 8000;

    /// <summary>Reports of at most this many open investigations, newest update first.</summary>
    public const int MaxReports = 3;

    /// <summary>Budget of all reports together; the state gets the rest of <see cref="MaxChars"/>.</summary>
    public const int MaxReportsChars = 4000;

    /// <summary>Budget of the Claude Code session context (ADR 0023); the state gets what is left.</summary>
    public const int MaxAgentContextChars = 2400;

    /// <summary>Each report section (summary, impact, root cause, recommendation) is cut to this.</summary>
    public const int MaxSectionChars = 350;

    /// <summary>Ends the state part when it did not fit.</summary>
    public const string StateCutNote = "(the rest of the state is left out)\n";

    private const string Redacted = "(redacted)";

    /// <summary>
    /// The open investigations whose report the briefing wants: open, investigating or escalated, newest update
    /// first, at most <see cref="MaxReports"/>. Empty when Bluebox has never been read.
    /// </summary>
    public static IReadOnlyList<BlueboxInvestigation> ReportsWanted(Inputs inputs)
    {
        var bluebox = inputs.Bluebox switch
        {
            SourceResult<BlueboxSnapshot>.Ok ok => ok.Value,
            SourceResult<BlueboxSnapshot>.Failed failed => failed.LastValue,
            _ => null,
        };

        return bluebox is null
            ? []
            : [.. bluebox.Investigations.Where(IsOpen).OrderByDescending(i => i.UpdatedAt).Take(MaxReports)];
    }

    /// <param name="inputs">One refresh's inputs; ages in the briefing are relative to <see cref="Inputs.Now"/>.</param>
    /// <param name="reports">Reports by investigation id; investigations without one are listed as having none.</param>
    /// <param name="zone">The owner's time zone.</param>
    /// <param name="state">The state projected from <paramref name="inputs"/>, when the caller has it already.</param>
    public static string Build(Inputs inputs, IReadOnlyDictionary<string, BlueboxReport> reports, TimeZoneInfo zone, CubeState? state = null)
    {
        state ??= CubeProjection.Project(inputs);
        var local = TimeZoneInfo.ConvertTime(inputs.Now, zone);
        var header = string.Create(CultureInfo.InvariantCulture, $"Facts as of {local:yyyy-MM-dd HH:mm}; every age below is relative to that time.\n");
        var reportText = Reports(ReportsWanted(inputs), reports, inputs.Now);
        // Titles and names reach the state part too, so it is redacted like the reports.
        var agentText = AgentContext(state, inputs.Agents, inputs.Now);
        var facts = CutAtLine(Redact(VoiceContext.Facts(state, inputs.Now, zone)), MaxChars - header.Length - reportText.Length - agentText.Length, StateCutNote);
        var briefing = header + facts + agentText + reportText;
        return briefing.Length <= MaxChars ? briefing : briefing[..MaxChars];
    }

    /// <summary>What the model sees: the current time, then the briefing, which says when it was built.</summary>
    public static string ForQuestion(string briefing, DateTimeOffset now, TimeZoneInfo zone) =>
        VoiceContext.NowLine(now, zone) + briefing;

    /// <summary>
    /// One report section as plain spoken-style text: link texts kept, bare URLs as "(link)", secrets as
    /// "(redacted)", no markdown marks or line breaks, at most <paramref name="max"/> characters, cut at a word.
    /// Null when nothing is left.
    /// </summary>
    public static string? Excerpt(string? markdown, int max = MaxSectionChars)
    {
        if (string.IsNullOrWhiteSpace(markdown))
        {
            return null;
        }

        var text = Redact(VoicePrompt.WithoutLinks(markdown, "(link)"));
        text = MarkdownNoise().Replace(text, " ");
        text = new string([.. text.Select(c => char.IsControl(c) ? ' ' : c)]);
        text = Whitespace().Replace(text, " ").Trim();
        if (text.Length == 0)
        {
            return null;
        }

        if (text.Length <= max)
        {
            return text;
        }

        var cut = text[..(max - 1)];
        var space = cut.LastIndexOf(' ');
        return (space > max / 2 ? cut[..space] : cut) + "…";
    }

    /// <summary>
    /// Replaces what looks like a credential: known token prefixes (GitHub, Dynatrace, the cube's hook token,
    /// cloud keys), "token: …"-style assignments and long runs of letters and digits.
    /// </summary>
    public static string Redact(string text)
    {
        text = KnownToken().Replace(text, Redacted);
        text = Assignment().Replace(text, m => $"{m.Groups["name"].Value}{m.Groups["sep"].Value} {Redacted}");
        return LongRun().Replace(text, m => m.Value.Any(char.IsAsciiDigit) && m.Value.Any(char.IsAsciiLetter) ? Redacted : m.Value);
    }

    /// <summary>
    /// What the Claude Code sessions on the cube are about (ADR 0023): per session the owner's last request and
    /// Claude's last answer, as the hook sent them (already shortened and redacted). Same sessions and order as the
    /// cube shows. Empty when no session carries any.
    /// </summary>
    private static string AgentContext(CubeState state, AgentInputs? agents, DateTimeOffset asOf)
    {
        if (agents is null || state.Agents is not Section<Agents>.Available { Value: var shown })
        {
            return string.Empty;
        }

        var text = new StringBuilder("What the Claude Code sessions are about (the owner's words and Claude's, shortened):\n");
        var header = text.Length;
        foreach (var session in shown.Sessions.Where(s => s.Source == AgentSource.ClaudeCode))
        {
            if (agents.ClaudeCode.FirstOrDefault(c => c.Id == session.Id) is not { } stored || (stored.Prompt is null && stored.Answer is null))
            {
                continue;
            }

            var one = new StringBuilder();
            var title = session.Title is { } t ? $" \"{Clean(t)}\"" : string.Empty;
            one.Append(CultureInfo.InvariantCulture, $"- {Clean(session.Project)}{title}, last activity {Ago(session.UpdatedAt, asOf)}:\n");
            if (stored.Prompt is { } prompt)
            {
                one.Append(CultureInfo.InvariantCulture, $"  Owner asked: {Excerpt(prompt, ClaudeCodeEvents.MaxPrompt)}\n");
            }

            if (stored.Answer is { } answer)
            {
                one.Append(CultureInfo.InvariantCulture, $"  Claude's last answer: {Excerpt(answer, ClaudeCodeEvents.MaxAnswer)}\n");
            }

            if (text.Length + one.Length > MaxAgentContextChars)
            {
                break;
            }

            text.Append(one);
        }

        return text.Length == header ? string.Empty : text.ToString();
    }

    private static bool IsOpen(BlueboxInvestigation i) =>
        i.Status is BlueboxInvestigationStatus.Open or BlueboxInvestigationStatus.Investigating or BlueboxInvestigationStatus.Escalated;

    private static string Reports(IReadOnlyList<BlueboxInvestigation> wanted, IReadOnlyDictionary<string, BlueboxReport> reports, DateTimeOffset asOf)
    {
        if (wanted.Count == 0)
        {
            return string.Empty;
        }

        var text = new StringBuilder("Bluebox reports of the open investigations, newest first:\n");
        var included = 0;
        foreach (var investigation in wanted)
        {
            var one = Report(investigation, reports.GetValueOrDefault(investigation.Id), asOf);
            if (text.Length + one.Length > MaxReportsChars)
            {
                break;
            }

            text.Append(one);
            included++;
        }

        if (included == 0)
        {
            return string.Empty;
        }

        if (included < wanted.Count)
        {
            text.Append(CultureInfo.InvariantCulture, $"- {wanted.Count - included} more not included.\n");
        }

        return text.ToString();
    }

    private static string Report(BlueboxInvestigation investigation, BlueboxReport? report, DateTimeOffset asOf)
    {
        var status = investigation.Status switch
        {
            BlueboxInvestigationStatus.Escalated => "needs the owner",
            BlueboxInvestigationStatus.Investigating => "being investigated",
            _ => "open",
        };
        var severity = investigation.Severity is { } s ? $", {s.ToString().ToLowerInvariant()} severity" : string.Empty;
        var entity = investigation.EntityName is { } e ? $" on {Clean(e)}" : string.Empty;
        var text = new StringBuilder();
        text.Append(CultureInfo.InvariantCulture, $"- \"{Clean(investigation.Title)}\"{entity}: {status}{severity}, started {Ago(investigation.CreatedAt, asOf)}, updated {Ago(investigation.UpdatedAt, asOf)}.\n");
        if (report is null)
        {
            text.Append("  The report is not available right now.\n");
            return text.ToString();
        }

        Section(text, "Summary", report.Summary);
        Section(text, "Impact", report.Impact);
        Section(text, "Root cause", report.RootCause);
        Section(text, "Recommendation", report.Recommendation);
        if (report.Truncated)
        {
            text.Append("  Bluebox cut this report short.\n");
        }

        return text.ToString();
    }

    private static void Section(StringBuilder text, string name, string? markdown)
    {
        if (Excerpt(markdown) is { } excerpt)
        {
            text.Append(CultureInfo.InvariantCulture, $"  {name}: {excerpt}\n");
        }
    }

    /// <summary>A title or entity name: one line, secrets redacted, like every other title in the context.</summary>
    private static string Clean(string value) => VoiceContext.Clip(Redact(value));

    private static string Ago(DateTimeOffset at, DateTimeOffset asOf)
    {
        var age = asOf - at;
        return age switch
        {
            { TotalMinutes: < 1 } => "just now",
            { TotalHours: < 1 } => string.Create(CultureInfo.InvariantCulture, $"{(int)age.TotalMinutes} min ago"),
            { TotalDays: < 2 } => string.Create(CultureInfo.InvariantCulture, $"{(int)age.TotalHours} h ago"),
            _ => string.Create(CultureInfo.InvariantCulture, $"{(int)age.TotalDays} days ago"),
        };
    }

    /// <summary>The first lines of <paramref name="text"/> that fit in <paramref name="max"/>, with a note when some were left out.</summary>
    private static string CutAtLine(string text, int max, string note)
    {
        if (text.Length <= max)
        {
            return text;
        }

        var room = Math.Max(0, max - note.Length);
        var end = text.LastIndexOf('\n', Math.Max(0, Math.Min(room, text.Length) - 1));
        return (end >= 0 ? text[..(end + 1)] : string.Empty) + (max >= note.Length ? note : string.Empty);
    }

    [GeneratedRegex(@"(?:\bgh[pousr]_|\bgithub_pat_|\bcubecc_|\bdt0[a-z][0-9]{2}\.|\bsk-|\bxox[abpors]-|\bAKIA)[A-Za-z0-9._\-]{8,}|\beyJ[A-Za-z0-9_\-]{8,}\.[A-Za-z0-9_\-]{8,}\.[A-Za-z0-9_\-]*|-----BEGIN [A-Z ]*PRIVATE KEY-----")]
    private static partial Regex KnownToken();

    // "Bearer <value>", or a credential name followed by ":" or "=" and a value; "the token expired" stays.
    [GeneratedRegex(@"(?:(?<name>\bbearer)(?<sep>)\s+|(?<name>\b(?:token|password|passwd|secret|api[_-]?key|access[_-]?key|account[_-]?key|shared[_-]?access[_-]?key))(?<sep>\s*[:=])\s*)[^\s,;]{6,}", RegexOptions.IgnoreCase)]
    private static partial Regex Assignment();

    // No "/": "owner/repository" names may be long; base64 with slashes still splits into long runs.
    [GeneratedRegex(@"[A-Za-z0-9+=_\-]{40,}")]
    private static partial Regex LongRun();

    [GeneratedRegex(@"[`*#>|~]|^\s*[-+]\s+", RegexOptions.Multiline)]
    private static partial Regex MarkdownNoise();

    [GeneratedRegex(@"\s+")]
    private static partial Regex Whitespace();
}
