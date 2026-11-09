using Cube.Functions.Functions;
using Cube.Functions.Infrastructure;
using Xunit;

namespace Cube.Functions.Tests;

public sealed class LastGoodCacheTests
{
    private static readonly DateTimeOffset T0 = new(2026, 11, 9, 12, 0, 0, TimeSpan.Zero);

    private static DeviceRecord Paired() => new()
    {
        RowKey = "cube-0123456789ab",
        OwnerId = "00000000-0000-0000-0000-00000000000a",
        OwnerLogin = "owner-a",
        GitHubInstallationId = 1001,
        BlueboxWorkspaceId = "ws-a",
    };

    [Fact]
    public void A_failed_read_falls_back_to_the_last_good_snapshot_with_its_time()
    {
        var cache = new LastGoodCache();
        cache.Remember(Paired(), "github", "snapshot-a", T0);

        Assert.True(cache.TryGet<string>(Paired(), "github", out var value, out var at));
        Assert.Equal("snapshot-a", value);
        Assert.Equal(T0, at);
        Assert.False(cache.TryGet<string>(Paired(), "bluebox", out _, out _));
    }

    // A cube that changes hands (PairingFunctions.ClaimAsync) or is re-paired to another installation,
    // login or workspace must never show the previous pairing's data when a source fails.
    public static TheoryData<string> PairingChanges => ["owner", "login", "installation", "workspace"];

    [Theory]
    [MemberData(nameof(PairingChanges))]
    public void A_new_pairing_never_sees_the_previous_pairings_snapshot(string change)
    {
        var cache = new LastGoodCache();
        cache.Remember(Paired(), "bluebox", "previous-owner-data", T0);

        var repaired = Paired();
        switch (change)
        {
            case "owner": repaired.OwnerId = "00000000-0000-0000-0000-00000000000b"; break;
            case "login": repaired.OwnerLogin = "owner-b"; break;
            case "installation": repaired.GitHubInstallationId = 2002; break;
            case "workspace": repaired.BlueboxWorkspaceId = "ws-b"; break;
        }

        Assert.False(cache.TryGet<string>(repaired, "bluebox", out _, out _));
    }

    [Fact]
    public void A_slower_older_read_does_not_replace_a_newer_one()
    {
        var cache = new LastGoodCache();
        cache.Remember(Paired(), "github", "newer", T0.AddMinutes(1));
        cache.Remember(Paired(), "github", "older", T0);

        Assert.True(cache.TryGet<string>(Paired(), "github", out var value, out var at));
        Assert.Equal("newer", value);
        Assert.Equal(T0.AddMinutes(1), at);
    }
}
