namespace Cube.Functions.Voice;

/// <summary>Talking to the cube (ADR 0008, <c>contracts/voice.md</c>). App settings <c>Voice__*</c>, written by <c>infra/main.bicep</c>.</summary>
public sealed class VoiceOptions
{
    public const string Section = "Voice";

    /// <summary>The Azure AI Services resource, <c>https://&lt;name&gt;.cognitiveservices.azure.com/</c>: fast transcription. Null = voice is not set up.</summary>
    public Uri? SpeechEndpoint { get; set; }

    /// <summary>Its resource id; Speech synthesis takes an Entra token as <c>aad#&lt;resource id&gt;#&lt;token&gt;</c>.</summary>
    public string SpeechResourceId { get; set; } = string.Empty;

    /// <summary>Its region, for the synthesis endpoint <c>https://&lt;region&gt;.tts.speech.microsoft.com/</c>.</summary>
    public string SpeechRegion { get; set; } = string.Empty;

    /// <summary>Overrides the synthesis endpoint derived from <see cref="SpeechRegion"/>.</summary>
    public Uri? TtsEndpoint { get; set; }

    /// <summary>The same resource's OpenAI endpoint, <c>https://&lt;name&gt;.openai.azure.com/</c>.</summary>
    public Uri? OpenAiEndpoint { get; set; }

    /// <summary>The chat model deployment that writes the answers.</summary>
    public string ChatDeployment { get; set; } = string.Empty;

    /// <summary>Passed as <c>reasoning_effort</c>; empty = not sent (models without reasoning).</summary>
    public string ReasoningEffort { get; set; } = "none";

    public int MaxOutputTokens { get; set; } = 400;

    /// <summary>Candidate languages for language identification, comma-separated; the first is the fallback.</summary>
    public string Languages { get; set; } = "pl-PL,en-US";

    /// <summary>Neural voice per language, <c>lang=voice;lang=voice</c>.</summary>
    public string Voices { get; set; } = "pl-PL=pl-PL-AgnieszkaNeural;en-US=en-US-AvaMultilingualNeural";

    /// <summary>The owner's time zone for "what time is it" and clock times in the answer.</summary>
    public string TimeZone { get; set; } = "Europe/Warsaw";

    /// <summary>Longest recording accepted. The cube stops at 15 s; the margin covers its header and rounding.</summary>
    public TimeSpan MaxRecording { get; set; } = TimeSpan.FromSeconds(16);

    public TimeSpan MinRecording { get; set; } = TimeSpan.FromMilliseconds(300);

    /// <summary>Longest answer audio sent back; longer synthesis is cut. The cube holds 60 s (ADR 0011).</summary>
    public TimeSpan MaxAnswerAudio { get; set; } = TimeSpan.FromSeconds(60);

    /// <summary>
    /// A briefing older than this is not used and the answer comes from the twin (ADR 0011). Refreshes run every
    /// minute, so an older one means refreshes are failing.
    /// </summary>
    public TimeSpan BriefingMaxAge { get; set; } = TimeSpan.FromMinutes(10);

    /// <summary>Deadline for each of transcription, answer and synthesis.</summary>
    public TimeSpan StepTimeout { get; set; } = TimeSpan.FromSeconds(10);

    /// <summary>Questions per cube per hour, per Functions instance: a cost cap against a stuck button, not an exact quota.</summary>
    public int RequestsPerHour { get; set; } = 60;

    public long MaxRequestBytes => Wav.HeaderBytes + 1024 + (long)(MaxRecording.TotalSeconds * Wav.BytesPerSecond);

    public bool IsConfigured =>
        SpeechEndpoint is not null && OpenAiEndpoint is not null && ChatDeployment.Length > 0 && SpeechResourceId.Length > 0 && (SpeechRegion.Length > 0 || TtsEndpoint is not null);

    public IReadOnlyList<string> LanguageList =>
        [.. Languages.Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries)];

    /// <summary>The voice for <paramref name="language"/>; the first language's voice when it has none.</summary>
    public (string Language, string Voice) VoiceFor(string? language)
    {
        var voices = Voices.Split(';', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries)
            .Select(pair => pair.Split('=', 2, StringSplitOptions.TrimEntries))
            .Where(pair => pair.Length == 2 && pair[0].Length > 0 && pair[1].Length > 0)
            .ToList();
        var languages = LanguageList;
        var fallback = languages.Count > 0 ? languages[0] : null;
        var match = voices.Find(v => string.Equals(v[0], language, StringComparison.OrdinalIgnoreCase))
            ?? voices.Find(v => string.Equals(v[0], fallback, StringComparison.OrdinalIgnoreCase))
            ?? (voices.Count > 0 ? voices[0] : null);
        return match is null ? (language ?? "en-US", "en-US-AvaMultilingualNeural") : (match[0], match[1]);
    }

    public TimeZoneInfo Zone()
    {
        try
        {
            return TimeZoneInfo.FindSystemTimeZoneById(TimeZone);
        }
        catch (Exception e) when (e is TimeZoneNotFoundException or InvalidTimeZoneException)
        {
            return TimeZoneInfo.Utc;
        }
    }
}
