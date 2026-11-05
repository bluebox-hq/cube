using System.Text.Json.Serialization;

namespace Cube.Core.State;

/// <summary>Why a section of the twin has no data. Mirrors contracts/cube-state.schema.json.</summary>
[JsonConverter(typeof(JsonStringEnumConverter<UnavailableReason>))]
public enum UnavailableReason
{
    [JsonStringEnumMemberName("not_supported_by_source")] NotSupportedBySource,
    [JsonStringEnumMemberName("dynatrace_not_connected")] DynatraceNotConnected,
    [JsonStringEnumMemberName("source_error")] SourceError,
}

/// <summary>
/// A twin section is either <c>ok</c> with data or <c>unavailable</c> with a reason.
/// Serialised as the two shapes the schema defines; never as a null.
/// </summary>
public abstract record Section<T>
    where T : class
{
    private Section()
    {
    }

    public sealed record Available(T Value) : Section<T>;

    public sealed record NotAvailable(UnavailableReason Reason, DateTimeOffset? AsOf) : Section<T>;
}

public static class Section
{
    public static Section<T> Ok<T>(T value)
        where T : class => new Section<T>.Available(value);

    public static Section<T> Unavailable<T>(UnavailableReason reason, DateTimeOffset? asOf = null)
        where T : class => new Section<T>.NotAvailable(reason, asOf);
}
