using System.Text.Json;
using Cube.Functions.Functions;
using Microsoft.Extensions.Logging;
using Xunit;

namespace Cube.Functions.Tests;

public sealed class CubeLogsTests
{
    [Theory]
    [InlineData("W (12345) wifi: retrying", LogLevel.Warning, 12345L, "wifi", "retrying")]
    [InlineData("E (99) voice: question failed: answer status 502, trace 4bf92f3577b34da6a3ce929d0e0e4736", LogLevel.Error, 99L, "voice", "question failed: answer status 502, trace 4bf92f3577b34da6a3ce929d0e0e4736")]
    [InlineData("W (12:01:02.345) cube: system clock as log time", LogLevel.Warning, null, "cube", "system clock as log time")]
    public void Parses_an_esp_idf_line(string text, LogLevel level, long? uptime, string tag, string message)
    {
        var line = CubeLogs.Parse(text);

        Assert.Equal(new CubeLogs.Line(level, uptime, tag, message), line);
    }

    [Fact]
    public void A_line_in_another_format_is_kept_whole_as_a_warning()
    {
        var line = CubeLogs.Parse("Guru Meditation Error: Core 1 panic'ed");

        Assert.Equal(new CubeLogs.Line(LogLevel.Warning, null, "cube", "Guru Meditation Error: Core 1 panic'ed"), line);
    }

    [Fact]
    public void A_line_is_placed_by_its_boot_time_before_the_send()
    {
        var sentAt = DateTimeOffset.Parse("2026-11-25T10:00:00Z");

        Assert.Equal(sentAt.AddSeconds(-90), CubeLogs.LoggedAt(CubeLogs.Parse("W (10000) a: b"), sentAt, 100_000));
        // A line from before a restart (its boot time is after the send's) cannot be placed.
        Assert.Null(CubeLogs.LoggedAt(CubeLogs.Parse("W (200000) a: b"), sentAt, 100_000));
        Assert.Null(CubeLogs.LoggedAt(CubeLogs.Parse("W (12:01:02.345) a: b"), sentAt, 100_000));
    }

    [Fact]
    public void Each_line_becomes_a_record_with_the_device_id()
    {
        var log = new CapturingLogger();
        using var doc = JsonDocument.Parse("""
            {"type":"log","at":"2026-11-25T10:00:00Z","uptimeMs":100000,"version":"v0.27.0",
             "lines":["W (10000) wifi: retrying","E (99000) voice: question failed",""],"dropped":3}
            """);

        CubeLogs.Write(log, "cube-1", doc.RootElement);

        Assert.Equal(3, log.Records.Count);
        var (level, state) = log.Records[0];
        Assert.Equal(LogLevel.Warning, level);
        Assert.Equal("cube-1", state["device.id"]);
        Assert.Equal("wifi", state["cube.tag"]);
        Assert.Equal("retrying", state["cube.message"]);
        Assert.Equal("2026-11-25T09:58:30.0000000+00:00", state["cube.logged_at"]);
        Assert.Equal("v0.27.0", state["cube.version"]);
        Assert.Equal(LogLevel.Error, log.Records[1].Level);
        Assert.Equal(3, log.Records[2].State["cube.dropped"]);
    }

    private sealed class CapturingLogger : ILogger
    {
        public List<(LogLevel Level, Dictionary<string, object?> State)> Records { get; } = [];

        public IDisposable? BeginScope<TState>(TState state) where TState : notnull => null;

        public bool IsEnabled(LogLevel logLevel) => true;

        public void Log<TState>(LogLevel logLevel, EventId eventId, TState state, Exception? exception, Func<TState, Exception?, string> formatter) =>
            Records.Add((logLevel, ((IEnumerable<KeyValuePair<string, object?>>)state!).ToDictionary(p => p.Key, p => p.Value)));
    }
}
