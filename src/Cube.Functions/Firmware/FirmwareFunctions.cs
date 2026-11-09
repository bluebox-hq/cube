using System.Net;
using System.Security.Cryptography;
using Azure;
using Cube.Functions.Infrastructure;
using Cube.Functions.Pairing;
using Cube.Functions.Sources;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.Mvc;
using Microsoft.Azure.Functions.Worker;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;

namespace Cube.Functions.Firmware;

/// <summary>
/// Firmware updates through the cloud (ADR 0006, <c>contracts/firmware.md</c>). The cube proves itself with
/// its device key, as in <see cref="DeviceHello"/>; it never sees a GitHub token. The image is streamed from
/// GitHub to the cube, never held in memory as a whole.
/// </summary>
public sealed class FirmwareFunctions(IDeviceRecords devices, FirmwareCatalog catalog, IFirmwareReleases releases, IOptions<FirmwareOptions> options, ILogger<FirmwareFunctions> log)
{
    public const string KeyHeader = "X-Cube-Key";

    public sealed record FirmwareUpdate(string Version, long Size, string Sha256, string Notes, bool Prerelease, string Image);

    [Function("FirmwareCheck")]
    public async Task<IActionResult> Check([HttpTrigger(AuthorizationLevel.Anonymous, "get", Route = "devices/{deviceId}/firmware")] HttpRequest request, string deviceId, CancellationToken ct)
    {
        var denied = await AuthorizeAsync(request, deviceId, ct);
        if (denied is not null)
        {
            return denied;
        }

        if (!FirmwareCatalog.TryParseChannel(request.Query["channel"], out var channel))
        {
            return Error(HttpStatusCode.BadRequest, "channel must be stable or prerelease");
        }

        string? currentText = request.Query["current"];
        var current = FirmwareVersion.Parse(currentText);
        return await GitHubAsync(request, deviceId, async () =>
        {
            var offer = await catalog.LatestAsync(current, channel, ct);
            if (offer is null)
            {
                log.LogInformation("Cube {DeviceId} on {Current} ({Channel}) is up to date", deviceId, currentText, channel);
                return new NoContentResult();
            }

            log.LogInformation("Cube {DeviceId} on {Current} ({Channel}) is offered {Version}", deviceId, currentText, channel, offer.Version);
            return new OkObjectResult(new FirmwareUpdate(offer.Version, offer.Size, offer.Sha256, offer.Notes, offer.Prerelease, $"/api/devices/{deviceId}/firmware/{offer.Version}/image"));
        }, ct);
    }

    [Function("FirmwareImage")]
    public async Task<IActionResult> Image([HttpTrigger(AuthorizationLevel.Anonymous, "get", Route = "devices/{deviceId}/firmware/{version}/image")] HttpRequest request, string deviceId, string version, CancellationToken ct)
    {
        var denied = await AuthorizeAsync(request, deviceId, ct);
        if (denied is not null)
        {
            return denied;
        }

        if (FirmwareVersion.Parse(version) is not { IsRelease: true } || !version.StartsWith('v'))
        {
            return Error(HttpStatusCode.NotFound, "no such release");
        }

        return await GitHubAsync(request, deviceId, async () =>
        {
            var offer = await catalog.FindAsync(version, ct);
            if (offer is null)
            {
                return Error(HttpStatusCode.NotFound, "no such release");
            }

            // HttpClient.Timeout ends with the headers; this deadline covers the whole transfer, body included.
            using var transfer = CancellationTokenSource.CreateLinkedTokenSource(ct);
            transfer.CancelAfter(options.Value.ImageTimeout);
            try
            {
                return await SendAsync(request, offer, deviceId, transfer.Token);
            }
            catch (OperationCanceledException) when (transfer.IsCancellationRequested && !ct.IsCancellationRequested)
            {
                throw new FirmwareSourceException($"{FirmwareCatalog.AppAssetName(offer.Version)} took longer than {options.Value.ImageTimeout}");
            }
        }, ct);
    }

    private async Task<IActionResult> SendAsync(HttpRequest request, FirmwareOffer offer, string deviceId, CancellationToken ct)
    {
        string? range = request.Headers.Range;
        using var upstream = await releases.OpenAssetAsync(offer.AssetId, range, ct);
        if (upstream.StatusCode == HttpStatusCode.RequestedRangeNotSatisfiable)
        {
            return Error(HttpStatusCode.RequestedRangeNotSatisfiable, "range not satisfiable");
        }

        if (upstream.StatusCode is not (HttpStatusCode.OK or HttpStatusCode.PartialContent))
        {
            throw new FirmwareSourceException($"GitHub answered {(int)upstream.StatusCode} for {FirmwareCatalog.AppAssetName(offer.Version)}");
        }

        var length = upstream.Content.Headers.ContentLength;
        var partial = upstream.StatusCode == HttpStatusCode.PartialContent;
        if (!partial && length is not null && length != offer.Size)
        {
            throw new FirmwareReleaseUnusableException($"GitHub sends {length} bytes for {offer.Version}, the release lists {offer.Size}");
        }

        var response = request.HttpContext.Response;
        response.StatusCode = (int)upstream.StatusCode;
        response.ContentType = "application/octet-stream";
        response.ContentLength = length ?? (partial ? null : offer.Size);
        response.Headers.CacheControl = "no-store";
        if (partial && upstream.Content.Headers.ContentRange is { } contentRange)
        {
            response.Headers.ContentRange = contentRange.ToString();
        }

        await CopyAsync(upstream, response, offer, partial, deviceId, ct);
        return new EmptyResult();
    }

    /// <summary>Copies the image to the cube; <paramref name="ct"/> carries the transfer deadline, each read from GitHub also has an idle deadline.</summary>
    private async Task CopyAsync(HttpResponseMessage upstream, HttpResponse response, FirmwareOffer offer, bool partial, string deviceId, CancellationToken ct)
    {
        var idleTimeout = options.Value.ImageIdleTimeout;
        using var idle = CancellationTokenSource.CreateLinkedTokenSource(ct);
        await using var source = await upstream.Content.ReadAsStreamAsync(ct);
        using var sha = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        var buffer = new byte[16 * 1024];
        long total = 0;
        while (true)
        {
            int n;
            idle.CancelAfter(idleTimeout);
            try
            {
                n = await source.ReadAsync(buffer, idle.Token);
            }
            catch (OperationCanceledException) when (idle.IsCancellationRequested && !ct.IsCancellationRequested)
            {
                throw new FirmwareSourceException($"GitHub sent nothing of {FirmwareCatalog.AppAssetName(offer.Version)} for {idleTimeout} after {total} bytes");
            }

            idle.CancelAfter(Timeout.InfiniteTimeSpan);
            if (n == 0)
            {
                break;
            }

            total += n;
            if (total > offer.Size)
            {
                // Headers are gone already; cutting the connection is the only way to tell the cube.
                log.LogError("Firmware {Version} for {DeviceId}: GitHub sent more than the {Size} bytes the release lists; download aborted", offer.Version, deviceId, offer.Size);
                response.HttpContext.Abort();
                return;
            }

            sha.AppendData(buffer, 0, n);
            await response.Body.WriteAsync(buffer.AsMemory(0, n), ct);
        }

        if (!partial)
        {
            var actual = Convert.ToHexString(sha.GetHashAndReset()).ToLowerInvariant();
            if (total != offer.Size || actual != offer.Sha256)
            {
                // The cube checks the same and refuses the image; this line says where it went wrong.
                log.LogError("Firmware {Version} for {DeviceId}: sent {Bytes} bytes with SHA-256 {Actual}, the release lists {Size} bytes and {Expected}", offer.Version, deviceId, total, actual, offer.Size, offer.Sha256);
                return;
            }
        }

        log.LogInformation("Firmware {Version} sent to {DeviceId}: {Bytes} bytes{Partial}", offer.Version, deviceId, total, partial ? " (range)" : string.Empty);
    }

    /// <summary>Null when the request carries the key of <paramref name="deviceId"/>; otherwise the answer to send.</summary>
    private async Task<IActionResult?> AuthorizeAsync(HttpRequest request, string deviceId, CancellationToken ct)
    {
        string? key = request.Headers[KeyHeader];
        if (string.IsNullOrEmpty(key))
        {
            return Error(HttpStatusCode.Unauthorized, $"{KeyHeader} is required");
        }

        var probe = new DeviceHello.HelloRequest(deviceId, key);
        if (!DeviceHello.IsValid(probe with { Key = Convert.ToBase64String(new byte[32]) }))
        {
            return Error(HttpStatusCode.BadRequest, "deviceId must be cube-<12 hex>");
        }

        if (!DeviceHello.IsValid(probe))
        {
            return Error(HttpStatusCode.Unauthorized, $"{KeyHeader} must be the cube's 32-byte base64 key");
        }

        if (!DeviceHello.HoldsKey(await devices.GetAsync(deviceId, ct), key))
        {
            log.LogWarning("Firmware request for {DeviceId} with a key that is not the cube's", deviceId);
            return Error(HttpStatusCode.Forbidden, "this key does not belong to an approved cube with that id");
        }

        return null;
    }

    /// <summary>GitHub and configuration failures become 502 and 503 with one logged line; the caller going away is not caught.</summary>
    private async Task<IActionResult> GitHubAsync(HttpRequest request, string deviceId, Func<Task<IActionResult>> action, CancellationToken ct)
    {
        try
        {
            return await action();
        }
        catch (Exception e) when (e is FirmwareNotConfiguredException or GitHubAppNotConfiguredException || e is RequestFailedException { Status: 404 })
        {
            log.LogError(e, "Firmware updates are not configured (cube {DeviceId})", deviceId);
            return Failed(request, HttpStatusCode.ServiceUnavailable, "firmware updates are not configured in this cloud");
        }
        catch (Exception e) when (e is FirmwareSourceException or FirmwareReleaseUnusableException or HttpRequestException or IOException or RequestFailedException or Octokit.ApiException
            || (e is OperationCanceledException && !ct.IsCancellationRequested))
        {
            // An HttpClient timeout is an OperationCanceledException too; only the cube going away is a real cancellation.
            log.LogError(e, "Firmware request from {DeviceId} failed upstream", deviceId);
            return Failed(request, HttpStatusCode.BadGateway, "GitHub did not deliver the release; try again later");
        }
    }

    /// <summary>
    /// The JSON error, on a clean response: <see cref="Image"/> may already have set the status, content type and
    /// length of the image. Once the response has started, cutting the connection is the only way to tell the cube.
    /// </summary>
    private static IActionResult Failed(HttpRequest request, HttpStatusCode status, string message)
    {
        var response = request.HttpContext.Response;
        if (response.HasStarted)
        {
            request.HttpContext.Abort();
            return new EmptyResult();
        }

        response.Clear();
        return Error(status, message);
    }

    private static ObjectResult Error(HttpStatusCode status, string message) => new(new { error = message }) { StatusCode = (int)status };
}
