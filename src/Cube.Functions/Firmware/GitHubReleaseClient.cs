using System.Net.Http.Headers;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Text.RegularExpressions;
using Cube.Functions.Infrastructure;
using Cube.Functions.Sources;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;

namespace Cube.Functions.Firmware;

public sealed record ReleaseAsset(long Id, string Name, long Size, string? Digest);

public sealed record FirmwareRelease(string Tag, FirmwareVersion Version, bool Prerelease, string? Body, IReadOnlyList<ReleaseAsset> Assets);

/// <summary>Published releases of the firmware repository and their assets.</summary>
public interface IFirmwareReleases
{
    /// <summary>Published (not draft) releases whose tag is a <c>v</c>-prefixed version; any order.</summary>
    Task<IReadOnlyList<FirmwareRelease>> ListAsync(CancellationToken ct);

    /// <summary>Starts downloading an asset; the caller reads the body as a stream and disposes the response.</summary>
    Task<HttpResponseMessage> OpenAssetAsync(long assetId, string? range, CancellationToken ct);
}

/// <summary>GitHub REST, authenticated as the GitHub App installation that covers the firmware repository.</summary>
public sealed partial class GitHubReleaseClient(IHttpClientFactory httpFactory, IOptions<FirmwareOptions> options, Func<CancellationToken, Task<string>> installationToken, ILogger<GitHubReleaseClient>? log = null) : IFirmwareReleases
{
    public const string HttpClientName = "github";

    /// <summary>Pages of 100 releases read at most: 1,000 releases, far more than this repository will publish.</summary>
    public const int MaxPages = 10;

    private static readonly Uri GitHubApi = new("https://api.github.com/");

    private static readonly JsonSerializerOptions Json = new(JsonSerializerDefaults.Web);

    /// <summary>The installation token for <see cref="FirmwareOptions.Repository"/>; fails clearly when the cloud has no installation for it.</summary>
    public static Func<CancellationToken, Task<string>> InstallationToken(SourceFactory sources, IOptions<FirmwareOptions> firmware, IOptions<OwnerOptions> owner) =>
        async ct =>
        {
            var installation = firmware.Value.InstallationId > 0 ? firmware.Value.InstallationId : owner.Value.GitHubInstallationId;
            if (installation <= 0)
            {
                throw new FirmwareNotConfiguredException("Firmware__InstallationId and Owner__GitHubInstallationId are both unset.");
            }

            var auth = await sources.GitHubAuthAsync(ct);
            return await auth.InstallationTokenAsync(installation, ct);
        };

    /// <summary>
    /// Every page of the release list (GitHub's <c>Link: rel="next"</c>), newest first, up to <see cref="MaxPages"/>
    /// pages of 100. A stable release behind many pre-releases is on a later page.
    /// </summary>
    public async Task<IReadOnlyList<FirmwareRelease>> ListAsync(CancellationToken ct)
    {
        // HttpClient.Timeout ends with the headers; the catalog reads this list under a lock, so the whole
        // list, bodies included, has one deadline.
        using var deadline = CancellationTokenSource.CreateLinkedTokenSource(ct);
        deadline.CancelAfter(options.Value.GitHubTimeout);
        var result = new List<FirmwareRelease>();
        Uri? next = new(GitHubApi, $"repos/{Repository()}/releases?per_page=100");
        try
        {
            for (var page = 0; next is not null; page++)
            {
                if (page == MaxPages)
                {
                    log?.LogWarning("{Repository} has more than {Pages} pages of releases; only the newest {Pages} are offered", Repository(), MaxPages, MaxPages);
                    break;
                }

                next = await PageAsync(next, result, deadline.Token);
            }
        }
        catch (OperationCanceledException) when (deadline.IsCancellationRequested && !ct.IsCancellationRequested)
        {
            throw new FirmwareSourceException($"GitHub did not send the release list of {Repository()} within {options.Value.GitHubTimeout}");
        }

        return result;
    }

    private async Task<Uri?> PageAsync(Uri uri, List<FirmwareRelease> result, CancellationToken ct)
    {
        using var request = await RequestAsync(uri, "application/vnd.github+json", ct);
        using var response = await Http().SendAsync(request, HttpCompletionOption.ResponseHeadersRead, ct);
        if (!response.IsSuccessStatusCode)
        {
            throw new FirmwareSourceException($"GitHub answered {(int)response.StatusCode} listing releases of {Repository()}");
        }

        await using var body = await response.Content.ReadAsStreamAsync(ct);
        List<ReleaseDto> releases;
        try
        {
            releases = await JsonSerializer.DeserializeAsync<List<ReleaseDto>>(body, Json, ct) ?? [];
        }
        catch (JsonException e)
        {
            throw new FirmwareSourceException($"GitHub sent an unreadable release list for {Repository()}: {e.Message}");
        }

        Collect(releases, result);
        return NextPage(response);
    }

    /// <summary>The <c>rel="next"</c> URL of a GitHub list response; only ever on the GitHub API, which gets the installation token.</summary>
    private static Uri? NextPage(HttpResponseMessage response)
    {
        if (!response.Headers.TryGetValues("Link", out var values))
        {
            return null;
        }

        foreach (Match m in NextLink().Matches(string.Join(",", values)))
        {
            if (Uri.TryCreate(m.Groups["url"].Value, UriKind.Absolute, out var next)
                && next.Scheme == Uri.UriSchemeHttps && next.IsDefaultPort && string.Equals(next.Host, GitHubApi.Host, StringComparison.OrdinalIgnoreCase))
            {
                return next;
            }

            throw new FirmwareSourceException($"GitHub's next page of releases is not on {GitHubApi.Host}");
        }

        return null;
    }

    private static void Collect(List<ReleaseDto> releases, List<FirmwareRelease> result)
    {
        foreach (var r in releases)
        {
            // Release tags carry the "v" (contracts/firmware.md, the image route); prefix-free parsing is only for the cube's own version.
            var version = r.TagName is not null && r.TagName.StartsWith('v') ? FirmwareVersion.Parse(r.TagName) : null;
            if (r.Draft || version is null || !version.IsRelease || r.TagName is null)
            {
                continue;
            }

            var assets = (r.Assets ?? []).Where(a => a.Name is not null).Select(a => new ReleaseAsset(a.Id, a.Name!, a.Size, a.Digest)).ToList();
            result.Add(new FirmwareRelease(r.TagName, version, r.Prerelease, r.Body, assets));
        }
    }

    public async Task<HttpResponseMessage> OpenAssetAsync(long assetId, string? range, CancellationToken ct)
    {
        // GitHub answers with a redirect to a signed download URL; HttpClient follows it and drops the
        // Authorization header on the way, which the storage host requires.
        using var request = await RequestAsync(new Uri(GitHubApi, $"repos/{Repository()}/releases/assets/{assetId}"), "application/octet-stream", ct);
        if (!string.IsNullOrEmpty(range) && RangeHeaderValue.TryParse(range, out var parsed))
        {
            request.Headers.Range = parsed;
        }

        return await Http().SendAsync(request, HttpCompletionOption.ResponseHeadersRead, ct);
    }

    private HttpClient Http() => httpFactory.CreateClient(HttpClientName);

    private string Repository()
    {
        var repo = options.Value.Repository.Trim();
        if (!RepositoryPattern().IsMatch(repo) || repo.EndsWith("/.", StringComparison.Ordinal) || repo.EndsWith("/..", StringComparison.Ordinal))
        {
            throw new FirmwareNotConfiguredException($"Firmware__Repository must be owner/repo, not \"{repo}\".");
        }

        return repo;
    }

    [GeneratedRegex("^[A-Za-z0-9-]{1,39}/[A-Za-z0-9._-]{1,100}$")]
    private static partial Regex RepositoryPattern();

    /// <summary>One <c>&lt;url&gt;; rel="next"</c> entry of a <c>Link</c> header (RFC 8288).</summary>
    [GeneratedRegex("""<(?<url>[^>]*)>\s*;\s*rel="next"(?=\s*(?:,|;|$))""")]
    private static partial Regex NextLink();

    private async Task<HttpRequestMessage> RequestAsync(Uri uri, string accept, CancellationToken ct)
    {
        var token = await installationToken(ct);
        var request = new HttpRequestMessage(HttpMethod.Get, uri);
        request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", token);
        request.Headers.Accept.ParseAdd(accept);
        request.Headers.UserAgent.ParseAdd("bluebox-cube");
        request.Headers.Add("X-GitHub-Api-Version", "2022-11-28");
        return request;
    }

    private sealed record ReleaseDto(
        [property: JsonPropertyName("tag_name")] string? TagName,
        bool Draft,
        bool Prerelease,
        string? Body,
        List<AssetDto>? Assets);

    private sealed record AssetDto(long Id, string? Name, long Size, string? Digest);
}

/// <summary>The cloud has no GitHub App or no installation for the firmware repository.</summary>
public sealed class FirmwareNotConfiguredException(string message) : InvalidOperationException(message);

/// <summary>GitHub did not answer as expected.</summary>
public sealed class FirmwareSourceException(string message) : Exception(message);

/// <summary>A release exists but cannot be offered: image too large, no SHA-256.</summary>
public sealed class FirmwareReleaseUnusableException(string message) : Exception(message);
