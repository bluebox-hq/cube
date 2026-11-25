using Azure;
using Cube.Functions.Sources;
using Microsoft.Azure.Devices.Common.Exceptions;
using Octokit;

namespace Cube.Functions.Pairing;

/// <summary>
/// Turns a failure inside the claim into an HTTP status and one sentence the owner can act on.
/// The pairing page shows the sentence as is; details stay in the log, never in the answer.
/// </summary>
public static class PairingErrors
{
    public static (int Status, string Message) Describe(Exception e, long installationId) => e switch
    {
        GitHubAppNotConfiguredException =>
            (503, "The GitHub App id is not set in the cloud yet (GitHub__AppId). Run scripts/deploy.sh with GH_APP_ID=<App ID>, then pair again."),
        AuthorizationException =>
            (503, "The cloud could not sign in to GitHub as the app. The App ID in the cloud (GitHub__AppId) does not match the private key in Key Vault. Fix one of them, then pair again."),
        NotFoundException =>
            (400, $"GitHub does not know installation {installationId} of this app. Open github.com/settings/installations, choose Configure next to the app and use the number at the end of the address. It is not the App ID."),
        RateLimitExceededException or AbuseException =>
            (503, "GitHub is limiting requests from the app right now. Wait a few minutes and pair again."),
        ApiException api =>
            (502, $"GitHub refused the request (HTTP {(int)api.StatusCode}). Check the app's permissions and installation, then pair again."),
        RequestFailedException { Status: 401 or 403 } or UnauthorizedException =>
            (503, "The cloud is not allowed to use its Key Vault, storage or IoT Hub. A role is missing or was assigned minutes ago; wait ten minutes and pair again, or run scripts/deploy.sh."),
        RequestFailedException or IotHubException =>
            (503, "Azure did not accept the request (Key Vault, storage or IoT Hub). Wait a minute and pair again."),
        _ =>
            (500, "Pairing did not finish in the cloud. Try again; if it keeps failing, look for PairingClaim in the cloud's logs in Dynatrace."),
    };
}
