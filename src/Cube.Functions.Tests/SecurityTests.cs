using System.Security.Cryptography;
using System.Text;
using Cube.Functions.Functions;
using Cube.Functions.Pairing;
using Cube.Functions.Sources;
using Xunit;

namespace Cube.Functions.Tests;

public sealed class SecurityTests
{
    [Fact]
    public void Webhook_signature_must_match_body_and_secret()
    {
        const string secret = "s3cret";
        const string body = """{"action":"opened"}""";
        var good = "sha256=" + Convert.ToHexString(HMACSHA256.HashData(Encoding.UTF8.GetBytes(secret), Encoding.UTF8.GetBytes(body))).ToLowerInvariant();

        Assert.True(GitHubWebhook.VerifySignature(secret, body, good));
        Assert.False(GitHubWebhook.VerifySignature(secret, body + " ", good));
        Assert.False(GitHubWebhook.VerifySignature("other", body, good));
        Assert.False(GitHubWebhook.VerifySignature(secret, body, null));
        Assert.False(GitHubWebhook.VerifySignature(secret, body, "sha1=abc"));
    }

    [Fact]
    public void Pairing_code_is_six_unambiguous_characters()
    {
        for (var i = 0; i < 200; i++)
        {
            var code = PairingFunctions.NewCode();
            Assert.Matches("^[ABCDEFGHJKMNPQRSTUVWXYZ23456789]{3}-[ABCDEFGHJKMNPQRSTUVWXYZ23456789]{3}$", code);
        }
    }

    [Fact]
    public void App_jwt_is_rs256_with_short_expiry()
    {
        using var rsa = RSA.Create(2048);
        using var auth = new GitHubAppAuth("12345", rsa.ExportRSAPrivateKeyPem());
        var now = new DateTimeOffset(2026, 11, 5, 14, 0, 0, TimeSpan.Zero);

        var jwt = auth.CreateAppJwt(now);
        var parts = jwt.Split('.');

        Assert.Equal(3, parts.Length);
        var payload = Encoding.UTF8.GetString(FromBase64Url(parts[1]));
        Assert.Contains("\"iss\":\"12345\"", payload, StringComparison.Ordinal);
        Assert.Contains($"\"exp\":{now.AddMinutes(9).ToUnixTimeSeconds()}", payload, StringComparison.Ordinal);
        Assert.True(rsa.VerifyData(Encoding.ASCII.GetBytes($"{parts[0]}.{parts[1]}"), FromBase64Url(parts[2]), HashAlgorithmName.SHA256, RSASignaturePadding.Pkcs1));
    }

    private static byte[] FromBase64Url(string s) =>
        Convert.FromBase64String(s.Replace('-', '+').Replace('_', '/').PadRight(s.Length + (4 - s.Length % 4) % 4, '='));

    [Fact]
    public void Client_principal_reads_oid_and_tid()
    {
        var principal = ClientPrincipal.Parse("""{"auth_typ":"aad","claims":[{"typ":"http://schemas.microsoft.com/identity/claims/objectidentifier","val":"oid-1"},{"typ":"http://schemas.microsoft.com/identity/claims/tenantid","val":"tid-1"},{"typ":"name","val":"Paweł"}]}""");

        Assert.Equal(new ClientPrincipal("oid-1", "tid-1", "Paweł"), principal);
        Assert.Null(ClientPrincipal.Parse("""{"claims":[]}"""));
    }

    [Fact]
    public void Pairing_page_prefills_only_a_well_formed_code()
    {
        Assert.Contains("value=\"ABC-DEF\"", PairingPage.Render("abc-def"), StringComparison.Ordinal);
        Assert.Contains("value=\"\"", PairingPage.Render("<script>alert(1)</script>"), StringComparison.Ordinal);
        Assert.DoesNotContain("<script>alert", PairingPage.Render("\"><script>alert(1)</script>"), StringComparison.Ordinal);
        Assert.Contains("value=\"\"", PairingPage.Render(null), StringComparison.Ordinal);
    }

    [Fact]
    public void Device_hello_accepts_only_cube_ids_and_32_byte_keys()
    {
        var key = Convert.ToBase64String(new byte[32]);
        Assert.True(DeviceHello.IsValid(new DeviceHello.HelloRequest("cube-a1b2c3d4e5f6", key)));
        Assert.False(DeviceHello.IsValid(new DeviceHello.HelloRequest("cube-A1B2C3D4E5F6", key)));
        Assert.False(DeviceHello.IsValid(new DeviceHello.HelloRequest("other-a1b2c3d4e5f6", key)));
        Assert.False(DeviceHello.IsValid(new DeviceHello.HelloRequest("cube-a1b2c3d4e5f6", Convert.ToBase64String(new byte[16]))));
        Assert.False(DeviceHello.IsValid(new DeviceHello.HelloRequest("cube-a1b2c3d4e5f6", "not base64!")));
        Assert.Equal(64, DeviceHello.Hash(key).Length);
    }
}
