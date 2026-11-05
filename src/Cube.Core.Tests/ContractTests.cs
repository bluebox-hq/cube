using System.Text.Json;
using System.Text.Json.Nodes;
using Cube.Core.State;
using Xunit;

namespace Cube.Core.Tests;

/// <summary>
/// Every example twin in contracts/examples must round-trip through <see cref="CubeState"/>
/// without losing or inventing a single property. This is the compatibility gate for the
/// contract: if it fails, the schema, the model or an example changed alone.
/// </summary>
public sealed class ContractTests
{
    public static TheoryData<string> Examples()
    {
        var data = new TheoryData<string>();
        foreach (var file in Directory.EnumerateFiles(Path.Combine(AppContext.BaseDirectory, "examples"), "*.json"))
        {
            data.Add(Path.GetFileName(file));
        }

        return data;
    }

    [Theory]
    [MemberData(nameof(Examples))]
    public void Example_round_trips_without_change(string fileName)
    {
        var json = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "examples", fileName));

        var state = CubeStateJson.Deserialize(json);
        var again = CubeStateJson.Serialize(state);

        var expected = JsonNode.Parse(json)!;
        var actual = JsonNode.Parse(again)!;
        Assert.True(JsonNode.DeepEquals(expected, actual), $"{fileName} changed in round-trip:\n{again}");
    }

    [Theory]
    [MemberData(nameof(Examples))]
    public void Example_stays_small_enough_for_the_twin(string fileName)
    {
        var json = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "examples", fileName));
        var compact = JsonSerializer.Serialize(JsonNode.Parse(json));

        Assert.InRange(compact.Length, 1, 8 * 1024);
    }

    [Fact]
    public void Unavailable_section_serialises_with_reason_only()
    {
        var section = Section.Unavailable<Routines>(UnavailableReason.NotSupportedBySource);

        var json = JsonSerializer.Serialize(section, CubeStateJson.Options);

        Assert.Equal("""{"state":"unavailable","reason":"not_supported_by_source"}""", json);
    }
}
