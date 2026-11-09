using Azure.Core;
using Azure.Data.Tables;
using Microsoft.Extensions.Configuration;

namespace Cube.Functions.Infrastructure;

/// <summary>Table client for the host storage account: identity-based in Azure, connection string locally.</summary>
public static class StorageTables
{
    public static TableServiceClient Create(IConfiguration configuration, TokenCredential credential)
    {
        // The app setting is AzureWebJobsStorage__accountName, but configuration turns "__" into ":",
        // so the literal name is never a key.
        var account = configuration["AzureWebJobsStorage:accountName"];
        return string.IsNullOrEmpty(account)
            ? new TableServiceClient(configuration["AzureWebJobsStorage"] ?? throw new InvalidOperationException("Set AzureWebJobsStorage__accountName (Azure) or AzureWebJobsStorage (local)."))
            : new TableServiceClient(new Uri($"https://{account}.table.core.windows.net"), credential);
    }
}
