using System.Net;
using System.Security.Cryptography;
using Azure;
using Cube.Functions.Pairing;
using Cube.Functions.Sources;
using Octokit;
using Xunit;

namespace Cube.Functions.Tests;

public sealed class PairingErrorsTests
{
    private const long Installation = 4242;

    [Fact]
    public void Missing_app_id_is_named_instead_of_bad_credentials()
    {
        using var rsa = RSA.Create(2048);
        using var auth = new GitHubAppAuth(" ", rsa.ExportRSAPrivateKeyPem());

        var e = Assert.Throws<GitHubAppNotConfiguredException>(() => auth.CreateAppJwt(DateTimeOffset.UtcNow));

        var (status, message) = PairingErrors.Describe(e, Installation);
        Assert.Equal(503, status);
        Assert.Contains("GitHub__AppId", message, StringComparison.Ordinal);
    }

    [Fact]
    public void Rejected_app_credentials_point_at_app_id_and_key()
    {
        var (status, message) = PairingErrors.Describe(new AuthorizationException(HttpStatusCode.Unauthorized, null), Installation);

        Assert.Equal(503, status);
        Assert.Contains("App ID", message, StringComparison.Ordinal);
        Assert.Contains("private key", message, StringComparison.Ordinal);
    }

    [Fact]
    public void Unknown_installation_says_which_number_to_use()
    {
        var (status, message) = PairingErrors.Describe(new NotFoundException("Not Found", HttpStatusCode.NotFound), Installation);

        Assert.Equal(400, status);
        Assert.Contains("4242", message, StringComparison.Ordinal);
        Assert.Contains("not the App ID", message, StringComparison.Ordinal);
    }

    [Fact]
    public void Missing_azure_role_asks_to_wait_or_redeploy()
    {
        var (status, message) = PairingErrors.Describe(new RequestFailedException(403, "Caller is not authorized to perform action on resource."), Installation);

        Assert.Equal(503, status);
        Assert.Contains("role", message, StringComparison.Ordinal);
    }

    [Fact]
    public void Details_of_an_unexpected_failure_stay_out_of_the_answer()
    {
        var (status, message) = PairingErrors.Describe(new InvalidOperationException("secret-looking detail 0123456789abcdef"), Installation);

        Assert.Equal(500, status);
        Assert.DoesNotContain("0123456789abcdef", message, StringComparison.Ordinal);
    }
}
