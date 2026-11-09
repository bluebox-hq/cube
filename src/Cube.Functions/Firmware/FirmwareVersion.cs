using System.Globalization;
using System.Text.RegularExpressions;

namespace Cube.Functions.Firmware;

/// <summary>
/// A firmware version: a release tag <c>vX.Y.Z[-pre]</c> (SemVer 2 precedence), or a development build
/// named by <c>git describe</c> (<c>vX.Y.Z-3-gabc1234[-dirty]</c>), which sorts after its tag and before
/// anything newer.
/// </summary>
public sealed partial record FirmwareVersion(int Major, int Minor, int Patch, string? Prerelease, bool AfterTag) : IComparable<FirmwareVersion>
{
    public static FirmwareVersion? Parse(string? text)
    {
        if (string.IsNullOrWhiteSpace(text) || text.Length > 64)
        {
            return null;
        }

        var value = text.Trim();
        var afterTag = false;
        var describe = Describe().Match(value);
        if (describe.Success && describe.Length > 0)
        {
            value = value[..describe.Index];
            afterTag = true;
        }

        var m = Release().Match(value);
        if (!m.Success)
        {
            return null;
        }

        return new FirmwareVersion(
            int.Parse(m.Groups["major"].Value, CultureInfo.InvariantCulture),
            int.Parse(m.Groups["minor"].Value, CultureInfo.InvariantCulture),
            int.Parse(m.Groups["patch"].Value, CultureInfo.InvariantCulture),
            m.Groups["pre"].Success ? m.Groups["pre"].Value : null,
            afterTag);
    }

    /// <summary>A published release tag (not a development build).</summary>
    public bool IsRelease => !AfterTag;

    public int CompareTo(FirmwareVersion? other)
    {
        if (other is null)
        {
            return 1;
        }

        var c = (Major, Minor, Patch).CompareTo((other.Major, other.Minor, other.Patch));
        if (c != 0)
        {
            return c;
        }

        c = ComparePrerelease(Prerelease, other.Prerelease);
        return c != 0 ? c : AfterTag.CompareTo(other.AfterTag);
    }

    public static bool operator >(FirmwareVersion? a, FirmwareVersion? b) => Compare(a, b) > 0;

    public static bool operator <(FirmwareVersion? a, FirmwareVersion? b) => Compare(a, b) < 0;

    public static bool operator >=(FirmwareVersion? a, FirmwareVersion? b) => Compare(a, b) >= 0;

    public static bool operator <=(FirmwareVersion? a, FirmwareVersion? b) => Compare(a, b) <= 0;

    public override string ToString() => $"v{Major}.{Minor}.{Patch}{(Prerelease is null ? string.Empty : "-" + Prerelease)}{(AfterTag ? "+build" : string.Empty)}";

    private static int Compare(FirmwareVersion? a, FirmwareVersion? b) => a is null ? (b is null ? 0 : -1) : a.CompareTo(b);

    /// <summary>SemVer 2 §11: a pre-release sorts before its release; identifiers compare numerically or by ordinal.</summary>
    private static int ComparePrerelease(string? a, string? b)
    {
        if (a is null || b is null)
        {
            return a is null ? (b is null ? 0 : 1) : -1;
        }

        var x = a.Split('.');
        var y = b.Split('.');
        for (var i = 0; i < Math.Min(x.Length, y.Length); i++)
        {
            var xNumeric = long.TryParse(x[i], NumberStyles.None, CultureInfo.InvariantCulture, out var xn);
            var yNumeric = long.TryParse(y[i], NumberStyles.None, CultureInfo.InvariantCulture, out var yn);
            var c = (xNumeric, yNumeric) switch
            {
                (true, true) => xn.CompareTo(yn),
                (true, false) => -1,
                (false, true) => 1,
                _ => string.CompareOrdinal(x[i], y[i]),
            };
            if (c != 0)
            {
                return c;
            }
        }

        return x.Length.CompareTo(y.Length);
    }

    [GeneratedRegex(@"^v?(?<major>0|[1-9]\d{0,5})\.(?<minor>0|[1-9]\d{0,5})\.(?<patch>0|[1-9]\d{0,5})(?:-(?<pre>[0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?$")]
    private static partial Regex Release();

    /// <summary><c>git describe --tags --dirty</c>: <c>-&lt;commits&gt;-g&lt;sha&gt;</c>, optionally <c>-dirty</c>; or only <c>-dirty</c> on a tagged commit.</summary>
    [GeneratedRegex(@"(?:-\d+-g[0-9a-f]{4,40})?(?:-dirty)?$")]
    private static partial Regex Describe();
}
