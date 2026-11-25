using System.Globalization;
using System.Text.Json;
using System.Text.RegularExpressions;
using Microsoft.Extensions.Logging;

namespace Cube.Functions.Functions;

/// <summary>
/// The cube's warnings and errors (the <c>log</c> device-to-cloud event, ADR 0025), written as log records
/// of the category <see cref="Category"/>, which the telemetry export sends to Dynatrace with the device id.
/// </summary>
public static partial class CubeLogs
{
    public const string Category = "Cube.Device";

    /// <summary>One ESP-IDF line: level, milliseconds since boot (null for another timestamp format), tag, text.</summary>
    public sealed record Line(LogLevel Level, long? UptimeMs, string Tag, string Text);

    // "W (12345) wifi: text" or "E (...) tag: text"; the timestamp is boot milliseconds unless the firmware
    // is built with the system clock as log time.
    [GeneratedRegex(@"^(?<level>[WE]) \((?<time>[^)]*)\) (?<tag>[^:]+): ?(?<text>.*)$", RegexOptions.Singleline | RegexOptions.CultureInvariant)]
    private static partial Regex LinePattern();

    public static Line Parse(string line)
    {
        var m = LinePattern().Match(line);
        if (!m.Success)
        {
            return new Line(LogLevel.Warning, null, "cube", line);
        }

        var level = m.Groups["level"].Value == "E" ? LogLevel.Error : LogLevel.Warning;
        long? uptime = long.TryParse(m.Groups["time"].Value, NumberStyles.None, CultureInfo.InvariantCulture, out var ms) ? ms : null;
        return new Line(level, uptime, m.Groups["tag"].Value.Trim(), m.Groups["text"].Value);
    }

    /// <summary>
    /// When the cube logged a line: the event's <c>at</c> minus the time between the line and the send.
    /// Null when the line has no boot time or it does not fit the event.
    /// </summary>
    public static DateTimeOffset? LoggedAt(Line line, DateTimeOffset sentAt, long sentUptimeMs) =>
        line.UptimeMs is { } ms && ms <= sentUptimeMs ? sentAt.AddMilliseconds(ms - sentUptimeMs) : null;

    // The placeholders are the attribute names of the exported records, so they follow OpenTelemetry
    // (device.id), not .NET's PascalCase.
#pragma warning disable CA1727
    public static void Write(ILogger log, string deviceId, JsonElement root)
    {
        var sentAt = root.TryGetProperty("at", out var at) && at.TryGetDateTimeOffset(out var a) ? a : DateTimeOffset.UtcNow;
        var sentUptime = root.TryGetProperty("uptimeMs", out var u) && u.TryGetInt64(out var up) ? up : 0;
        var version = root.TryGetProperty("version", out var v) ? v.GetString() : null;
        if (root.TryGetProperty("lines", out var lines) && lines.ValueKind == JsonValueKind.Array)
        {
            foreach (var item in lines.EnumerateArray())
            {
                if (item.GetString() is not { Length: > 0 } text)
                {
                    continue;
                }

                var line = Parse(text);
                var loggedAt = LoggedAt(line, sentAt, sentUptime);
                log.Log(line.Level, "{device.id} {cube.tag}: {cube.message}; logged {cube.logged_at}, firmware {cube.version}",
                    deviceId, line.Tag, line.Text, loggedAt?.ToString("O", CultureInfo.InvariantCulture) ?? "unknown", version ?? "unknown");
            }
        }

        if (root.TryGetProperty("dropped", out var d) && d.TryGetInt32(out var dropped) && dropped > 0)
        {
            log.LogWarning("{device.id} left out {cube.dropped} log lines: the event reached its 2 KB limit", deviceId, dropped);
        }
    }
#pragma warning restore CA1727
}
