using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;
using Azure.Security.KeyVault.Secrets;
using Cube.Functions.Infrastructure;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.Mvc;
using Microsoft.Azure.Functions.Worker;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;

namespace Cube.Functions.Pairing;

/// <summary>
/// Self-registration: a cube that only knows Wi-Fi generates its own device id and symmetric key and
/// calls this endpoint (anonymous, outside App Service authentication) until the owner approves it.
/// The first call parks the key in Key Vault and returns a pairing code for the cube's screen; the
/// owner claims that code on the phone (<see cref="PairingFunctions.Claim"/>), which creates the
/// device in IoT Hub with the cube's key. Later calls with the same key return the hub host name.
/// The key never leaves the cloud again, and a caller that does not hold it learns nothing.
/// </summary>
public sealed partial class DeviceHello(DeviceStore store, SecretClient secrets, IOptions<IotHubOptions> hub, IOptions<PairingOptions> pairing, ILogger<DeviceHello> log)
{
    private static readonly JsonSerializerOptions Json = new(JsonSerializerDefaults.Web);

    [Function("DeviceHello")]
    public async Task<IActionResult> Run([HttpTrigger(AuthorizationLevel.Anonymous, "post", Route = "devices/hello")] HttpRequest request, CancellationToken ct)
    {
        var hello = await JsonSerializer.DeserializeAsync<HelloRequest>(request.Body, Json, ct);
        if (hello is null || !IsValid(hello))
        {
            return new BadRequestObjectResult(new { error = "deviceId (cube-<12 hex>) and a base64 key of 32 bytes are required" });
        }

        await store.EnsureCreatedAsync(ct);
        var keyHash = Hash(hello.Key);
        var device = await store.GetAsync(hello.DeviceId, ct) ?? new DeviceRecord { RowKey = hello.DeviceId };

        if (device.HubRegistered && Same(device.KeyHash, keyHash))
        {
            return new OkObjectResult(new HelloResponse("approved", Hub: hub.Value.HostName));
        }

        // New cube, or a cube that was reset and generated a new key: the key waits for the owner.
        // A registered identity keeps working until a new key is approved, so a caller that only
        // knows the device id cannot take over or unpair a cube.
        if (!Same(device.PendingKeyHash, keyHash))
        {
            await VaultSecrets.SetAsync(secrets, SecretNames.PendingDeviceKey(device.DeviceId), hello.Key, ct);
            device.PendingKeyHash = keyHash;
            device.PairingCode = null;
            log.LogInformation("Cube {DeviceId} is waiting for approval", device.DeviceId);
        }

        if (device.PairingCode is null || device.PairingCodeExpiresAt is null || device.PairingCodeExpiresAt < DateTimeOffset.UtcNow)
        {
            device.PairingCode = PairingFunctions.NewCode();
            device.PairingCodeExpiresAt = DateTimeOffset.UtcNow + pairing.Value.CodeLifetime;
        }

        await store.UpsertAsync(device, ct);
        var page = $"{request.Scheme}://{request.Host}/api/pair";
        return new OkObjectResult(new HelloResponse("pending", device.PairingCode, device.PairingCodeExpiresAt, page));
    }

    /// <summary>The cube proves it is <paramref name="device"/>: approved in IoT Hub and holding the key whose hash was stored then.</summary>
    public static bool HoldsKey(DeviceRecord? device, string? key) =>
        device is { HubRegistered: true } && key is not null && Same(device.KeyHash, Hash(key));

    private static bool Same(string? a, string b) =>
        a is not null && CryptographicOperations.FixedTimeEquals(Encoding.ASCII.GetBytes(a), Encoding.ASCII.GetBytes(b));

    public static bool IsValid(HelloRequest hello)
    {
        if (!DeviceIdPattern().IsMatch(hello.DeviceId ?? string.Empty))
        {
            return false;
        }

        Span<byte> buffer = stackalloc byte[48];
        return Convert.TryFromBase64String(hello.Key ?? string.Empty, buffer, out var written) && written == 32;
    }

    public static string Hash(string key) => Convert.ToHexString(SHA256.HashData(Encoding.ASCII.GetBytes(key)));

    [GeneratedRegex("^cube-[0-9a-f]{12}$")]
    private static partial Regex DeviceIdPattern();

    public sealed record HelloRequest(string DeviceId, string Key);

    public sealed record HelloResponse(string Status, string? Code = null, DateTimeOffset? ExpiresAt = null, string? PairUrl = null, string? Hub = null);
}
