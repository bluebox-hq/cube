using System.Net;
using Cube.Functions.Infrastructure;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.Mvc;

namespace Cube.Functions.Pairing;

/// <summary>
/// The cube's proof for its own HTTP calls (<c>contracts/firmware.md</c>, "Device authentication"): the
/// <c>X-Cube-Key</c> header holds the device key it sent to <c>devices/hello</c>, compared by SHA-256 with the
/// hash stored when the owner approved the cube. Used by every route under <c>/api/devices/{deviceId}/*</c>.
/// </summary>
public static class DeviceKeyAuth
{
    public const string KeyHeader = "X-Cube-Key";

    public enum Outcome
    {
        Ok,
        BadDeviceId,
        MissingKey,
        MalformedKey,
        NotThisCube,
    }

    public static async Task<Outcome> CheckAsync(IDeviceRecords devices, HttpRequest request, string deviceId, CancellationToken ct)
    {
        string? key = request.Headers[KeyHeader];
        if (string.IsNullOrEmpty(key))
        {
            return Outcome.MissingKey;
        }

        var probe = new DeviceHello.HelloRequest(deviceId, key);
        if (!DeviceHello.IsValid(probe with { Key = Convert.ToBase64String(new byte[32]) }))
        {
            return Outcome.BadDeviceId;
        }

        if (!DeviceHello.IsValid(probe))
        {
            return Outcome.MalformedKey;
        }

        return DeviceHello.HoldsKey(await devices.GetAsync(deviceId, ct), key) ? Outcome.Ok : Outcome.NotThisCube;
    }

    /// <summary>The answer for a failed check, in the shape every device route uses; null for <see cref="Outcome.Ok"/>.</summary>
    public static ObjectResult? Denied(Outcome outcome) => outcome switch
    {
        Outcome.Ok => null,
        Outcome.BadDeviceId => Error(HttpStatusCode.BadRequest, "deviceId must be cube-<12 hex>"),
        Outcome.MissingKey => Error(HttpStatusCode.Unauthorized, $"{KeyHeader} is required"),
        Outcome.MalformedKey => Error(HttpStatusCode.Unauthorized, $"{KeyHeader} must be the cube's 32-byte base64 key"),
        _ => Error(HttpStatusCode.Forbidden, "this key does not belong to an approved cube with that id"),
    };

    private static ObjectResult Error(HttpStatusCode status, string message) => new(new { error = message }) { StatusCode = (int)status };
}
