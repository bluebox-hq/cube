using System.Collections;
using System.Reflection;
using System.Text.Json.Nodes;
using Cube.Core.State;
using Cube.Core.Voice;
using Cube.Functions.Infrastructure;
using Cube.Functions.Pairing;
using Cube.Functions.Voice;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.Mvc;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.Extensions.Options;
using Xunit;

namespace Cube.Functions.Tests;

public sealed class WavTests
{
    private static readonly TimeSpan Min = TimeSpan.FromMilliseconds(300);
    private static readonly TimeSpan Max = TimeSpan.FromSeconds(16);

    internal static byte[] Seconds(double seconds) => Wav.Write(new byte[(int)(seconds * Wav.BytesPerSecond)]);

    [Fact]
    public void Written_wav_parses_back()
    {
        var wav = Seconds(2);

        Assert.Equal(Wav.Problem.None, Wav.Parse(wav, Min, Max, out var samples));
        Assert.Equal(Wav.HeaderBytes, samples.Start.Value);
        Assert.Equal(2 * Wav.BytesPerSecond, samples.End.Value - samples.Start.Value);
        Assert.Equal(Wav.HeaderBytes + (2 * Wav.BytesPerSecond), wav.Length);
    }

    [Fact]
    public void Extra_chunks_are_skipped_and_an_unpatched_data_size_means_to_the_end()
    {
        var wav = Seconds(1);
        var list = "LIST\u0004\0\0\0abcd"u8.ToArray();
        var withList = wav[..36].Concat(list).Concat(wav[36..]).ToArray();
        BitConverter.GetBytes(uint.MaxValue).CopyTo(withList, 36 + list.Length + 4);

        Assert.Equal(Wav.Problem.None, Wav.Parse(withList, Min, Max, out var samples));
        Assert.Equal(Wav.BytesPerSecond, samples.End.Value - samples.Start.Value);
    }

    [Theory]
    [InlineData(22050, 1, 16)]
    [InlineData(16000, 2, 16)]
    [InlineData(16000, 1, 8)]
    public void Other_formats_are_refused(int rate, short channels, short bits)
    {
        var wav = Seconds(1);
        BitConverter.GetBytes(channels).CopyTo(wav, 22);
        BitConverter.GetBytes(rate).CopyTo(wav, 24);
        BitConverter.GetBytes(bits).CopyTo(wav, 34);

        Assert.Equal(Wav.Problem.WrongFormat, Wav.Parse(wav, Min, Max, out _));
    }

    [Fact]
    public void A_chunk_larger_than_the_body_is_refused_without_overflow()
    {
        var wav = "RIFF\0\0\0\0WAVEJUNK"u8.ToArray().Concat(BitConverter.GetBytes(int.MaxValue - 20)).ToArray();
        var huge = "RIFF\0\0\0\0WAVEJUNK"u8.ToArray().Concat(BitConverter.GetBytes(uint.MaxValue)).ToArray();

        Assert.Equal(Wav.Problem.NotWav, Wav.Parse(wav, Min, Max, out _));
        Assert.Equal(Wav.Problem.NotWav, Wav.Parse(huge, Min, Max, out _));
    }

    [Fact]
    public void Lengths_are_checked()
    {
        Assert.Equal(Wav.Problem.TooShort, Wav.Parse(Seconds(0.1), Min, Max, out _));
        Assert.Equal(Wav.Problem.TooLong, Wav.Parse(Seconds(17), Min, Max, out _));
        Assert.Equal(Wav.Problem.NotWav, Wav.Parse("hello, this is not a wav file"u8, Min, Max, out _));
        Assert.Equal(Wav.Problem.NotWav, Wav.Parse(Seconds(1).AsSpan(0, 30), Min, Max, out _));
    }
}

public sealed class VoiceFunctionTests
{
    private const string DeviceId = "cube-a1b2c3d4e5f6";
    private static readonly string Key = Convert.ToBase64String(Enumerable.Range(1, 32).Select(i => (byte)i).ToArray());

    [Fact]
    public async Task Without_a_key_is_401()
    {
        var fake = new Fakes();

        var result = await fake.Function().Ask(Request(key: null), DeviceId, TestContext.Current.CancellationToken);

        Assert.Equal(401, Status(result));
        Assert.Equal(0, fake.Stt.Calls);
    }

    [Fact]
    public async Task Another_cubes_key_is_403()
    {
        var fake = new Fakes();

        var result = await fake.Function().Ask(Request(key: Convert.ToBase64String(new byte[32])), DeviceId, TestContext.Current.CancellationToken);

        Assert.Equal(403, Status(result));
        Assert.Equal(0, fake.Stt.Calls);
    }

    [Fact]
    public async Task Bad_device_id_is_400()
    {
        var result = await new Fakes().Function().Ask(Request(), "../../etc", TestContext.Current.CancellationToken);

        Assert.Equal(400, Status(result));
    }

    [Fact]
    public async Task Not_configured_is_503_with_a_code()
    {
        var fake = new Fakes { Options = new VoiceOptions() };

        var result = await fake.Function().Ask(Request(), DeviceId, TestContext.Current.CancellationToken);

        Assert.Equal(503, Status(result));
        Assert.Equal("not_configured", Code(result));
    }

    [Fact]
    public async Task Wrong_content_type_is_415()
    {
        var result = await new Fakes().Function().Ask(Request(contentType: "application/octet-stream"), DeviceId, TestContext.Current.CancellationToken);

        Assert.Equal(415, Status(result));
    }

    [Fact]
    public async Task Too_large_is_413_by_header_and_by_body()
    {
        var fake = new Fakes();
        var big = WavTests.Seconds(20);

        var byHeader = await fake.Function().Ask(Request(big), DeviceId, TestContext.Current.CancellationToken);
        var byBody = await fake.Function().Ask(Request(big, contentLength: null), DeviceId, TestContext.Current.CancellationToken);

        Assert.Equal(413, Status(byHeader));
        Assert.Equal(413, Status(byBody));
        Assert.Equal(0, fake.Stt.Calls);
    }

    [Fact]
    public async Task Not_a_wav_is_400()
    {
        var result = await new Fakes().Function().Ask(Request("RIFF....WAVEjunk"u8.ToArray()), DeviceId, TestContext.Current.CancellationToken);

        Assert.Equal(400, Status(result));
        Assert.Equal("bad_audio", Code(result));
    }

    [Fact]
    public async Task Nothing_recognised_is_422_no_speech()
    {
        var fake = new Fakes();
        fake.Stt.Result = null;

        var result = await fake.Function().Ask(Request(), DeviceId, TestContext.Current.CancellationToken);

        Assert.Equal(422, Status(result));
        Assert.Equal("no_speech", Code(result));
        Assert.Equal(0, fake.Model.Calls);
    }

    [Fact]
    public async Task Answers_with_a_wav_in_the_recognised_language_and_voice()
    {
        var fake = new Fakes();
        var request = Request();

        var result = await fake.Function().Ask(request, DeviceId, TestContext.Current.CancellationToken);

        var file = Assert.IsType<FileContentResult>(result);
        Assert.Equal("audio/wav", file.ContentType);
        Assert.Equal(Wav.Problem.None, Wav.Parse(file.FileContents, TimeSpan.Zero, TimeSpan.FromSeconds(60), out _));
        Assert.Equal("pl-PL", request.HttpContext.Response.Headers["X-Cube-Language"].ToString());
        Assert.Contains("stt;dur=", request.HttpContext.Response.Headers["Server-Timing"].ToString(), StringComparison.Ordinal);
        Assert.Equal(("pl-PL", "pl-PL-AgnieszkaNeural"), (fake.Tts.Language, fake.Tts.Voice));
        Assert.Equal("Dwa PR-y czekają na review.", fake.Tts.Text);
    }

    [Fact]
    public async Task Model_sees_the_twin_state_and_the_question()
    {
        var fake = new Fakes();

        await fake.Function().Ask(Request(), DeviceId, TestContext.Current.CancellationToken);

        var user = fake.Model.Messages![1].Content;
        Assert.Contains("<cube-state>", user, StringComparison.Ordinal);
        Assert.Contains("Open pull requests on the cube: 1.", user, StringComparison.Ordinal);
        Assert.Contains("Ile mam PR-ów?", user, StringComparison.Ordinal);
        Assert.DoesNotContain("deadbeef", user, StringComparison.Ordinal);
    }

    private const string BriefingText = "Facts as of 2026-11-09 03:59; every age below is relative to that time.\nBluebox reports of the open investigations, newest first:\n- \"Checkout errors\" on checkout-service: being investigated.\n  Root cause: a bad config rollout.\n";

    [Fact]
    public async Task A_fresh_briefing_for_the_current_pairing_grounds_the_answer()
    {
        var fake = new Fakes();
        fake.Briefings.Record = BriefingRecord.For(fake.Device, BriefingText, fake.Time.GetUtcNow().AddMinutes(-1));

        await fake.Function().Ask(Request(), DeviceId, TestContext.Current.CancellationToken);

        var user = fake.Model.Messages![1].Content;
        Assert.StartsWith("<cube-state>\nNow: 2026-11-09 04:00", user, StringComparison.Ordinal);
        Assert.Contains("Root cause: a bad config rollout.", user, StringComparison.Ordinal);
        Assert.DoesNotContain("Open pull requests on the cube", user, StringComparison.Ordinal);
    }

    [Fact]
    public async Task Without_a_briefing_the_answer_comes_from_the_twin()
    {
        var fake = new Fakes();

        await fake.Function().Ask(Request(), DeviceId, TestContext.Current.CancellationToken);

        Assert.Contains("Open pull requests on the cube: 1.", fake.Model.Messages![1].Content, StringComparison.Ordinal);
    }

    public static TheoryData<string> UnusableBriefings => ["stale", "other-owner", "other-installation", "too-long", "empty", "unreadable"];

    [Theory]
    [MemberData(nameof(UnusableBriefings))]
    public async Task An_unusable_briefing_falls_back_to_the_twin(string why)
    {
        var fake = new Fakes();
        var now = fake.Time.GetUtcNow();
        var record = BriefingRecord.For(fake.Device, BriefingText, now.AddMinutes(-1));
        switch (why)
        {
            case "stale":
                record.BuiltAt = now - fake.Options.BriefingMaxAge - TimeSpan.FromSeconds(1);
                break;
            case "other-owner":
                record.OwnerId = "previous-owner";
                break;
            case "other-installation":
                record.GitHubInstallationId = 7;
                break;
            case "too-long":
                record.Text = new string('x', VoiceBriefing.MaxChars + 1);
                break;
            case "empty":
                record.Text = string.Empty;
                break;
            default:
                fake.Briefings.Fail = true;
                break;
        }

        fake.Briefings.Record = record;

        var result = await fake.Function().Ask(Request(), DeviceId, TestContext.Current.CancellationToken);

        Assert.IsType<FileContentResult>(result);
        var user = fake.Model.Messages![1].Content;
        Assert.Contains("Open pull requests on the cube: 1.", user, StringComparison.Ordinal);
        Assert.DoesNotContain("bad config rollout", user, StringComparison.Ordinal);
    }

    [Fact]
    public async Task A_briefing_and_an_unreadable_twin_still_answer_from_the_briefing()
    {
        var fake = new Fakes();
        fake.States.Fail = true;
        fake.Briefings.Record = BriefingRecord.For(fake.Device, BriefingText, fake.Time.GetUtcNow());

        var result = await fake.Function().Ask(Request(), DeviceId, TestContext.Current.CancellationToken);

        Assert.IsType<FileContentResult>(result);
        Assert.Contains("bad config rollout", fake.Model.Messages![1].Content, StringComparison.Ordinal);
    }

    [Fact]
    public void Answer_audio_is_capped_at_60_seconds() =>
        Assert.Equal(TimeSpan.FromSeconds(60), new VoiceOptions().MaxAnswerAudio);

    [Fact]
    public async Task Json_variant_returns_text_without_synthesis()
    {
        var fake = new Fakes();

        var result = await fake.Function().Ask(Request(accept: "application/json"), DeviceId, TestContext.Current.CancellationToken);

        var reply = Assert.IsType<VoiceFunction.TextReply>(Assert.IsType<OkObjectResult>(result).Value);
        Assert.Equal("Ile mam PR-ów?", reply.Transcript);
        Assert.Equal("Dwa PR-y czekają na review.", reply.Answer);
        Assert.Equal(0, fake.Tts.Calls);
    }

    [Fact]
    public void Text_reply_matches_the_contract_example()
    {
        var json = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "contracts", "voice", "text-reply.json"));
        var web = new System.Text.Json.JsonSerializerOptions(System.Text.Json.JsonSerializerDefaults.Web);

        var reply = System.Text.Json.JsonSerializer.Deserialize<VoiceFunction.TextReply>(json, web)!;

        Assert.Equal("pl-PL", reply.Language);
        Assert.Equal(JsonNode.Parse(json)!.ToJsonString(), JsonNode.Parse(System.Text.Json.JsonSerializer.Serialize(reply, web))!.ToJsonString());
    }

    [Fact]
    public async Task Upstream_failure_is_502()
    {
        var fake = new Fakes();
        fake.Model.Fail = true;

        var result = await fake.Function().Ask(Request(), DeviceId, TestContext.Current.CancellationToken);

        Assert.Equal(502, Status(result));
        Assert.Equal("upstream", Code(result));
    }

    [Fact]
    public async Task Malformed_json_from_a_service_is_502()
    {
        var fake = new Fakes();
        fake.Model.Throw = new System.Text.Json.JsonException("truncated");

        var result = await fake.Function().Ask(Request(), DeviceId, TestContext.Current.CancellationToken);

        Assert.Equal(502, Status(result));
        Assert.Equal("upstream", Code(result));
    }

    [Fact]
    public async Task A_slow_twin_read_is_given_up_and_the_answer_comes_without_state()
    {
        var fake = new Fakes { Options = Configured() };
        fake.Options.StepTimeout = TimeSpan.FromMilliseconds(200);
        fake.States.Hang = true;

        var result = await fake.Function().Ask(Request(), DeviceId, TestContext.Current.CancellationToken);

        Assert.IsType<FileContentResult>(result);
        Assert.Contains("no state yet", fake.Model.Messages![1].Content, StringComparison.Ordinal);
    }

    [Fact]
    public async Task An_unspeakable_answer_is_502()
    {
        var fake = new Fakes();
        fake.Model.Answer = "**";

        var result = await fake.Function().Ask(Request(), DeviceId, TestContext.Current.CancellationToken);

        Assert.Equal(502, Status(result));
    }

    [Fact]
    public async Task A_cube_over_its_hourly_cap_gets_429()
    {
        var fake = new Fakes { Options = Configured(perHour: 2) };
        var function = fake.Function();
        var ct = TestContext.Current.CancellationToken;

        Assert.IsType<FileContentResult>(await function.Ask(Request(), DeviceId, ct));
        Assert.IsType<FileContentResult>(await function.Ask(Request(), DeviceId, ct));
        var third = await function.Ask(Request(), DeviceId, ct);
        fake.Time.Advance(TimeSpan.FromHours(1));
        var later = await function.Ask(Request(), DeviceId, ct);

        Assert.Equal(429, Status(third));
        Assert.Equal("busy", Code(third));
        Assert.IsType<FileContentResult>(later);
    }

    [Fact]
    public void One_question_at_a_time_per_cube()
    {
        var limiter = new VoiceLimiter(new ManualTime());

        using var first = limiter.TryEnter(DeviceId, 10);
        Assert.NotNull(first);
        Assert.Null(limiter.TryEnter(DeviceId, 10));
        Assert.NotNull(limiter.TryEnter("cube-000000000001", 10));
        first!.Dispose();
        Assert.NotNull(limiter.TryEnter(DeviceId, 10));
    }

    [Fact]
    public async Task Unreadable_twin_still_answers_without_state()
    {
        var fake = new Fakes();
        fake.States.Fail = true;

        var result = await fake.Function().Ask(Request(), DeviceId, TestContext.Current.CancellationToken);

        Assert.IsType<FileContentResult>(result);
        Assert.Contains("no state yet", fake.Model.Messages![1].Content, StringComparison.Ordinal);
    }

    [Fact]
    public async Task A_follow_up_in_the_same_conversation_sees_the_earlier_turn()
    {
        var fake = new Fakes();
        var function = fake.Function();
        var ct = TestContext.Current.CancellationToken;

        var first = Request(conversation: "a1b2c3d4e5f60718");
        await function.Ask(first, DeviceId, ct);
        fake.Stt.Result = new Transcript("A ten drugi?", "pl-PL");
        await function.Ask(Request(conversation: "a1b2c3d4e5f60718"), DeviceId, ct);

        var messages = fake.Model.Messages!;
        Assert.Equal(["system", "user", "assistant", "user"], messages.Select(m => m.Role));
        Assert.Contains("Ile mam PR-ów?", messages[1].Content, StringComparison.Ordinal);
        Assert.Equal("Dwa PR-y czekają na review.", messages[2].Content);
        Assert.Contains("A ten drugi?", messages[3].Content, StringComparison.Ordinal);
        Assert.Contains("<cube-state>", messages[3].Content, StringComparison.Ordinal);
        Assert.DoesNotContain("<cube-state>", messages[1].Content, StringComparison.Ordinal);
        Assert.Equal("a1b2c3d4e5f60718", first.HttpContext.Response.Headers[VoiceFunction.ConversationHeader].ToString());
    }

    [Fact]
    public async Task Without_a_conversation_or_with_an_invalid_one_each_question_stands_alone()
    {
        var fake = new Fakes();
        var function = fake.Function();
        var ct = TestContext.Current.CancellationToken;

        await function.Ask(Request(), DeviceId, ct);
        await function.Ask(Request(conversation: "bad id!"), DeviceId, ct);
        await function.Ask(Request(conversation: "bad id!"), DeviceId, ct);

        Assert.Equal(2, fake.Model.Messages!.Count);
    }

    [Fact]
    public async Task Conversations_are_per_cube_and_forgotten_after_three_idle_minutes()
    {
        var fake = new Fakes();
        var function = fake.Function();
        var ct = TestContext.Current.CancellationToken;

        await function.Ask(Request(conversation: "conv-0001"), DeviceId, ct);
        fake.Time.Advance(ConversationMemory.IdleTimeout);
        await function.Ask(Request(conversation: "conv-0001"), DeviceId, ct);

        Assert.Equal(2, fake.Model.Messages!.Count);
    }

    [Fact]
    public void Memory_keeps_the_last_turns_and_separates_cubes()
    {
        var memory = new ConversationMemory(new ManualTime());
        for (var i = 0; i < ConversationMemory.MaxTurns + 2; i++)
        {
            memory.Remember(DeviceId, "conv-0001", new ConversationTurn($"q{i}", $"a{i}"));
        }

        var history = memory.History(DeviceId, "conv-0001");
        Assert.Equal(ConversationMemory.MaxTurns, history.Count);
        Assert.Equal("q2", history[0].Question);
        Assert.Empty(memory.History("cube-000000000001", "conv-0001"));
    }

    [Fact]
    public void Memory_expires_without_another_cache_access()
    {
        var time = new ManualTime();
        using var memory = new ConversationMemory(time);
        memory.Remember(DeviceId, "conv-0001", new ConversationTurn("question", "answer"));

        time.Advance(ConversationMemory.IdleTimeout);

        var entries = (IDictionary)typeof(ConversationMemory)
            .GetField("entries", BindingFlags.Instance | BindingFlags.NonPublic)!
            .GetValue(memory)!;
        Assert.Empty(entries);
    }

    internal static VoiceOptions Configured(int perHour = 60) => new()
    {
        SpeechEndpoint = new Uri("https://bbcube-ai.cognitiveservices.azure.com/"),
        OpenAiEndpoint = new Uri("https://bbcube-ai.openai.azure.com/"),
        SpeechResourceId = "/subscriptions/0/resourceGroups/rg/providers/Microsoft.CognitiveServices/accounts/bbcube-ai",
        SpeechRegion = "northeurope",
        ChatDeployment = "answers",
        RequestsPerHour = perHour,
    };

    private static HttpRequest Request(byte[]? body = null, string? key = "", string contentType = "audio/wav", string? accept = null, long? contentLength = -1, string? conversation = null)
    {
        body ??= WavTests.Seconds(2);
        var context = new DefaultHttpContext();
        context.Request.Method = "POST";
        context.Request.ContentType = contentType;
        context.Request.Body = new MemoryStream(body);
        context.Request.ContentLength = contentLength == -1 ? body.Length : contentLength;
        context.Response.Body = new MemoryStream();
        if (accept is not null)
        {
            context.Request.Headers.Accept = accept;
        }

        if (conversation is not null)
        {
            context.Request.Headers[VoiceFunction.ConversationHeader] = conversation;
        }

        var header = key == string.Empty ? Key : key;
        if (header is not null)
        {
            context.Request.Headers[DeviceKeyAuth.KeyHeader] = header;
        }

        return context.Request;
    }

    private static int? Status(IActionResult result) => result switch
    {
        ObjectResult o => o.StatusCode,
        StatusCodeResult s => s.StatusCode,
        _ => null,
    };

    private static string? Code(IActionResult result) =>
        result is ObjectResult { Value: { } value } ? value.GetType().GetProperty("code")?.GetValue(value) as string : null;

    private sealed class Fakes
    {
        public VoiceOptions Options { get; init; } = Configured();

        public FakeStt Stt { get; } = new();

        public FakeModel Model { get; } = new();

        public FakeTts Tts { get; } = new();

        public FakeStates States { get; } = new();

        public FakeBriefings Briefings { get; } = new();

        public ManualTime Time { get; } = new();

        public DeviceRecord Device { get; } = new() { RowKey = DeviceId, KeyHash = DeviceHello.Hash(Key), HubRegistered = true, OwnerId = "owner", GitHubInstallationId = 42, BlueboxWorkspaceId = "ws-1" };

        private VoiceLimiter? limiter;

        private ConversationMemory? conversations;

        public VoiceFunction Function()
        {
            limiter ??= new VoiceLimiter(Time);
            conversations ??= new ConversationMemory(Time);
            return new VoiceFunction(new FakeDevices(Device), States, Briefings, Stt, Model, Tts, limiter, conversations, Time, Microsoft.Extensions.Options.Options.Create(Options), NullLogger<VoiceFunction>.Instance);
        }
    }

    private sealed class FakeBriefings : IBriefingReader
    {
        public BriefingRecord? Record { get; set; }

        public bool Fail { get; set; }

        public Task<BriefingRecord?> GetAsync(string deviceId, CancellationToken ct) =>
            Fail ? throw new Azure.RequestFailedException(500, "table") : Task.FromResult(Record?.RowKey == deviceId ? Record : null);
    }

    private sealed class FakeDevices(DeviceRecord device) : IDeviceRecords
    {
        public Task<DeviceRecord?> GetAsync(string deviceId, CancellationToken ct) => Task.FromResult(deviceId == device.DeviceId ? device : null);
    }

    private sealed class FakeStates : ICubeStateReader
    {
        public bool Fail { get; set; }

        public bool Hang { get; set; }

        public async Task<CubeState?> GetAsync(string deviceId, CancellationToken ct)
        {
            if (Fail)
            {
                throw new InvalidOperationException("twin");
            }

            if (Hang)
            {
                await Task.Delay(Timeout.Infinite, ct);
            }

            var state = new CubeState
            {
                UpdatedAt = new DateTimeOffset(2026, 11, 10, 8, 59, 0, TimeSpan.Zero),
                Mode = CubeMode.Normal,
                Leds = new Leds(new Led(LedColor.Blue, LedPattern.Solid), new Led(LedColor.Blue, LedPattern.Solid), new Led(LedColor.Blue, LedPattern.Solid), new Led(LedColor.Blue, LedPattern.Solid)),
                Sources = new Core.State.Sources(new SourceStatus(SourceStatusKind.Ok), new SourceStatus(SourceStatusKind.Ok), new SourceStatus(SourceStatusKind.NotConnected)),
                Pickup = new Pickup(0.5, 1, 2, 0),
                Investigations = Section.Unavailable<Investigations>(UnavailableReason.SourceError),
                Findings = Section.Unavailable<Findings>(UnavailableReason.DynatraceNotConnected),
                Routines = Section.Unavailable<Routines>(UnavailableReason.NotSupportedBySource),
                Environment = new Core.State.Environment(Section.Unavailable<Attention>(UnavailableReason.DynatraceNotConnected), Section.Unavailable<Traffic>(UnavailableReason.DynatraceNotConnected), Section.Unavailable<Telemetry>(UnavailableReason.DynatraceNotConnected)),
                History = new History(1, 1, 1, 1, [], []),
                GitHub = new Core.State.GitHub([new PullRequest("example/app", 7, "Add retries", PullRequestStatus.Review, "deadbeef", new DateTimeOffset(2026, 11, 10, 8, 0, 0, TimeSpan.Zero))], []),
            };
            return state;
        }
    }

    private sealed class FakeStt : ISpeechToText
    {
        public Transcript? Result { get; set; } = new("Ile mam PR-ów?", "pl-PL");

        public int Calls { get; private set; }

        public Task<Transcript?> TranscribeAsync(ReadOnlyMemory<byte> wav, IReadOnlyList<string> languages, CancellationToken ct)
        {
            Calls++;
            Assert.Equal(["pl-PL", "en-US"], languages);
            return Task.FromResult(Result);
        }
    }

    private sealed class FakeModel : IAnswerModel
    {
        public string Answer { get; set; } = "**Dwa** PR-y czekają na review.";

        public bool Fail { get; set; }

        public Exception? Throw { get; set; }

        public int Calls { get; private set; }

        public IReadOnlyList<ChatMessage>? Messages { get; private set; }

        public Task<string> AnswerAsync(IReadOnlyList<ChatMessage> messages, CancellationToken ct)
        {
            Calls++;
            Messages = messages;
            if (Throw is not null)
            {
                throw Throw;
            }

            return Fail ? throw new VoiceUpstreamException("answer answered HTTP 500") : Task.FromResult(Answer);
        }
    }

    private sealed class FakeTts : ITextToSpeech
    {
        public int Calls { get; private set; }

        public string? Text { get; private set; }

        public string? Language { get; private set; }

        public string? Voice { get; private set; }

        public Task<byte[]> SynthesizeAsync(string text, string language, string voice, int maxBytes, CancellationToken ct)
        {
            Calls++;
            (Text, Language, Voice) = (text, language, voice);
            return Task.FromResult(new byte[Math.Min(maxBytes, Wav.BytesPerSecond)]);
        }
    }
}

public sealed class AzureVoiceClientTests
{
    [Fact]
    public void Transcript_takes_the_language_of_the_longest_phrase()
    {
        var body = JsonNode.Parse("""
            {"combinedPhrases":[{"text":"Hej, ile mam otwartych PR-ów?"}],
            "phrases":[{"text":"Hej,","locale":"en-US"},{"text":"ile mam otwartych PR-ów?","locale":"pl-PL"}]}
            """)!.AsObject();

        var transcript = AzureVoiceClient.ReadTranscript(body, ["pl-PL", "en-US"]);

        Assert.Equal(new Transcript("Hej, ile mam otwartych PR-ów?", "pl-PL"), transcript);
    }

    [Fact]
    public void Empty_transcript_is_null_and_unknown_language_falls_back()
    {
        Assert.Null(AzureVoiceClient.ReadTranscript(JsonNode.Parse("""{"combinedPhrases":[{"text":"  "}],"phrases":[]}""")!.AsObject(), ["pl-PL"]));
        var other = AzureVoiceClient.ReadTranscript(JsonNode.Parse("""{"combinedPhrases":[{"text":"Hola"}],"phrases":[{"text":"Hola","locale":"es-ES"}]}""")!.AsObject(), ["pl-PL", "en-US"]);
        Assert.Equal("pl-PL", other!.Language);
    }

    [Fact]
    public void Ssml_escapes_the_answer()
    {
        var ssml = AzureVoiceClient.Ssml("A < B & <voice name='x'>", "en-US", "en-US-AvaMultilingualNeural");

        Assert.Contains("A &lt; B &amp; &lt;voice name=&apos;x&apos;&gt;", ssml, StringComparison.Ordinal);
        Assert.Single(System.Text.RegularExpressions.Regex.Matches(ssml, "<voice "));
    }

    [Fact]
    public void Chat_body_uses_the_deployment_a_token_cap_and_the_reasoning_effort()
    {
        var options = VoiceFunctionTests.Configured();

        var body = AzureVoiceClient.ChatBody(options, VoicePrompt.Messages("c\n", "q", "en-US"));
        options.ReasoningEffort = string.Empty;
        var without = AzureVoiceClient.ChatBody(options, VoicePrompt.Messages("c\n", "q", "en-US"));

        Assert.Equal("answers", body["model"]!.GetValue<string>());
        Assert.Equal(400, body["max_completion_tokens"]!.GetValue<int>());
        Assert.Equal("none", body["reasoning_effort"]!.GetValue<string>());
        Assert.Equal(2, body["messages"]!.AsArray().Count);
        Assert.False(without.ContainsKey("reasoning_effort"));
    }

    [Theory]
    [InlineData("pl-PL", "pl-PL", "pl-PL-AgnieszkaNeural")]
    [InlineData("en-us", "en-US", "en-US-AvaMultilingualNeural")]
    [InlineData("de-DE", "pl-PL", "pl-PL-AgnieszkaNeural")]
    [InlineData(null, "pl-PL", "pl-PL-AgnieszkaNeural")]
    public void Voice_per_language_with_the_first_language_as_fallback(string? language, string expectedLanguage, string voice) =>
        Assert.Equal((expectedLanguage, voice), new VoiceOptions().VoiceFor(language));

    [Fact]
    public void Unknown_time_zone_falls_back_to_utc() =>
        Assert.Equal(TimeZoneInfo.Utc, new VoiceOptions { TimeZone = "Mars/Olympus" }.Zone());
}
