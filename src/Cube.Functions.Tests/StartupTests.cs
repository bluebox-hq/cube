using System.Reflection;
using Azure.Identity;
using Cube.Functions.Functions;
using Cube.Functions.Infrastructure;
using Microsoft.Azure.Functions.Worker;
using Microsoft.Azure.Functions.Worker.Extensions.Abstractions;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.DependencyInjection;
using Xunit;

namespace Cube.Functions.Tests;

public sealed class StartupTests
{
    // Program.cs makes this exact call first. With an Application Insights SDK the Functions
    // integration was not built against, it throws TypeLoadException and the worker never starts,
    // while the build and every other test stay green.
    [Fact]
    public void Application_insights_packages_load_together()
    {
        var services = new ServiceCollection();

        services.AddApplicationInsightsTelemetryWorkerService().ConfigureFunctionsApplicationInsights();

        Assert.NotEmpty(services);
    }

    // In Azure the account name arrives as the environment variable AzureWebJobsStorage__accountName.
    // Reading it by that literal name returned null and every table call failed.
    [Fact]
    public void Storage_account_name_is_read_from_the_environment_variable()
    {
        const string variable = "CUBETEST_AzureWebJobsStorage__accountName";
        Environment.SetEnvironmentVariable(variable, "cubetestaccount");
        try
        {
            var configuration = new ConfigurationBuilder().AddEnvironmentVariables("CUBETEST_").Build();

            var tables = StorageTables.Create(configuration, new DefaultAzureCredential());

            Assert.Equal("cubetestaccount", tables.AccountName);
            Assert.Equal("cubetestaccount.table.core.windows.net", tables.Uri.Host);
        }
        finally
        {
            Environment.SetEnvironmentVariable(variable, null);
        }
    }

    // The host on Linux cannot resolve a binding setting whose name contains "__"
    // ('%IotHub__EventsName%' does not resolve to a value) and refuses to start.
    [Fact]
    public void Bindings_refer_only_to_flat_setting_names()
    {
        var offenders =
            from type in typeof(DeviceEvents).Assembly.GetTypes()
            from method in type.GetMethods(BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance | BindingFlags.Static | BindingFlags.DeclaredOnly)
            where method.GetCustomAttribute<FunctionAttribute>() is not null
            from parameter in method.GetParameters()
            from attribute in parameter.GetCustomAttributes<BindingAttribute>()
            from property in attribute.GetType().GetProperties()
            where property.PropertyType == typeof(string) && property.GetIndexParameters().Length == 0
            let value = (string?)property.GetValue(attribute)
            where value is not null && value.Contains("__", StringComparison.Ordinal)
            select $"{type.Name}.{method.Name}: {property.Name} = \"{value}\"";

        Assert.Empty(offenders);
    }
}
