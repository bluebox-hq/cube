using System.Net;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using Cube.Functions.Firmware;
using Cube.Functions.Infrastructure;
using Cube.Functions.Pairing;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.Mvc;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.Extensions.Options;
using Xunit;

namespace Cube.Functions.Tests;

public sealed class FirmwareVersionTests
{
    [Theory]
    [InlineData("v0.10.0", "v0.9.0")]
    [InlineData("v0.10.0", "v0.10.0-rc.1")]
    [InlineData("v0.10.0-rc.2", "v0.10.0-rc.1")]
    [InlineData("v0.10.0-rc.10", "v0.10.0-rc.2")]
    [InlineData("v0.10.0-rc.a", "v0.10.0-rc.1")]
    [InlineData("v0.10.0-3-gabc1234", "v0.10.0")]
    [InlineData("v0.10.0-dirty", "v0.10.0")]
    [InlineData("v0.11.0", "v0.10.0-3-gabc1234-dirty")]
    [InlineData("v1.0.0", "0.99.99")]
    public void Newer_sorts_after_older(string newer, string older)
    {
        var a = FirmwareVersion.Parse(newer)!;
        var b = FirmwareVersion.Parse(older)!;

        Assert.True(a > b, $"{newer} > {older}");
        Assert.True(b < a);
    }

    [Theory]
    [InlineData(null)]
    [InlineData("")]
    [InlineData("abc1234")]
    [InlineData("0.1")]
    [InlineData("v01.2.3")]
    [InlineData("v1.2.3-")]
    [InlineData("latest")]
    public void Not_a_version_is_null(string? text) => Assert.Null(FirmwareVersion.Parse(text));

    [Fact]
    public void Describe_builds_are_not_releases()
    {
        Assert.True(FirmwareVersion.Parse("v0.10.0")!.IsRelease);
        Assert.True(FirmwareVersion.Parse("v0.10.0-rc.1")!.IsRelease);
        Assert.False(FirmwareVersion.Parse("v0.10.0-2-gdeadbeef")!.IsRelease);
    }
}

public sealed class FirmwareCatalogTests
{
    [Fact]
    public void Sha_is_read_from_sha256sum_output()
    {
        var sums = $"{Sha('a')}  ./bluebox-cube-v0.10.0.bin\n{Sha('B')} *bluebox-cube-v0.10.0-app.bin\r\n";

        Assert.Equal(Sha('b'), FirmwareCatalog.ShaFor(sums, "bluebox-cube-v0.10.0-app.bin"));
        Assert.Equal(Sha('a'), FirmwareCatalog.ShaFor(sums, "bluebox-cube-v0.10.0.bin"));
        Assert.Null(FirmwareCatalog.ShaFor(sums, "bluebox-cube-v0.9.0-app.bin"));
    }

    [Fact]
    public async Task Prerelease_channel_offers_the_newest_release_with_an_app_image()
    {
        var fake = new FakeReleases(
            FakeReleases.Release("v0.9.0", prerelease: true, app: false),
            FakeReleases.Release("v0.11.0", prerelease: true),
            FakeReleases.Release("v0.10.0", prerelease: true),
            FakeReleases.Release("v0.12.0", prerelease: true, app: false));
        using var catalog = Catalog(fake);

        var offer = await catalog.LatestAsync(FirmwareVersion.Parse("v0.9.0"), FirmwareChannel.Prerelease, TestContext.Current.CancellationToken);

        Assert.NotNull(offer);
        Assert.Equal("v0.11.0", offer.Version);
        Assert.Equal(FakeReleases.Sha("v0.11.0"), offer.Sha256);
        Assert.Equal(FakeReleases.Image("v0.11.0").Length, offer.Size);
        Assert.Equal("Notes for v0.11.0", offer.Notes);
    }

    [Fact]
    public async Task Stable_channel_skips_prereleases()
    {
        using var catalog = Catalog(new FakeReleases(FakeReleases.Release("v1.0.0", prerelease: false), FakeReleases.Release("v1.1.0-rc.1", prerelease: true)));
        var ct = TestContext.Current.CancellationToken;

        Assert.Equal("v1.0.0", (await catalog.LatestAsync(FirmwareVersion.Parse("v0.9.0"), FirmwareChannel.Stable, ct))?.Version);
        Assert.Null(await catalog.LatestAsync(FirmwareVersion.Parse("v1.0.0"), FirmwareChannel.Stable, ct));
        Assert.Equal("v1.1.0-rc.1", (await catalog.LatestAsync(FirmwareVersion.Parse("v1.0.0"), FirmwareChannel.Prerelease, ct))?.Version);
    }

    [Fact]
    public async Task Up_to_date_or_newer_build_gets_nothing()
    {
        using var catalog = Catalog(new FakeReleases(FakeReleases.Release("v0.10.0", prerelease: true)));
        var ct = TestContext.Current.CancellationToken;

        Assert.Null(await catalog.LatestAsync(FirmwareVersion.Parse("v0.10.0"), FirmwareChannel.Prerelease, ct));
        Assert.Null(await catalog.LatestAsync(FirmwareVersion.Parse("v0.10.0-4-gabcdef1"), FirmwareChannel.Prerelease, ct));
        Assert.Equal("v0.10.0", (await catalog.LatestAsync(null, FirmwareChannel.Prerelease, ct))?.Version);
    }

    [Fact]
    public async Task Image_larger_than_an_ota_slot_is_refused()
    {
        var release = FakeReleases.Release("v0.10.0", prerelease: true) with { };
        var big = release with { Assets = [.. release.Assets.Select(a => a.Name.EndsWith("-app.bin", StringComparison.Ordinal) ? a with { Size = FirmwareOptions.MaxImageBytes + 1 } : a)] };
        using var catalog = Catalog(new FakeReleases(big));

        await Assert.ThrowsAsync<FirmwareReleaseUnusableException>(() => catalog.LatestAsync(null, FirmwareChannel.Prerelease, TestContext.Current.CancellationToken));
    }

    [Fact]
    public async Task Sums_that_disagree_with_github_digest_are_refused()
    {
        var release = FakeReleases.Release("v0.10.0", prerelease: true);
        var tampered = release with { Assets = [.. release.Assets.Select(a => a.Name.EndsWith("-app.bin", StringComparison.Ordinal) ? a with { Digest = "sha256:" + Sha('c') } : a)] };
        using var catalog = Catalog(new FakeReleases(tampered));

        await Assert.ThrowsAsync<FirmwareReleaseUnusableException>(() => catalog.LatestAsync(null, FirmwareChannel.Prerelease, TestContext.Current.CancellationToken));
    }

    [Fact]
    public async Task Release_without_any_sha_is_refused()
    {
        var release = FakeReleases.Release("v0.10.0", prerelease: true);
        var bare = release with { Assets = [.. release.Assets.Where(a => a.Name != FirmwareCatalog.SumsAsset).Select(a => a with { Digest = null })] };
        using var catalog = Catalog(new FakeReleases(bare));

        await Assert.ThrowsAsync<FirmwareReleaseUnusableException>(() => catalog.LatestAsync(null, FirmwareChannel.Prerelease, TestContext.Current.CancellationToken));
    }

    [Fact]
    public async Task Release_list_is_cached_for_the_configured_time()
    {
        var fake = new FakeReleases(FakeReleases.Release("v0.10.0", prerelease: true));
        var time = new ManualTime();
        using var catalog = Catalog(fake, time);
        var ct = TestContext.Current.CancellationToken;

        await catalog.LatestAsync(null, FirmwareChannel.Prerelease, ct);
        await catalog.FindAsync("v0.10.0", ct);
        time.Advance(TimeSpan.FromMinutes(4));
        await catalog.LatestAsync(null, FirmwareChannel.Prerelease, ct);
        Assert.Equal(1, fake.ListCalls);

        time.Advance(TimeSpan.FromMinutes(2));
        await catalog.LatestAsync(null, FirmwareChannel.Prerelease, ct);
        Assert.Equal(2, fake.ListCalls);
        Assert.Equal(1, fake.SumsDownloads);
    }

    [Fact]
    public async Task Sums_that_github_never_finishes_sending_time_out()
    {
        var fake = new FakeReleases(FakeReleases.Release("v0.10.0", prerelease: true)) { SumsBody = () => new BrokenStream(BrokenStream.Mode.Stall) };
        using var catalog = Catalog(fake, options: new FirmwareOptions { GitHubTimeout = TimeSpan.FromMilliseconds(200) });

        var check = catalog.LatestAsync(null, FirmwareChannel.Prerelease, TestContext.Current.CancellationToken);

        await Assert.ThrowsAsync<FirmwareSourceException>(() => check.WaitAsync(TimeSpan.FromSeconds(10), TestContext.Current.CancellationToken));
    }

    internal static FirmwareCatalog Catalog(IFirmwareReleases releases, TimeProvider? time = null, FirmwareOptions? options = null) =>
        new(releases, Options.Create(options ?? new FirmwareOptions()), time ?? new ManualTime(), NullLogger<FirmwareCatalog>.Instance);

    internal static string Sha(char c) => new(char.ToLowerInvariant(c), 64);
}

public sealed class FirmwareFunctionsTests
{
    private const string DeviceId = "cube-a1b2c3d4e5f6";

    private static readonly JsonSerializerOptions Web = new(JsonSerializerDefaults.Web);

    private static readonly string Key = Convert.ToBase64String(Enumerable.Range(1, 32).Select(i => (byte)i).ToArray());

    [Fact]
    public async Task Check_without_a_key_is_401()
    {
        var result = await Functions(new FakeReleases()).Check(Request(key: null), DeviceId, TestContext.Current.CancellationToken);

        Assert.Equal(401, Status(result));
    }

    [Fact]
    public async Task Check_with_another_cubes_key_is_403()
    {
        var other = Convert.ToBase64String(new byte[32]);

        var result = await Functions(new FakeReleases()).Check(Request(key: other), DeviceId, TestContext.Current.CancellationToken);

        Assert.Equal(403, Status(result));
    }

    [Fact]
    public async Task Check_for_a_cube_not_yet_approved_is_403()
    {
        var pending = new DeviceRecord { RowKey = DeviceId, PendingKeyHash = DeviceHello.Hash(Key) };

        var result = await Functions(new FakeReleases(), pending).Check(Request(), DeviceId, TestContext.Current.CancellationToken);

        Assert.Equal(403, Status(result));
    }

    [Fact]
    public async Task Check_with_a_bad_device_id_or_channel_is_400()
    {
        var ct = TestContext.Current.CancellationToken;
        var functions = Functions(new FakeReleases());

        Assert.Equal(400, Status(await functions.Check(Request(), "cube-XYZ", ct)));
        Assert.Equal(400, Status(await functions.Check(Request("?current=v0.9.0&channel=nightly"), DeviceId, ct)));
    }

    [Fact]
    public async Task Check_answers_in_the_contract_shape()
    {
        var fake = new FakeReleases(FakeReleases.Release("v0.11.0", prerelease: true));

        var result = await Functions(fake).Check(Request("?current=v0.10.0&channel=prerelease"), DeviceId, TestContext.Current.CancellationToken);

        var ok = Assert.IsType<OkObjectResult>(result);
        var actual = JsonNode.Parse(JsonSerializer.Serialize(ok.Value, Web))!.AsObject();
        var example = JsonNode.Parse(File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "contracts", "firmware", "update-available.json")))!.AsObject();
        Assert.Equal(example.Select(p => p.Key).Order(StringComparer.Ordinal), actual.Select(p => p.Key).Order(StringComparer.Ordinal));
        Assert.Equal("v0.11.0", (string?)actual["version"]);
        Assert.Equal(FakeReleases.Sha("v0.11.0"), (string?)actual["sha256"]);
        Assert.Equal($"/api/devices/{DeviceId}/firmware/v0.11.0/image", (string?)actual["image"]);
    }

    [Fact]
    public async Task Check_when_up_to_date_is_204()
    {
        var result = await Functions(new FakeReleases(FakeReleases.Release("v0.11.0", prerelease: true))).Check(Request("?current=v0.11.0&channel=prerelease"), DeviceId, TestContext.Current.CancellationToken);

        Assert.IsType<NoContentResult>(result);
    }

    [Fact]
    public async Task Check_accepts_a_current_version_without_the_v_prefix()
    {
        var result = await Functions(new FakeReleases(FakeReleases.Release("v0.11.0", prerelease: true))).Check(Request("?current=0.11.0&channel=prerelease"), DeviceId, TestContext.Current.CancellationToken);

        Assert.IsType<NoContentResult>(result);
    }

    [Fact]
    public async Task Check_defaults_to_the_stable_channel()
    {
        var result = await Functions(new FakeReleases(FakeReleases.Release("v0.11.0", prerelease: true))).Check(Request("?current=v0.10.0"), DeviceId, TestContext.Current.CancellationToken);

        Assert.IsType<NoContentResult>(result);
    }

    [Fact]
    public async Task Github_failure_is_502_and_missing_configuration_503()
    {
        var ct = TestContext.Current.CancellationToken;

        Assert.Equal(502, Status(await Functions(new FakeReleases { Fail = new HttpRequestException("boom") }).Check(Request(), DeviceId, ct)));
        Assert.Equal(503, Status(await Functions(new FakeReleases { Fail = new FirmwareNotConfiguredException("no installation") }).Check(Request(), DeviceId, ct)));
    }

    [Fact]
    public async Task Image_streams_the_app_asset()
    {
        var fake = new FakeReleases(FakeReleases.Release("v0.11.0", prerelease: true));
        var request = Request();

        var result = await Functions(fake).Image(request, DeviceId, "v0.11.0", TestContext.Current.CancellationToken);

        Assert.IsType<EmptyResult>(result);
        var response = request.HttpContext.Response;
        Assert.Equal(200, response.StatusCode);
        Assert.Equal("application/octet-stream", response.ContentType);
        Assert.Equal(FakeReleases.Image("v0.11.0").Length, response.ContentLength);
        Assert.Equal(FakeReleases.Image("v0.11.0"), ((MemoryStream)response.Body).ToArray());
    }

    [Fact]
    public async Task Image_that_github_drops_before_the_first_byte_is_a_json_502()
    {
        var fake = new FakeReleases(FakeReleases.Release("v0.11.0", prerelease: true)) { ImageBody = () => new BrokenStream(BrokenStream.Mode.Drop) };
        var request = Request();

        var result = await Functions(fake).Image(request, DeviceId, "v0.11.0", TestContext.Current.CancellationToken);

        Assert.Equal(502, Status(result));
        var response = request.HttpContext.Response;
        Assert.Null(response.ContentType);
        Assert.Null(response.ContentLength);
        Assert.False(response.Headers.ContainsKey("Cache-Control"));
        Assert.Equal(0, response.Body.Length);
    }

    [Fact]
    public async Task Image_that_github_stops_sending_times_out()
    {
        var fake = new FakeReleases(FakeReleases.Release("v0.11.0", prerelease: true)) { ImageBody = () => new BrokenStream(BrokenStream.Mode.Stall) };
        var request = Request();
        var options = new FirmwareOptions { ImageIdleTimeout = TimeSpan.FromMilliseconds(200) };

        var download = Functions(fake, options: options).Image(request, DeviceId, "v0.11.0", TestContext.Current.CancellationToken);

        Assert.Equal(502, Status(await download.WaitAsync(TimeSpan.FromSeconds(10), TestContext.Current.CancellationToken)));
    }

    [Fact]
    public async Task Image_that_github_trickles_is_cut_at_the_transfer_deadline()
    {
        var fake = new FakeReleases(FakeReleases.Release("v0.11.0", prerelease: true)) { ImageBody = () => new BrokenStream(BrokenStream.Mode.Trickle) };
        var request = Request();
        var options = new FirmwareOptions { ImageIdleTimeout = TimeSpan.FromSeconds(5), ImageTimeout = TimeSpan.FromMilliseconds(300) };

        var download = Functions(fake, options: options).Image(request, DeviceId, "v0.11.0", TestContext.Current.CancellationToken);

        Assert.Equal(502, Status(await download.WaitAsync(TimeSpan.FromSeconds(10), TestContext.Current.CancellationToken)));
    }

    [Fact]
    public async Task Image_forwards_a_range()
    {
        var fake = new FakeReleases(FakeReleases.Release("v0.11.0", prerelease: true));
        var request = Request();
        request.Headers.Range = "bytes=10-";

        await Functions(fake).Image(request, DeviceId, "v0.11.0", TestContext.Current.CancellationToken);

        Assert.Equal("bytes=10-", fake.LastRange);
        Assert.Equal(206, request.HttpContext.Response.StatusCode);
        Assert.Equal(FakeReleases.Image("v0.11.0")[10..], ((MemoryStream)request.HttpContext.Response.Body).ToArray());
        Assert.StartsWith("bytes 10-", request.HttpContext.Response.Headers.ContentRange.ToString(), StringComparison.Ordinal);
    }

    [Fact]
    public async Task Image_of_an_unknown_version_is_404()
    {
        var ct = TestContext.Current.CancellationToken;
        var functions = Functions(new FakeReleases(FakeReleases.Release("v0.11.0", prerelease: true), FakeReleases.Release("v0.9.0", prerelease: true, app: false)));

        Assert.Equal(404, Status(await functions.Image(Request(), DeviceId, "v0.12.0", ct)));
        Assert.Equal(404, Status(await functions.Image(Request(), DeviceId, "v0.9.0", ct)));
        Assert.Equal(404, Status(await functions.Image(Request(), DeviceId, "..", ct)));
    }

    [Fact]
    public async Task Image_needs_the_device_key()
    {
        var fake = new FakeReleases(FakeReleases.Release("v0.11.0", prerelease: true));

        var result = await Functions(fake).Image(Request(key: Convert.ToBase64String(new byte[32])), DeviceId, "v0.11.0", TestContext.Current.CancellationToken);

        Assert.Equal(403, Status(result));
        Assert.Equal(0, fake.ImageDownloads);
    }

    private static FirmwareFunctions Functions(FakeReleases releases, DeviceRecord? device = null, FirmwareOptions? options = null)
    {
        device ??= new DeviceRecord { RowKey = DeviceId, HubRegistered = true, KeyHash = DeviceHello.Hash(Key) };
        options ??= new FirmwareOptions();
        return new FirmwareFunctions(new FakeDevices(device), FirmwareCatalogTests.Catalog(releases, options: options), releases, Options.Create(options), NullLogger<FirmwareFunctions>.Instance);
    }

    private static HttpRequest Request(string query = "?current=v0.10.0&channel=prerelease", string? key = "")
    {
        var context = new DefaultHttpContext();
        context.Request.QueryString = new QueryString(query);
        context.Response.Body = new MemoryStream();
        var header = key == string.Empty ? Key : key;
        if (header is not null)
        {
            context.Request.Headers[FirmwareFunctions.KeyHeader] = header;
        }

        return context.Request;
    }

    private static int? Status(IActionResult result) => result switch
    {
        ObjectResult o => o.StatusCode,
        StatusCodeResult s => s.StatusCode,
        _ => null,
    };

    private sealed class FakeDevices(DeviceRecord device) : IDeviceRecords
    {
        public Task<DeviceRecord?> GetAsync(string deviceId, CancellationToken ct) =>
            Task.FromResult(deviceId == device.DeviceId ? device : null);
    }
}

public sealed class GitHubReleaseClientTests
{
    [Fact]
    public async Task Lists_published_version_tags_with_assets()
    {
        var handler = new Handler(_ => new HttpResponseMessage(HttpStatusCode.OK)
        {
            Content = new StringContent("""
                [
                  {"tag_name":"v0.11.0","draft":false,"prerelease":true,"body":"n","assets":[{"id":7,"name":"bluebox-cube-v0.11.0-app.bin","size":1024,"digest":"sha256:ab"}]},
                  {"tag_name":"v0.12.0","draft":true,"prerelease":true,"body":null,"assets":[]},
                  {"tag_name":"nightly","draft":false,"prerelease":true,"body":null,"assets":[]}
                ]
                """, Encoding.UTF8, "application/json"),
        });
        var client = Client(handler);

        var releases = await client.ListAsync(TestContext.Current.CancellationToken);

        var release = Assert.Single(releases);
        Assert.Equal("v0.11.0", release.Tag);
        Assert.True(release.Prerelease);
        Assert.Equal(new ReleaseAsset(7, "bluebox-cube-v0.11.0-app.bin", 1024, "sha256:ab"), Assert.Single(release.Assets));
        var request = Assert.Single(handler.Requests);
        Assert.Equal("https://api.github.com/repos/pawel-siwek/bluebox-cube/releases?per_page=100", request.RequestUri!.ToString());
        Assert.Equal("Bearer", request.Headers.Authorization?.Scheme);
        Assert.Equal("installation-token", request.Headers.Authorization?.Parameter);
    }

    [Fact]
    public async Task Follows_the_next_page_until_the_last()
    {
        const string page2 = "https://api.github.com/repositories/42/releases?per_page=100&page=2";
        var prereleases = string.Join(",", Enumerable.Range(1, 100).Select(i => $$"""{"tag_name":"v0.11.0-rc.{{i}}","draft":false,"prerelease":true,"body":null,"assets":[]}"""));
        var handler = new Handler(request => request.RequestUri!.ToString() == page2
            ? Page("""[{"tag_name":"v0.10.0","draft":false,"prerelease":false,"body":null,"assets":[]}]""", $"""<https://api.github.com/repositories/42/releases?per_page=100&page=1>; rel="prev", <https://api.github.com/repositories/42/releases?per_page=100&page=1>; rel="first" """)
            : Page($"[{prereleases}]", $"""<{page2}>; rel="next", <{page2}>; rel="last" """));

        var releases = await Client(handler).ListAsync(TestContext.Current.CancellationToken);

        Assert.Equal(101, releases.Count);
        Assert.Contains(releases, r => r.Tag == "v0.10.0" && !r.Prerelease);
        Assert.Equal(2, handler.Requests.Count);
        Assert.Equal(page2, handler.Requests[1].RequestUri!.ToString());
        Assert.Equal("installation-token", handler.Requests[1].Headers.Authorization?.Parameter);
    }

    [Fact]
    public async Task Stops_after_the_page_limit()
    {
        var page = 0;
        var handler = new Handler(_ => Page(
            """[{"tag_name":"v0.11.0-rc.1","draft":false,"prerelease":true,"body":null,"assets":[]}]""",
            $"""<https://api.github.com/repositories/42/releases?per_page=100&page={Interlocked.Increment(ref page) + 1}>; rel="next" """));

        var releases = await Client(handler).ListAsync(TestContext.Current.CancellationToken);

        Assert.Equal(GitHubReleaseClient.MaxPages, handler.Requests.Count);
        Assert.Equal(GitHubReleaseClient.MaxPages, releases.Count);
    }

    [Theory]
    [InlineData("http://api.github.com/repositories/42/releases?page=2")]
    [InlineData("https://example.com/repositories/42/releases?page=2")]
    [InlineData("/repositories/42/releases?page=2")]
    public async Task Next_page_off_the_github_api_is_not_followed(string next)
    {
        var handler = new Handler(_ => Page("[]", $"""<{next}>; rel="next" """));

        await Assert.ThrowsAsync<FirmwareSourceException>(() => Client(handler).ListAsync(TestContext.Current.CancellationToken));
        Assert.Single(handler.Requests);
    }

    [Fact]
    public async Task Release_list_that_github_never_finishes_sending_times_out()
    {
        var handler = new Handler(_ => new HttpResponseMessage(HttpStatusCode.OK) { Content = new StreamContent(new BrokenStream(BrokenStream.Mode.Stall)) });
        var client = new GitHubReleaseClient(new Factory(handler), Options.Create(new FirmwareOptions { GitHubTimeout = TimeSpan.FromMilliseconds(200) }), _ => Task.FromResult("t"));

        var list = client.ListAsync(TestContext.Current.CancellationToken);

        await Assert.ThrowsAsync<FirmwareSourceException>(() => list.WaitAsync(TimeSpan.FromSeconds(10), TestContext.Current.CancellationToken));
    }

    [Fact]
    public async Task Tags_without_the_v_prefix_are_not_releases()
    {
        var handler = new Handler(_ => new HttpResponseMessage(HttpStatusCode.OK)
        {
            Content = new StringContent("""
                [
                  {"tag_name":"0.12.0","draft":false,"prerelease":false,"body":null,"assets":[{"id":8,"name":"bluebox-cube-0.12.0-app.bin","size":1024,"digest":"sha256:ab"}]},
                  {"tag_name":"V0.12.0","draft":false,"prerelease":false,"body":null,"assets":[{"id":9,"name":"bluebox-cube-V0.12.0-app.bin","size":1024,"digest":"sha256:ab"}]},
                  {"tag_name":"v0.11.0","draft":false,"prerelease":false,"body":null,"assets":[{"id":7,"name":"bluebox-cube-v0.11.0-app.bin","size":1024,"digest":"sha256:ab"}]}
                ]
                """, Encoding.UTF8, "application/json"),
        });

        var releases = await Client(handler).ListAsync(TestContext.Current.CancellationToken);

        Assert.Equal("v0.11.0", Assert.Single(releases).Tag);
    }

    [Fact]
    public async Task Asset_is_requested_as_octet_stream_with_the_range()
    {
        var handler = new Handler(_ => new HttpResponseMessage(HttpStatusCode.OK) { Content = new ByteArrayContent([1, 2, 3]) });

        using var response = await Client(handler).OpenAssetAsync(7, "bytes=100-", TestContext.Current.CancellationToken);

        var request = Assert.Single(handler.Requests);
        Assert.Equal("https://api.github.com/repos/pawel-siwek/bluebox-cube/releases/assets/7", request.RequestUri!.ToString());
        Assert.Equal("application/octet-stream", Assert.Single(request.Headers.Accept).MediaType);
        Assert.Equal("bytes=100-", request.Headers.Range?.ToString());
    }

    [Fact]
    public async Task Github_error_listing_releases_throws()
    {
        var client = Client(new Handler(_ => new HttpResponseMessage(HttpStatusCode.NotFound)));

        await Assert.ThrowsAsync<FirmwareSourceException>(() => client.ListAsync(TestContext.Current.CancellationToken));
    }

    [Theory]
    [InlineData("")]
    [InlineData("owner")]
    [InlineData("owner/repo/extra")]
    [InlineData("owner/re po")]
    [InlineData("../repo")]
    public async Task Repository_must_be_owner_slash_repo(string repository)
    {
        var client = new GitHubReleaseClient(new Factory(new Handler(_ => new HttpResponseMessage(HttpStatusCode.OK))), Options.Create(new FirmwareOptions { Repository = repository }), _ => Task.FromResult("t"));

        await Assert.ThrowsAsync<FirmwareNotConfiguredException>(() => client.ListAsync(TestContext.Current.CancellationToken));
    }

    private static HttpResponseMessage Page(string json, string link)
    {
        var response = new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent(json, Encoding.UTF8, "application/json") };
        response.Headers.TryAddWithoutValidation("Link", link.Trim());
        return response;
    }

    private static GitHubReleaseClient Client(Handler handler) =>
        new(new Factory(handler), Options.Create(new FirmwareOptions()), _ => Task.FromResult("installation-token"));

    private sealed class Handler(Func<HttpRequestMessage, HttpResponseMessage> respond) : HttpMessageHandler
    {
        public List<HttpRequestMessage> Requests { get; } = [];

        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
        {
            Requests.Add(request);
            return Task.FromResult(respond(request));
        }
    }

    private sealed class Factory(HttpMessageHandler handler) : IHttpClientFactory
    {
        public HttpClient CreateClient(string name) => new(handler, disposeHandler: false);
    }
}

/// <summary>Synthetic releases: each has an app image, a merged image and SHA256SUMS, as release.yml makes them.</summary>
internal sealed class FakeReleases(params FirmwareRelease[] releases) : IFirmwareReleases
{
    private static long nextId = 1000;

    public Exception? Fail { get; init; }

    public int ListCalls { get; private set; }

    public int SumsDownloads { get; private set; }

    public int ImageDownloads { get; private set; }

    public string? LastRange { get; private set; }

    /// <summary>Replaces the image body (full downloads only); its length is still announced as the image's.</summary>
    public Func<Stream>? ImageBody { get; init; }

    /// <summary>Replaces the SHA256SUMS body.</summary>
    public Func<Stream>? SumsBody { get; init; }

    public static byte[] Image(string tag) => Encoding.ASCII.GetBytes(string.Concat(Enumerable.Repeat($"image {tag};", 200)));

    public static FirmwareRelease Release(string tag, bool prerelease, bool app = true)
    {
        var assets = new List<ReleaseAsset> { new(Interlocked.Increment(ref nextId), $"bluebox-cube-{tag}.bin", 4096, null) };
        if (app)
        {
            var image = Image(tag);
            assets.Add(new ReleaseAsset(Interlocked.Increment(ref nextId), FirmwareCatalog.AppAssetName(tag), image.Length, "sha256:" + Hex(image)));
            assets.Add(new ReleaseAsset(Interlocked.Increment(ref nextId), FirmwareCatalog.SumsAsset, 200, null));
        }

        return new FirmwareRelease(tag, FirmwareVersion.Parse(tag)!, prerelease, $"Notes for **{tag}**", assets);
    }

    public static string Sha(string tag) => Hex(Image(tag));

    public Task<IReadOnlyList<FirmwareRelease>> ListAsync(CancellationToken ct)
    {
        ListCalls++;
        return Fail is null ? Task.FromResult<IReadOnlyList<FirmwareRelease>>(releases) : Task.FromException<IReadOnlyList<FirmwareRelease>>(Fail);
    }

    public Task<HttpResponseMessage> OpenAssetAsync(long assetId, string? range, CancellationToken ct)
    {
        foreach (var release in releases)
        {
            var asset = release.Assets.FirstOrDefault(a => a.Id == assetId);
            if (asset is null)
            {
                continue;
            }

            if (asset.Name == FirmwareCatalog.SumsAsset)
            {
                SumsDownloads++;
                if (SumsBody is not null)
                {
                    return Task.FromResult(new HttpResponseMessage(HttpStatusCode.OK) { Content = new StreamContent(SumsBody()) });
                }

                var text = $"{new string('0', 64)}  ./bluebox-cube-{release.Tag}.bin\n{Sha(release.Tag)}  ./{FirmwareCatalog.AppAssetName(release.Tag)}\n";
                return Task.FromResult(new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent(text) });
            }

            ImageDownloads++;
            LastRange = range;
            var image = Image(release.Tag);
            if (range is not null)
            {
                var from = int.Parse(range["bytes=".Length..].TrimEnd('-'), System.Globalization.CultureInfo.InvariantCulture);
                var content = new ByteArrayContent(image[from..]);
                content.Headers.ContentRange = new System.Net.Http.Headers.ContentRangeHeaderValue(from, image.Length - 1, image.Length);
                return Task.FromResult(new HttpResponseMessage(HttpStatusCode.PartialContent) { Content = content });
            }

            if (ImageBody is not null)
            {
                var stream = new StreamContent(ImageBody());
                stream.Headers.ContentLength = image.Length;
                return Task.FromResult(new HttpResponseMessage(HttpStatusCode.OK) { Content = stream });
            }

            return Task.FromResult(new HttpResponseMessage(HttpStatusCode.OK) { Content = new ByteArrayContent(image) });
        }

        return Task.FromResult(new HttpResponseMessage(HttpStatusCode.NotFound));
    }

    private static string Hex(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
}

/// <summary>A body GitHub does not deliver: dropped on the first read, stalled until cancelled, or one byte every 20 ms.</summary>
internal sealed class BrokenStream(BrokenStream.Mode mode) : Stream
{
    public enum Mode
    {
        Drop,
        Stall,
        Trickle,
    }

    public override bool CanRead => true;

    public override bool CanSeek => false;

    public override bool CanWrite => false;

    public override long Length => throw new NotSupportedException();

    public override long Position { get => throw new NotSupportedException(); set => throw new NotSupportedException(); }

    public override async ValueTask<int> ReadAsync(Memory<byte> buffer, CancellationToken cancellationToken = default)
    {
        switch (mode)
        {
            case Mode.Drop:
                throw new IOException("The response ended prematurely.");
            case Mode.Trickle:
                await Task.Delay(20, cancellationToken);
                buffer.Span[0] = (byte)'i';
                return 1;
            default:
                await Task.Delay(Timeout.Infinite, cancellationToken);
                return 0;
        }
    }

    public override Task<int> ReadAsync(byte[] buffer, int offset, int count, CancellationToken cancellationToken) =>
        ReadAsync(buffer.AsMemory(offset, count), cancellationToken).AsTask();

    public override int Read(byte[] buffer, int offset, int count) => throw new NotSupportedException();

    public override void Flush()
    {
    }

    public override long Seek(long offset, SeekOrigin origin) => throw new NotSupportedException();

    public override void SetLength(long value) => throw new NotSupportedException();

    public override void Write(byte[] buffer, int offset, int count) => throw new NotSupportedException();
}

internal sealed class ManualTime : TimeProvider
{
    private readonly object gate = new();
    private readonly List<ManualTimer> timers = [];
    private DateTimeOffset now = new(2026, 11, 9, 3, 0, 0, TimeSpan.Zero);

    public override DateTimeOffset GetUtcNow()
    {
        lock (gate)
        {
            return now;
        }
    }

    public override ITimer CreateTimer(TimerCallback callback, object? state, TimeSpan dueTime, TimeSpan period)
    {
        var timer = new ManualTimer(this, callback, state);
        lock (gate)
        {
            timers.Add(timer);
            timer.ChangeLocked(dueTime, period);
        }

        return timer;
    }

    public void Advance(TimeSpan by)
    {
        DateTimeOffset target;
        lock (gate)
        {
            target = now + by;
        }

        while (true)
        {
            Action? callback;
            lock (gate)
            {
                var next = timers
                    .Where(timer => timer.DueAt is not null && timer.DueAt <= target)
                    .MinBy(timer => timer.DueAt);
                if (next is null)
                {
                    now = target;
                    return;
                }

                now = next.DueAt!.Value;
                callback = next.FireLocked();
            }

            callback?.Invoke();
        }
    }

    private void Change(ManualTimer timer, TimeSpan dueTime, TimeSpan period)
    {
        lock (gate)
        {
            timer.ChangeLocked(dueTime, period);
        }
    }

    private void Remove(ManualTimer timer)
    {
        lock (gate)
        {
            timers.Remove(timer);
            timer.DisposeLocked();
        }
    }

    private sealed class ManualTimer(ManualTime owner, TimerCallback callback, object? state) : ITimer
    {
        private TimeSpan period;
        private bool disposed;

        public DateTimeOffset? DueAt { get; private set; }

        public bool Change(TimeSpan dueTime, TimeSpan period)
        {
            owner.Change(this, dueTime, period);
            return !disposed;
        }

        public void Dispose() => owner.Remove(this);

        public ValueTask DisposeAsync()
        {
            Dispose();
            return ValueTask.CompletedTask;
        }

        public void ChangeLocked(TimeSpan dueTime, TimeSpan timerPeriod)
        {
            if (disposed)
            {
                return;
            }

            period = timerPeriod;
            DueAt = dueTime == Timeout.InfiniteTimeSpan ? null : owner.now + dueTime;
        }

        public Action? FireLocked()
        {
            if (period > TimeSpan.Zero && DueAt is { } due)
            {
                DueAt = due + period;
            }
            else
            {
                DueAt = null;
            }

            return () => callback(state);
        }

        public void DisposeLocked()
        {
            disposed = true;
            DueAt = null;
        }
    }
}
