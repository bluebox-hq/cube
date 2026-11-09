using Azure.Core;
using Azure.Data.Tables;
using Azure.Identity;
using Azure.Security.KeyVault.Secrets;
using Cube.Functions.Functions;
using Cube.Functions.Infrastructure;
using Cube.Functions.Sources;
using Microsoft.Azure.Devices;
using Microsoft.Azure.Functions.Worker;
using Microsoft.Azure.Functions.Worker.Builder;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Hosting;
using Microsoft.Extensions.Options;

var builder = FunctionsApplication.CreateBuilder(args);
builder.ConfigureFunctionsWebApplication();
builder.Services.AddApplicationInsightsTelemetryWorkerService().ConfigureFunctionsApplicationInsights();

var services = builder.Services;
services.AddOptions<IotHubOptions>().BindConfiguration(IotHubOptions.Section).ValidateDataAnnotations().ValidateOnStart();
services.AddOptions<KeyVaultOptions>().BindConfiguration(KeyVaultOptions.Section).ValidateDataAnnotations().ValidateOnStart();
services.AddOptions<GitHubOptions>().BindConfiguration(GitHubOptions.Section);
services.AddOptions<SourcesOptions>().BindConfiguration(SourcesOptions.Section);
services.AddOptions<PairingOptions>().BindConfiguration(PairingOptions.Section);
services.AddOptions<OwnerOptions>().BindConfiguration(OwnerOptions.Section);

services.AddSingleton<TokenCredential>(new DefaultAzureCredential());
services.AddSingleton(sp => new SecretClient(sp.GetRequiredService<IOptions<KeyVaultOptions>>().Value.Uri, sp.GetRequiredService<TokenCredential>()));
services.AddSingleton(sp =>
{
    var account = builder.Configuration["AzureWebJobsStorage__accountName"];
    return account is null
        ? new TableServiceClient(builder.Configuration["AzureWebJobsStorage"])
        : new TableServiceClient(new Uri($"https://{account}.table.core.windows.net"), sp.GetRequiredService<TokenCredential>());
});
services.AddSingleton(sp => RegistryManager.Create(sp.GetRequiredService<IOptions<IotHubOptions>>().Value.HostName, sp.GetRequiredService<TokenCredential>()));
services.AddSingleton(sp => ServiceClient.Create(sp.GetRequiredService<IOptions<IotHubOptions>>().Value.HostName, sp.GetRequiredService<TokenCredential>()));

services.AddHttpClient("mcp");
services.AddHttpClient("dynatrace");
services.AddSingleton<DeviceStore>();
services.AddSingleton<TwinWriter>();
services.AddSingleton<SourceFactory>();
services.AddSingleton<Refresh>();

builder.Build().Run();
