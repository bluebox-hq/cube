using System.Reflection;
using Microsoft.Azure.Functions.Worker.OpenTelemetry;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.DependencyInjection;
using OpenTelemetry;
using OpenTelemetry.Exporter;
using OpenTelemetry.Logs;
using OpenTelemetry.Metrics;
using OpenTelemetry.Resources;
using OpenTelemetry.Trace;

namespace Cube.Functions.Infrastructure;

/// <summary>
/// Where the cloud sends its logs, metrics and spans (ADR 0025): an OTLP/HTTP endpoint of Dynatrace and an
/// ingest token, both Key Vault references in the app settings <c>Telemetry__OtlpEndpoint</c> and
/// <c>Telemetry__OtlpToken</c>. Export stays off when either is missing or still unresolved.
/// </summary>
public sealed record TelemetrySettings(Uri? Endpoint, string? Token, string? Reason)
{
    public const string ServiceName = "bluebox-cube-functions";

    // App Service passes a Key Vault reference it cannot resolve through as the literal reference string.
    private const string UnresolvedReference = "@Microsoft.KeyVault(";

    public bool Enabled => Endpoint is not null && Token is not null;

    public static TelemetrySettings From(IConfiguration configuration) =>
        Parse(configuration["Telemetry:OtlpEndpoint"], configuration["Telemetry:OtlpToken"]);

    public static TelemetrySettings Parse(string? endpoint, string? token)
    {
        endpoint = endpoint?.Trim();
        token = token?.Trim();
        if (string.IsNullOrEmpty(endpoint) || string.IsNullOrEmpty(token))
        {
            return Off("Telemetry__OtlpEndpoint or Telemetry__OtlpToken is empty");
        }
        if (endpoint.StartsWith(UnresolvedReference, StringComparison.OrdinalIgnoreCase) ||
            token.StartsWith(UnresolvedReference, StringComparison.OrdinalIgnoreCase))
        {
            return Off("a Key Vault reference did not resolve; store dynatrace-otlp-endpoint and dynatrace-ingest-token with scripts/deploy.sh");
        }
        if (!Uri.TryCreate(endpoint.TrimEnd('/'), UriKind.Absolute, out var uri) || uri.Scheme != Uri.UriSchemeHttps)
        {
            return Off("Telemetry__OtlpEndpoint is not an https URL");
        }
        return new TelemetrySettings(uri, token, null);
    }

    /// <summary>The URL of one OTLP signal. A programmatic endpoint is used as it is, so the signal path is added here.</summary>
    public Uri SignalUrl(string signal) =>
        new($"{Endpoint ?? throw new InvalidOperationException("Telemetry export is off.")}/v1/{signal}");

    private static TelemetrySettings Off(string reason) => new(null, null, reason);
}

public static class TelemetryRegistration
{
    /// <summary>
    /// OpenTelemetry for the worker: Functions invocations, outgoing HTTP calls and every <c>ILogger</c> record,
    /// exported over OTLP/HTTP with delta metrics, which is what Dynatrace accepts.
    /// </summary>
    public static IServiceCollection AddCubeTelemetry(this IServiceCollection services, TelemetrySettings settings)
    {
        var version = typeof(TelemetryRegistration).Assembly.GetCustomAttribute<AssemblyInformationalVersionAttribute>()?.InformationalVersion;
        var otel = services.AddOpenTelemetry()
            .UseFunctionsWorkerDefaults()
            .ConfigureResource(r => r.AddService(TelemetrySettings.ServiceName, serviceVersion: version))
            .WithTracing(t => t.AddHttpClientInstrumentation())
            .WithMetrics(m => m.AddHttpClientInstrumentation())
            .WithLogging();
        if (!settings.Enabled)
        {
            return services;
        }

        var headers = $"Authorization=Api-Token {settings.Token}";
        void Configure(OtlpExporterOptions o, string signal)
        {
            o.Protocol = OtlpExportProtocol.HttpProtobuf;
            o.Endpoint = settings.SignalUrl(signal);
            o.Headers = headers;
        }
        otel.WithTracing(t => t.AddOtlpExporter(o => Configure(o, "traces")))
            .WithMetrics(m => m.AddOtlpExporter((o, reader) =>
            {
                Configure(o, "metrics");
                reader.TemporalityPreference = MetricReaderTemporalityPreference.Delta;
            }))
            .WithLogging(l => l.AddOtlpExporter(o => Configure(o, "logs")));
        return services;
    }
}
