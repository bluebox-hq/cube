using System.Collections.Concurrent;
using System.Text;
using System.Text.RegularExpressions;
using Cube.Functions.Functions;
using Cube.Functions.Infrastructure;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;

namespace Cube.Functions.Firmware;

public enum FirmwareChannel
{
    Stable,
    Prerelease,
}

/// <summary>A release the cube can install: the app image asset and its expected size and SHA-256.</summary>
public sealed record FirmwareOffer(string Version, long Size, string Sha256, string Notes, bool Prerelease, long AssetId);

/// <summary>
/// Decides which release a cube gets (ADR 0006). The release list is cached for
/// <see cref="FirmwareOptions.CacheFor"/>; SHA256SUMS are cached per asset id (a re-uploaded asset gets a new id).
/// </summary>
public sealed partial class FirmwareCatalog(IFirmwareReleases releases, IOptions<FirmwareOptions> options, TimeProvider time, ILogger<FirmwareCatalog> log) : IDisposable
{
    public const string SumsAsset = "SHA256SUMS";

    private const int MaxSumsBytes = 16 * 1024;

    private readonly SemaphoreSlim gate = new(1, 1);
    private readonly ConcurrentDictionary<long, string> sums = new();
    private (DateTimeOffset At, IReadOnlyList<FirmwareRelease> Releases)? cached;

    public void Dispose() => gate.Dispose();

    public static string AppAssetName(string tag) => $"bluebox-cube-{tag}-app.bin";

    public static bool TryParseChannel(string? text, out FirmwareChannel channel)
    {
        channel = FirmwareChannel.Stable;
        if (string.IsNullOrEmpty(text) || text.Equals("stable", StringComparison.OrdinalIgnoreCase))
        {
            return true;
        }

        if (text.Equals("prerelease", StringComparison.OrdinalIgnoreCase))
        {
            channel = FirmwareChannel.Prerelease;
            return true;
        }

        return false;
    }

    /// <summary>The newest release on <paramref name="channel"/> newer than <paramref name="current"/> (null: unknown build, older than all); null when up to date.</summary>
    public async Task<FirmwareOffer?> LatestAsync(FirmwareVersion? current, FirmwareChannel channel, CancellationToken ct)
    {
        var newest = (await ReleasesAsync(ct))
            .Where(r => channel == FirmwareChannel.Prerelease || !r.Prerelease)
            .Where(r => AppAsset(r) is not null)
            .Where(r => current is null || r.Version > current)
            .OrderByDescending(r => r.Version)
            .FirstOrDefault();
        return newest is null ? null : await OfferAsync(newest, ct);
    }

    /// <summary>A published release with an app image, by its tag; null when there is none.</summary>
    public async Task<FirmwareOffer?> FindAsync(string tag, CancellationToken ct)
    {
        var release = (await ReleasesAsync(ct)).FirstOrDefault(r => string.Equals(r.Tag, tag, StringComparison.Ordinal));
        return release is null || AppAsset(release) is null ? null : await OfferAsync(release, ct);
    }

    /// <summary>Reads <c>sha256sum</c> output (<c>&lt;hex&gt;  ./name</c> or <c>&lt;hex&gt; *name</c>) and returns the hash for <paramref name="name"/>.</summary>
    public static string? ShaFor(string sumsText, string name)
    {
        foreach (var line in sumsText.Split('\n'))
        {
            var m = SumsLine().Match(line.TrimEnd('\r'));
            if (m.Success && string.Equals(m.Groups["name"].Value, name, StringComparison.Ordinal))
            {
                return m.Groups["sha"].Value.ToLowerInvariant();
            }
        }

        return null;
    }

    private static ReleaseAsset? AppAsset(FirmwareRelease release) =>
        release.Assets.FirstOrDefault(a => string.Equals(a.Name, AppAssetName(release.Tag), StringComparison.Ordinal));

    private async Task<FirmwareOffer> OfferAsync(FirmwareRelease release, CancellationToken ct)
    {
        var app = AppAsset(release)!;
        if (app.Size <= 0 || app.Size > FirmwareOptions.MaxImageBytes)
        {
            throw new FirmwareReleaseUnusableException($"{app.Name} in {release.Tag} is {app.Size} bytes; an OTA slot holds {FirmwareOptions.MaxImageBytes}");
        }

        string? sha = null;
        var sumsAsset = release.Assets.FirstOrDefault(a => string.Equals(a.Name, SumsAsset, StringComparison.Ordinal));
        if (sumsAsset is not null)
        {
            sha = ShaFor(await SumsAsync(sumsAsset, ct), app.Name);
        }

        // GitHub records its own digest of every uploaded asset; a disagreement means the release is broken.
        var digest = app.Digest is { } d && d.StartsWith("sha256:", StringComparison.OrdinalIgnoreCase) ? d["sha256:".Length..].ToLowerInvariant() : null;
        if (sha is not null && digest is not null && !string.Equals(sha, digest, StringComparison.Ordinal))
        {
            throw new FirmwareReleaseUnusableException($"{SumsAsset} and GitHub disagree on the SHA-256 of {app.Name} in {release.Tag}");
        }

        sha ??= digest;
        if (sha is null || !HexSha().IsMatch(sha))
        {
            throw new FirmwareReleaseUnusableException($"no SHA-256 for {app.Name} in {release.Tag}");
        }

        return new FirmwareOffer(release.Tag, app.Size, sha, ReportText.Excerpt(release.Body) ?? string.Empty, release.Prerelease, app.Id);
    }

    private async Task<IReadOnlyList<FirmwareRelease>> ReleasesAsync(CancellationToken ct)
    {
        var now = time.GetUtcNow();
        if (cached is { } hit && now - hit.At < options.Value.CacheFor)
        {
            return hit.Releases;
        }

        await gate.WaitAsync(ct);
        try
        {
            if (cached is { } again && now - again.At < options.Value.CacheFor)
            {
                return again.Releases;
            }

            var list = await releases.ListAsync(ct);
            cached = (time.GetUtcNow(), list);
            log.LogInformation("Firmware releases read from GitHub: {Count}", list.Count);
            return list;
        }
        finally
        {
            gate.Release();
        }
    }

    private async Task<string> SumsAsync(ReleaseAsset asset, CancellationToken ct)
    {
        if (sums.TryGetValue(asset.Id, out var text))
        {
            return text;
        }

        if (asset.Size > MaxSumsBytes)
        {
            throw new FirmwareReleaseUnusableException($"{SumsAsset} is {asset.Size} bytes");
        }

        // HttpClient.Timeout ends with the headers; this deadline covers the body too.
        using var deadline = CancellationTokenSource.CreateLinkedTokenSource(ct);
        deadline.CancelAfter(options.Value.GitHubTimeout);
        var buffer = new byte[MaxSumsBytes + 1];
        var read = 0;
        try
        {
            using var response = await releases.OpenAssetAsync(asset.Id, null, deadline.Token);
            if (!response.IsSuccessStatusCode)
            {
                throw new FirmwareSourceException($"GitHub answered {(int)response.StatusCode} for {SumsAsset}");
            }

            await using var body = await response.Content.ReadAsStreamAsync(deadline.Token);
            int n;
            while (read < buffer.Length && (n = await body.ReadAsync(buffer.AsMemory(read), deadline.Token)) > 0)
            {
                read += n;
            }
        }
        catch (OperationCanceledException) when (deadline.IsCancellationRequested && !ct.IsCancellationRequested)
        {
            throw new FirmwareSourceException($"GitHub did not send {SumsAsset} within {options.Value.GitHubTimeout}");
        }

        if (read > MaxSumsBytes)
        {
            throw new FirmwareReleaseUnusableException($"{SumsAsset} is larger than {MaxSumsBytes} bytes");
        }

        text = Encoding.UTF8.GetString(buffer, 0, read);
        sums[asset.Id] = text;
        return text;
    }

    [GeneratedRegex(@"^(?<sha>[0-9a-fA-F]{64}) [ *](?:\./)?(?<name>\S.*)$")]
    private static partial Regex SumsLine();

    [GeneratedRegex("^[0-9a-f]{64}$")]
    private static partial Regex HexSha();
}
