using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Cube.Core.State;
using Microsoft.Azure.Devices;
using Microsoft.Azure.Devices.Shared;
using Microsoft.Extensions.Logging;

namespace Cube.Functions.Infrastructure;

/// <summary>
/// Writes <c>properties.desired.cube</c> and sends cloud-to-device replies.
/// Patches only when the serialised state changed; IoT Hub F1 counts every patch.
/// </summary>
public sealed class TwinWriter(RegistryManager registry, ServiceClient service, DeviceStore store, ILogger<TwinWriter> log)
{
    private const string PatchFormat = "twin-v2:";

    public async Task<bool> WriteStateAsync(DeviceRecord device, CubeState state, CancellationToken ct)
    {
        var json = PatchJson(state);
        // The prefix changes whenever the way the patch is written changes, so every twin is rewritten once
        // after such a deployment (v2: twins written before it held {"ValueKind":1}, not the state).
        var hash = Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(PatchFormat + json)));
        if (hash == device.LastTwinHash)
        {
            return false;
        }

        var twin = await registry.GetTwinAsync(device.DeviceId, ct);
        var patch = new Twin { ETag = twin.ETag };
        patch.Properties.Desired = DesiredPatch(json);
        await registry.UpdateTwinAsync(device.DeviceId, patch, twin.ETag, ct);

        device.LastTwinHash = hash;
        await store.UpsertAsync(device, ct);
        log.LogInformation("Twin updated for {DeviceId} ({Bytes} bytes)", device.DeviceId, json.Length);
        return true;
    }

    /// <summary>
    /// The desired properties carrying <paramref name="cubeJson"/> as <c>cube</c>. The IoT Hub SDK serialises
    /// twins with Newtonsoft.Json, which writes a System.Text.Json <see cref="JsonElement"/> as
    /// <c>{"ValueKind":1}</c> and loses the state; a <see cref="TwinCollection"/> built from the JSON text
    /// keeps it intact.
    /// </summary>
    public static TwinCollection DesiredPatch(string cubeJson) => new($"{{\"cube\":{cubeJson}}}");

    /// <summary>
    /// The desired-properties patch for <paramref name="state"/>. A twin patch merges, so anything the state
    /// leaves out would stay on the device as it was: `agents` (ADR 0007) is sent as null when absent, which
    /// removes it, and `ValueKind` is always sent as null, which removes the leftover of twins written before
    /// the patch was fixed (<c>{"ValueKind":1}</c>) that the schema's additionalProperties: false rejects.
    /// </summary>
    public static string PatchJson(CubeState state)
    {
        var node = System.Text.Json.Nodes.JsonNode.Parse(CubeStateJson.Serialize(state))!.AsObject();
        if (state.Agents is null)
        {
            node["agents"] = null;
        }

        node["ValueKind"] = null;
        return node.ToJsonString();
    }

    public async Task WritePairingAsync(string deviceId, string? code, DateTimeOffset? expiresAt, CancellationToken ct)
    {
        var twin = await registry.GetTwinAsync(deviceId, ct);
        var patch = new Twin { ETag = twin.ETag };
        patch.Properties.Desired["pairing"] = code is null ? null : new { code, expiresAt = expiresAt?.ToString("O") };
        await registry.UpdateTwinAsync(deviceId, patch, twin.ETag, ct);
    }

    public async Task ReplyAsync(string deviceId, object reply, CancellationToken ct)
    {
        var bytes = JsonSerializer.SerializeToUtf8Bytes(reply, ReplyJson);
        using var message = new Message(bytes) { ContentType = "application/json", ContentEncoding = "utf-8", ExpiryTimeUtc = DateTime.UtcNow.AddMinutes(2) };
        await service.SendAsync(deviceId, message);
    }

    private static readonly JsonSerializerOptions ReplyJson = new(JsonSerializerDefaults.Web) { DefaultIgnoreCondition = System.Text.Json.Serialization.JsonIgnoreCondition.WhenWritingNull };
}
