using Cube.Functions.Infrastructure;
using Xunit;

namespace Cube.Functions.Tests;

public sealed class TelemetrySettingsTests
{
    private const string Endpoint = "https://abc12345.live.dynatrace.com/api/v2/otlp";

    [Theory]
    [InlineData(null, "dt0c01.TEST")]
    [InlineData(Endpoint, null)]
    [InlineData("", "dt0c01.TEST")]
    [InlineData(Endpoint, "  ")]
    public void Export_is_off_without_an_endpoint_and_a_token(string? endpoint, string? token)
    {
        var settings = TelemetrySettings.Parse(endpoint, token);

        Assert.False(settings.Enabled);
        Assert.Contains("empty", settings.Reason);
    }

    // App Service hands an unresolvable Key Vault reference to the app as the reference string itself.
    [Theory]
    [InlineData("@Microsoft.KeyVault(VaultName=kv;SecretName=dynatrace-otlp-endpoint)", "dt0c01.TEST")]
    [InlineData(Endpoint, "@Microsoft.KeyVault(VaultName=kv;SecretName=dynatrace-ingest-token)")]
    public void Export_is_off_while_a_key_vault_reference_is_unresolved(string endpoint, string token)
    {
        var settings = TelemetrySettings.Parse(endpoint, token);

        Assert.False(settings.Enabled);
        Assert.Contains("Key Vault reference", settings.Reason);
        Assert.DoesNotContain("dt0c01", settings.Reason);
    }

    [Theory]
    [InlineData("abc12345.live.dynatrace.com/api/v2/otlp")]
    [InlineData("http://abc12345.live.dynatrace.com/api/v2/otlp")]
    public void Export_is_off_for_an_endpoint_that_is_not_https(string endpoint)
    {
        Assert.False(TelemetrySettings.Parse(endpoint, "dt0c01.TEST").Enabled);
    }

    // A programmatic OTLP endpoint is used as it is; without the signal path every export is a 404.
    [Theory]
    [InlineData(Endpoint)]
    [InlineData(Endpoint + "/")]
    public void Each_signal_goes_to_its_own_path_under_the_endpoint(string endpoint)
    {
        var settings = TelemetrySettings.Parse(endpoint, " dt0c01.TEST ");

        Assert.True(settings.Enabled);
        Assert.Equal("dt0c01.TEST", settings.Token);
        Assert.Equal(Endpoint + "/v1/traces", settings.SignalUrl("traces").ToString());
        Assert.Equal(Endpoint + "/v1/logs", settings.SignalUrl("logs").ToString());
        Assert.Equal(Endpoint + "/v1/metrics", settings.SignalUrl("metrics").ToString());
    }
}
