using Azure.Core;
using Azure.Data.Tables;
using Azure.Identity;
using Azure.Security.KeyVault.Secrets;
using Cube.Functions.Firmware;
using Cube.Functions.Functions;
using Cube.Functions.Infrastructure;
using Cube.Functions.Sources;
using Cube.Functions.Voice;
using Microsoft.Azure.Devices;
using Microsoft.Azure.Functions.Worker;
using Microsoft.Azure.Functions.Worker.Builder;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Hosting;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;

var builder = FunctionsApplication.CreateBuilder(args);
builder.ConfigureFunctionsWebApplication();
// Logs, metrics and spans go to Dynatrace over OTLP (ADR 0025); without the two settings the cloud runs without export.
var telemetry = TelemetrySettings.From(builder.Configuration);
if (!telemetry.Enabled)
{
    Console.Error.WriteLine($"Telemetry export is off: {telemetry.Reason}.");
}
builder.Services.AddCubeTelemetry(telemetry);

var services = builder.Services;
services.AddOptions<IotHubOptions>().BindConfiguration(IotHubOptions.Section).ValidateDataAnnotations().ValidateOnStart();
services.AddOptions<KeyVaultOptions>().BindConfiguration(KeyVaultOptions.Section).ValidateDataAnnotations().ValidateOnStart();
services.AddOptions<GitHubOptions>().BindConfiguration(GitHubOptions.Section);
services.AddOptions<SourcesOptions>().BindConfiguration(SourcesOptions.Section);
services.AddOptions<PairingOptions>().BindConfiguration(PairingOptions.Section);
services.AddOptions<OwnerOptions>().BindConfiguration(OwnerOptions.Section);
services.AddOptions<FirmwareOptions>().BindConfiguration(FirmwareOptions.Section);
services.AddOptions<VoiceOptions>().BindConfiguration(VoiceOptions.Section);

services.AddSingleton<TokenCredential>(new DefaultAzureCredential());
services.AddSingleton(sp => new SecretClient(sp.GetRequiredService<IOptions<KeyVaultOptions>>().Value.Uri, sp.GetRequiredService<TokenCredential>()));
services.AddSingleton(sp => StorageTables.Create(builder.Configuration, sp.GetRequiredService<TokenCredential>()));
services.AddSingleton(sp => RegistryManager.Create(sp.GetRequiredService<IOptions<IotHubOptions>>().Value.HostName, sp.GetRequiredService<TokenCredential>()));
services.AddSingleton(sp => ServiceClient.Create(sp.GetRequiredService<IOptions<IotHubOptions>>().Value.HostName, sp.GetRequiredService<TokenCredential>()));

services.AddHttpClient("mcp");
services.AddHttpClient("dynatrace");
services.AddSingleton<DeviceStore>();
services.AddSingleton<AgentStore>();
services.AddSingleton<BriefingStore>();
services.AddSingleton<IBriefingReader>(sp => sp.GetRequiredService<BriefingStore>());
services.AddSingleton<TwinWriter>();
services.AddSingleton<SourceFactory>();
services.AddSingleton<Refresh>();

// Firmware updates through the cloud (ADR 0006): the cube never sees the GitHub token.
// Every call reads with ResponseHeadersRead, so this timeout ends with the headers; the bodies have their own
// deadlines (FirmwareOptions.GitHubTimeout, ImageIdleTimeout, ImageTimeout).
services.AddHttpClient(GitHubReleaseClient.HttpClientName, c => c.Timeout = TimeSpan.FromSeconds(30));
services.AddSingleton(TimeProvider.System);
services.AddSingleton<IDeviceRecords>(sp => sp.GetRequiredService<DeviceStore>());
services.AddSingleton<IFirmwareReleases>(sp => new GitHubReleaseClient(
    sp.GetRequiredService<IHttpClientFactory>(),
    sp.GetRequiredService<IOptions<FirmwareOptions>>(),
    GitHubReleaseClient.InstallationToken(sp.GetRequiredService<SourceFactory>(), sp.GetRequiredService<IOptions<FirmwareOptions>>(), sp.GetRequiredService<IOptions<OwnerOptions>>()),
    sp.GetRequiredService<ILogger<GitHubReleaseClient>>()));
services.AddSingleton<FirmwareCatalog>();

// Talking to the cube (ADR 0008): Azure AI Speech and the chat model over REST with the managed identity.
// Each step has its own deadline (VoiceOptions.StepTimeout); this one only stops a hung connection.
services.AddHttpClient(AzureVoiceClient.HttpClientName, c => c.Timeout = TimeSpan.FromSeconds(30));
services.AddSingleton<AzureVoiceClient>();
services.AddSingleton<ISpeechToText>(sp => sp.GetRequiredService<AzureVoiceClient>());
services.AddSingleton<IAnswerModel>(sp => sp.GetRequiredService<AzureVoiceClient>());
services.AddSingleton<ITextToSpeech>(sp => sp.GetRequiredService<AzureVoiceClient>());
services.AddSingleton<ICubeStateReader, TwinStateReader>();
services.AddSingleton<VoiceLimiter>();
services.AddSingleton<ConversationMemory>();

builder.Build().Run();
