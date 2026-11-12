using System.Diagnostics;
using System.Globalization;
using System.Net;
using Cube.Core.Voice;
using Cube.Functions.Infrastructure;
using Cube.Functions.Pairing;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.Mvc;
using Microsoft.Azure.Functions.Worker;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;

namespace Cube.Functions.Voice;

/// <summary>
/// Talking to the cube (ADR 0008, <c>contracts/voice.md</c>): the cube posts what the owner said as a WAV and
/// gets the spoken answer back as a WAV. Speech to text, an answer grounded only in the cube's own briefing (ADR
/// 0011) or, without a usable one, its twin, text to speech. Read-only. Audio is never stored; transcripts and
/// answers are never logged, only lengths and timings.
/// </summary>
public sealed class VoiceFunction(
    IDeviceRecords devices,
    ICubeStateReader states,
    IBriefingReader briefings,
    ISpeechToText stt,
    IAnswerModel model,
    ITextToSpeech tts,
    VoiceLimiter limiter,
    ConversationMemory conversations,
    TimeProvider time,
    IOptions<VoiceOptions> options,
    ILogger<VoiceFunction> log)
{
    /// <summary>Names the conversation a question belongs to (ADR 0009); optional.</summary>
    public const string ConversationHeader = "X-Cube-Conversation";

    public sealed record TextReply(string Language, string Transcript, string Answer);

    [Function("Voice")]
    public async Task<IActionResult> Ask([HttpTrigger(AuthorizationLevel.Anonymous, "post", Route = "devices/{deviceId}/voice")] HttpRequest request, string deviceId, CancellationToken ct)
    {
        var auth = await DeviceKeyAuth.CheckAsync(devices, request, deviceId, ct);
        if (DeviceKeyAuth.Denied(auth) is { } denied)
        {
            if (auth == DeviceKeyAuth.Outcome.NotThisCube)
            {
                log.LogWarning("Voice request for {DeviceId} with a key that is not the cube's", deviceId);
            }

            return denied;
        }

        var o = options.Value;
        if (!o.IsConfigured)
        {
            return Error(HttpStatusCode.ServiceUnavailable, "not_configured", "voice is not set up in this cloud");
        }

        var contentType = request.ContentType ?? string.Empty;
        if (!contentType.StartsWith("audio/wav", StringComparison.OrdinalIgnoreCase) && !contentType.StartsWith("audio/x-wav", StringComparison.OrdinalIgnoreCase)
            && !contentType.StartsWith("audio/wave", StringComparison.OrdinalIgnoreCase))
        {
            return Error(HttpStatusCode.UnsupportedMediaType, "bad_audio", "Content-Type must be audio/wav");
        }

        if (request.ContentLength > o.MaxRequestBytes)
        {
            return Error(HttpStatusCode.RequestEntityTooLarge, "too_large", $"at most {o.MaxRecording.TotalSeconds:0} s of 16 kHz mono 16-bit audio");
        }

        var wav = await ReadCappedAsync(request.Body, o.MaxRequestBytes, ct);
        if (wav is null)
        {
            return Error(HttpStatusCode.RequestEntityTooLarge, "too_large", $"at most {o.MaxRecording.TotalSeconds:0} s of 16 kHz mono 16-bit audio");
        }

        switch (Wav.Parse(wav, o.MinRecording, o.MaxRecording, out _))
        {
            case Wav.Problem.None:
                break;
            case Wav.Problem.TooShort:
                return Error(HttpStatusCode.UnprocessableEntity, "no_speech", "the recording is too short");
            case Wav.Problem.TooLong:
                return Error(HttpStatusCode.RequestEntityTooLarge, "too_large", $"at most {o.MaxRecording.TotalSeconds:0} s of audio");
            case Wav.Problem.WrongFormat:
                return Error(HttpStatusCode.BadRequest, "bad_audio", "audio must be PCM, 16 kHz, mono, 16-bit");
            default:
                return Error(HttpStatusCode.BadRequest, "bad_audio", "the body is not a WAV file");
        }

        using var lease = limiter.TryEnter(deviceId, o.RequestsPerHour);
        if (lease is null)
        {
            log.LogWarning("Voice request from {DeviceId} refused: one at a time, at most {PerHour} an hour", deviceId, o.RequestsPerHour);
            return Error(HttpStatusCode.TooManyRequests, "busy", "one question at a time; try again in a minute");
        }

        var wantsText = AcceptsJsonOnly(request);
        var timings = new List<(string Step, long Ms)>();
        try
        {
            var watch = Stopwatch.StartNew();
            // Both during transcription: the twin is only needed when there is no usable briefing.
            var briefingTask = BriefingAsync(deviceId, ct);
            var stateTask = StateAsync(deviceId, ct);
            var transcript = await Step(t => stt.TranscribeAsync(wav, o.LanguageList, t), ct);
            timings.Add(("stt", watch.ElapsedMilliseconds));
            if (transcript is null)
            {
                log.LogInformation("Voice {DeviceId}: {AudioMs} ms of audio, nothing recognised ({SttMs} ms)", deviceId, AudioMs(wav.Length), timings[0].Ms);
                return Error(HttpStatusCode.UnprocessableEntity, "no_speech", "nothing was recognised");
            }

            watch.Restart();
            var briefing = await briefingTask;
            var now = time.GetUtcNow();
            var context = briefing is not null ? VoiceBriefing.ForQuestion(briefing, now, o.Zone()) : VoiceContext.Build(await stateTask, now, o.Zone());
            var grounding = briefing is not null ? "briefing" : "twin";
            var conversation = request.Headers[ConversationHeader].ToString();
            conversation = ConversationMemory.IsValidId(conversation) ? conversation : null;
            var history = conversation is null ? [] : conversations.History(deviceId, conversation);
            var answer = VoicePrompt.Spoken(await Step(t => model.AnswerAsync(VoicePrompt.Messages(context, transcript.Text, transcript.Language, history), t), ct));
            timings.Add(("answer", watch.ElapsedMilliseconds));
            if (answer.Length == 0)
            {
                throw new VoiceUpstreamException("the model answered nothing speakable");
            }

            if (conversation is not null)
            {
                // In this instance's memory only, for the next question of the same conversation; never stored or logged.
                conversations.Remember(deviceId, conversation, new ConversationTurn(transcript.Text, answer));
                request.HttpContext.Response.Headers[ConversationHeader] = conversation;
            }

            var (language, voice) = o.VoiceFor(transcript.Language);
            if (wantsText)
            {
                Log(deviceId, wav.Length, transcript, grounding, context.Length, answer.Length, 0, timings, history.Count);
                return new OkObjectResult(new TextReply(language, transcript.Text, answer));
            }

            watch.Restart();
            var maxBytes = (int)(o.MaxAnswerAudio.TotalSeconds * Wav.BytesPerSecond);
            var pcm = await Step(t => tts.SynthesizeAsync(answer, language, voice, maxBytes, t), ct);
            timings.Add(("tts", watch.ElapsedMilliseconds));
            if (pcm.Length < Wav.BytesPerSecond / 10)
            {
                throw new VoiceUpstreamException($"synthesis returned {pcm.Length} bytes");
            }

            Log(deviceId, wav.Length, transcript, grounding, context.Length, answer.Length, pcm.Length, timings, history.Count);
            var response = request.HttpContext.Response;
            response.Headers["X-Cube-Language"] = language;
            response.Headers["Server-Timing"] = string.Join(", ", timings.Select(t => string.Create(CultureInfo.InvariantCulture, $"{t.Step};dur={t.Ms}")));
            response.Headers.CacheControl = "no-store";
            return new FileContentResult(Wav.Write(pcm), "audio/wav");
        }
        catch (Exception e) when (e is VoiceUpstreamException or HttpRequestException or IOException or System.Text.Json.JsonException or Azure.RequestFailedException or Azure.Identity.AuthenticationFailedException
            || (e is OperationCanceledException && !ct.IsCancellationRequested))
        {
            // The exception text holds a step and a status code only, never audio or words.
            log.LogError("Voice {DeviceId} failed after {Steps}: {Error} {Message}", deviceId, string.Join(",", timings.Select(t => t.Step)), e.GetType().Name, e is VoiceUpstreamException ? e.Message : "upstream error");
            return Error(HttpStatusCode.BadGateway, "upstream", "the speech or answer service failed; try again");
        }
    }

    private void Log(string deviceId, int wavBytes, Transcript transcript, string grounding, int contextChars, int answerChars, int pcmBytes, List<(string Step, long Ms)> timings, int earlierTurns) =>
        log.LogInformation(
            "Voice {DeviceId}: {AudioMs} ms in ({Language}), {QuestionChars} chars question, {EarlierTurns} earlier turns, {ContextChars} chars context from the {Grounding}, {AnswerChars} chars answer, {AnswerMs} ms out; {Timings}",
            deviceId, AudioMs(wavBytes), transcript.Language, transcript.Text.Length, earlierTurns, contextChars, grounding, answerChars, AudioMs(pcmBytes), string.Join(" ", timings.Select(t => $"{t.Step}={t.Ms}ms")));

    /// <summary>
    /// The briefing the last refresh stored (ADR 0011), or null when there is none, it is older than
    /// <see cref="VoiceOptions.BriefingMaxAge"/>, it was built for an earlier pairing of the cube, or it cannot be
    /// read: the answer then comes from the twin as before.
    /// </summary>
    private async Task<string?> BriefingAsync(string deviceId, CancellationToken ct)
    {
        try
        {
            using var deadline = CancellationTokenSource.CreateLinkedTokenSource(ct);
            deadline.CancelAfter(options.Value.StepTimeout);
            if (await briefings.GetAsync(deviceId, deadline.Token) is not { } record)
            {
                return null;
            }

            var device = await devices.GetAsync(deviceId, deadline.Token);
            if (device is null || !record.IsFor(device))
            {
                log.LogInformation("Voice {DeviceId}: briefing belongs to an earlier pairing; answering from the twin", deviceId);
                return null;
            }

            var age = time.GetUtcNow() - record.BuiltAt;
            if (age > options.Value.BriefingMaxAge || record.Text.Length is 0 or > VoiceBriefing.MaxChars)
            {
                log.LogInformation("Voice {DeviceId}: briefing unusable ({AgeS} s old, {Chars} chars); answering from the twin", deviceId, (long)age.TotalSeconds, record.Text.Length);
                return null;
            }

            return record.Text;
        }
        catch (Exception e) when (!(e is OperationCanceledException && ct.IsCancellationRequested))
        {
            log.LogWarning("Voice {DeviceId}: briefing unreadable ({Error}); answering from the twin", deviceId, e.GetType().Name);
            return null;
        }
    }

    /// <summary>The twin, or null when it cannot be read: the answer then says the cube does not know.</summary>
    private async Task<Core.State.CubeState?> StateAsync(string deviceId, CancellationToken ct)
    {
        try
        {
            // Its own deadline, like every step: a slow IoT Hub means an answer without state, not a late one.
            using var deadline = CancellationTokenSource.CreateLinkedTokenSource(ct);
            deadline.CancelAfter(options.Value.StepTimeout);
            return await states.GetAsync(deviceId, deadline.Token);
        }
        catch (Exception e) when (!(e is OperationCanceledException && ct.IsCancellationRequested))
        {
            log.LogWarning("Voice {DeviceId}: twin unreadable ({Error}); answering without state", deviceId, e.GetType().Name);
            return null;
        }
    }

    private static long AudioMs(int bytes) => (long)bytes * 1000 / Wav.BytesPerSecond;

    /// <summary>One upstream call with its own deadline; running out of time is an upstream failure, not the cube going away.</summary>
    private async Task<T> Step<T>(Func<CancellationToken, Task<T>> call, CancellationToken ct)
    {
        using var deadline = CancellationTokenSource.CreateLinkedTokenSource(ct);
        deadline.CancelAfter(options.Value.StepTimeout);
        return await call(deadline.Token);
    }

    private static bool AcceptsJsonOnly(HttpRequest request)
    {
        string accept = request.Headers.Accept.ToString();
        return accept.Contains("application/json", StringComparison.OrdinalIgnoreCase) && !accept.Contains("audio/", StringComparison.OrdinalIgnoreCase);
    }

    /// <summary>The body, or null when it is longer than <paramref name="max"/> (a missing or wrong Content-Length does not get past this).</summary>
    public static async Task<byte[]?> ReadCappedAsync(Stream body, long max, CancellationToken ct)
    {
        using var copy = new MemoryStream();
        var buffer = new byte[16 * 1024];
        int n;
        while ((n = await body.ReadAsync(buffer, ct)) > 0)
        {
            if (copy.Length + n > max)
            {
                return null;
            }

            copy.Write(buffer, 0, n);
        }

        return copy.ToArray();
    }

    private static ObjectResult Error(HttpStatusCode status, string code, string message) => new(new { error = message, code }) { StatusCode = (int)status };
}
