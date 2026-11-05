using System.Text.Json;
using System.Text.Json.Serialization;
using System.Text.Json.Serialization.Metadata;

namespace Cube.Core.State;

/// <summary>Serialisation rules that make <see cref="CubeState"/> match the schema byte for byte.</summary>
public static class CubeStateJson
{
    public static JsonSerializerOptions Options { get; } = Create();

    public static string Serialize(CubeState state) => JsonSerializer.Serialize(state, Options);

    public static CubeState Deserialize(string json) =>
        JsonSerializer.Deserialize<CubeState>(json, Options)
        ?? throw new JsonException("Twin payload is null.");

    private static JsonSerializerOptions Create()
    {
        var options = new JsonSerializerOptions(JsonSerializerDefaults.Web)
        {
            DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull,
            PropertyNameCaseInsensitive = false,
            TypeInfoResolver = new DefaultJsonTypeInfoResolver { Modifiers = { SectionModifier } },
        };
        options.Converters.Add(new SectionConverterFactory());
        options.Converters.Add(new UtcTimestampConverter());
        return options;
    }

    // `isNew` and `byBluebox` default to false and are omitted then, to keep twins small. `autoMergePaused` is always written.
    private static void SectionModifier(JsonTypeInfo info)
    {
        foreach (var property in info.Properties)
        {
            if (property.PropertyType == typeof(bool) && property.Name is "isNew" or "byBluebox")
            {
                property.ShouldSerialize = static (_, value) => value is true;
            }
        }
    }

    /// <summary>Timestamps are written as UTC with a <c>Z</c> suffix and no fractional seconds, as the examples do.</summary>
    private sealed class UtcTimestampConverter : JsonConverter<DateTimeOffset>
    {
        public override DateTimeOffset Read(ref Utf8JsonReader reader, Type typeToConvert, JsonSerializerOptions options) =>
            reader.GetDateTimeOffset();

        public override void Write(Utf8JsonWriter writer, DateTimeOffset value, JsonSerializerOptions options)
        {
            var utc = value.ToUniversalTime();
            writer.WriteStringValue(utc.Millisecond == 0
                ? utc.ToString("yyyy-MM-dd'T'HH:mm:ss'Z'", System.Globalization.CultureInfo.InvariantCulture)
                : utc.ToString("yyyy-MM-dd'T'HH:mm:ss.fff'Z'", System.Globalization.CultureInfo.InvariantCulture));
        }
    }

    private sealed class SectionConverterFactory : JsonConverterFactory
    {
        public override bool CanConvert(Type typeToConvert) =>
            typeToConvert.IsGenericType && typeToConvert.GetGenericTypeDefinition() == typeof(Section<>);

        public override JsonConverter CreateConverter(Type typeToConvert, JsonSerializerOptions options)
        {
            var inner = typeToConvert.GetGenericArguments()[0];
            return (JsonConverter)Activator.CreateInstance(typeof(SectionConverter<>).MakeGenericType(inner))!;
        }
    }

    private sealed class SectionConverter<T> : JsonConverter<Section<T>>
        where T : class
    {
        public override Section<T> Read(ref Utf8JsonReader reader, Type typeToConvert, JsonSerializerOptions options)
        {
            using var document = JsonDocument.ParseValue(ref reader);
            var root = document.RootElement;
            var state = root.GetProperty("state").GetString();
            if (state == "unavailable")
            {
                var reason = JsonSerializer.Deserialize<UnavailableReason>(root.GetProperty("reason").GetRawText(), options);
                DateTimeOffset? asOf = root.TryGetProperty("asOf", out var asOfElement) ? asOfElement.GetDateTimeOffset() : null;
                return Section.Unavailable<T>(reason, asOf);
            }

            if (state != "ok")
            {
                throw new JsonException($"Unknown section state '{state}'.");
            }

            var value = root.Deserialize<T>(options) ?? throw new JsonException("Section value is null.");
            return Section.Ok(value);
        }

        public override void Write(Utf8JsonWriter writer, Section<T> value, JsonSerializerOptions options)
        {
            writer.WriteStartObject();
            switch (value)
            {
                case Section<T>.Available available:
                    writer.WriteString("state", "ok");
                    using (var document = JsonSerializer.SerializeToDocument(available.Value, options))
                    {
                        foreach (var property in document.RootElement.EnumerateObject())
                        {
                            property.WriteTo(writer);
                        }
                    }

                    break;
                case Section<T>.NotAvailable notAvailable:
                    writer.WriteString("state", "unavailable");
                    writer.WritePropertyName("reason");
                    JsonSerializer.Serialize(writer, notAvailable.Reason, options);
                    if (notAvailable.AsOf is { } asOf)
                    {
                        writer.WritePropertyName("asOf");
                        JsonSerializer.Serialize(writer, asOf, options);
                    }

                    break;
                default:
                    throw new JsonException("Unknown section kind.");
            }

            writer.WriteEndObject();
        }
    }
}
