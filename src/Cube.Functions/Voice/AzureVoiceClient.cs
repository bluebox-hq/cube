using System.Net.Http.Headers;
using System.Net.Http.Json;
using System.Security;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using Azure.Core;
using Cube.Core.Voice;
using Microsoft.Extensions.Options;

namespace Cube.Functions.Voice;

public sealed record Transcript(string Text, string Language);

/// <summary>Speech to text with language identification among <c>languages</c>; null when nothing was recognised.</summary>
public interface ISpeechToText
{
    Task<Transcript?> TranscribeAsync(ReadOnlyMemory<byte> wav, IReadOnlyList<string> languages, CancellationToken ct);
}

/// <summary>The model that writes the spoken answer.</summary>
public interface IAnswerModel
{
    Task<string> AnswerAsync(IReadOnlyList<ChatMessage> messages, CancellationToken ct);
}

/// <summary>Text to speech: raw 16 kHz mono 16-bit PCM, at most <c>maxBytes</c>.</summary>
public interface ITextToSpeech
{
    Task<byte[]> SynthesizeAsync(string text, string language, string voice, int maxBytes, CancellationToken ct);
}

/// <summary>An Azure AI service failed or answered something unusable. The message never holds audio or text of the conversation.</summary>
public sealed class VoiceUpstreamException(string message, Exception? inner = null) : Exception(message, inner);

/// <summary>
/// Azure AI Speech (fast transcription, neural text to speech) and the Azure OpenAI chat model of one Azure AI
/// Services resource, over REST with the Functions' managed identity: no keys, no SDK packages (ADR 0008).
/// Request and response bodies are never logged.
/// </summary>
public sealed class AzureVoiceClient(IHttpClientFactory http, TokenCredential credential, IOptions<VoiceOptions> options) : ISpeechToText, IAnswerModel, ITextToSpeech
{
    public const string HttpClientName = "voice";
    public const string TranscribeApiVersion = "2025-10-15";
    private static readonly string[] Scope = ["https://cognitiveservices.azure.com/.default"];

    public async Task<Transcript?> TranscribeAsync(ReadOnlyMemory<byte> wav, IReadOnlyList<string> languages, CancellationToken ct)
    {
        var endpoint = options.Value.SpeechEndpoint ?? throw new VoiceUpstreamException("Voice__SpeechEndpoint is not set");
        using var request = new HttpRequestMessage(HttpMethod.Post, new Uri(endpoint, $"speechtotext/transcriptions:transcribe?api-version={TranscribeApiVersion}"));
        request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", await TokenAsync(ct));
        var audio = new ReadOnlyMemoryContent(wav);
        audio.Headers.ContentType = new MediaTypeHeaderValue("audio/wav");
        var definition = JsonSerializer.Serialize(new { locales = languages, profanityFilterMode = "None" });
        request.Content = new MultipartFormDataContent
        {
            { audio, "audio", "question.wav" },
            { new StringContent(definition, Encoding.UTF8, "application/json"), "definition" },
        };
        using var response = await SendAsync(request, "transcription", ct);
        var body = await response.Content.ReadFromJsonAsync<JsonObject>(ct) ?? throw new VoiceUpstreamException("transcription answered an empty body");
        return ReadTranscript(body, languages);
    }

    /// <summary>The whole text, and the language of the longest phrase (the first candidate when none is given).</summary>
    public static Transcript? ReadTranscript(JsonObject body, IReadOnlyList<string> languages)
    {
        var text = string.Join(" ", (body["combinedPhrases"] as JsonArray ?? [])
            .Select(p => p?["text"]?.GetValue<string>()?.Trim())
            .Where(t => !string.IsNullOrEmpty(t)));
        if (text.Length == 0)
        {
            return null;
        }

        var language = (body["phrases"] as JsonArray ?? [])
            .Select(p => (Locale: p?["locale"]?.GetValue<string>(), Length: p?["text"]?.GetValue<string>()?.Length ?? 0))
            .Where(p => !string.IsNullOrEmpty(p.Locale))
            .GroupBy(p => p.Locale!, StringComparer.OrdinalIgnoreCase)
            .OrderByDescending(g => g.Sum(p => p.Length))
            .Select(g => g.Key)
            .FirstOrDefault();
        var known = languages.FirstOrDefault(l => string.Equals(l, language, StringComparison.OrdinalIgnoreCase));
        return new Transcript(text, known ?? (languages.Count > 0 ? languages[0] : "en-US"));
    }

    public async Task<string> AnswerAsync(IReadOnlyList<ChatMessage> messages, CancellationToken ct)
    {
        var value = options.Value;
        var endpoint = value.OpenAiEndpoint ?? throw new VoiceUpstreamException("Voice__OpenAiEndpoint is not set");
        using var request = new HttpRequestMessage(HttpMethod.Post, new Uri(endpoint, "openai/v1/chat/completions"));
        request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", await TokenAsync(ct));
        request.Content = JsonContent.Create(ChatBody(value, messages));
        using var response = await SendAsync(request, "answer", ct);
        var body = await response.Content.ReadFromJsonAsync<JsonObject>(ct);
        return body?["choices"]?[0]?["message"]?["content"]?.GetValue<string>() ?? string.Empty;
    }

    /// <summary>The chat completions body: the deployment as <c>model</c> (Azure OpenAI v1 API), a token cap, and the reasoning effort when set.</summary>
    public static JsonObject ChatBody(VoiceOptions options, IReadOnlyList<ChatMessage> messages)
    {
        var body = new JsonObject
        {
            ["model"] = options.ChatDeployment,
            ["messages"] = new JsonArray([.. messages.Select(m => (JsonNode)new JsonObject { ["role"] = m.Role, ["content"] = m.Content })]),
            ["max_completion_tokens"] = options.MaxOutputTokens,
        };
        if (options.ReasoningEffort.Length > 0)
        {
            body["reasoning_effort"] = options.ReasoningEffort;
        }

        return body;
    }

    public async Task<byte[]> SynthesizeAsync(string text, string language, string voice, int maxBytes, CancellationToken ct)
    {
        var value = options.Value;
        var endpoint = value.TtsEndpoint ?? new Uri($"https://{value.SpeechRegion}.tts.speech.microsoft.com/");
        using var request = new HttpRequestMessage(HttpMethod.Post, new Uri(endpoint, "cognitiveservices/v1"));
        // Speech synthesis takes an Entra token with the resource id in front (Speech docs, "Text to speech REST API").
        request.Headers.TryAddWithoutValidation("Authorization", $"Bearer aad#{value.SpeechResourceId}#{await TokenAsync(ct)}");
        request.Headers.TryAddWithoutValidation("X-Microsoft-OutputFormat", "raw-16khz-16bit-mono-pcm");
        request.Headers.UserAgent.ParseAdd("bluebox-cube");
        request.Content = new StringContent(Ssml(text, language, voice), Encoding.UTF8, "application/ssml+xml");
        using var response = await SendAsync(request, "synthesis", ct);
        await using var stream = await response.Content.ReadAsStreamAsync(ct);
        using var pcm = new MemoryStream();
        var buffer = new byte[16 * 1024];
        int n;
        while ((n = await stream.ReadAsync(buffer, ct)) > 0)
        {
            var take = Math.Min(n, maxBytes - (int)pcm.Length);
            pcm.Write(buffer, 0, take);
            if (pcm.Length >= maxBytes)
            {
                break; // longer than the cap: cut, the cube plays what it gets
            }
        }

        return pcm.ToArray();
    }

    /// <summary>One voice, the text escaped: nothing the model writes can become SSML markup.</summary>
    public static string Ssml(string text, string language, string voice) =>
        $"<speak version='1.0' xmlns='http://www.w3.org/2001/10/synthesis' xml:lang='{SecurityElement.Escape(language)}'><voice name='{SecurityElement.Escape(voice)}'>{SecurityElement.Escape(text)}</voice></speak>";

    private async Task<string> TokenAsync(CancellationToken ct) =>
        (await credential.GetTokenAsync(new TokenRequestContext(Scope), ct)).Token;

    private async Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, string step, CancellationToken ct)
    {
        var response = await http.CreateClient(HttpClientName).SendAsync(request, HttpCompletionOption.ResponseHeadersRead, ct);
        if (!response.IsSuccessStatusCode)
        {
            var status = (int)response.StatusCode;
            response.Dispose();
            throw new VoiceUpstreamException($"{step} answered HTTP {status}");
        }

        return response;
    }
}
