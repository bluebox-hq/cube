using Microsoft.Azure.Functions.Worker;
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
}
