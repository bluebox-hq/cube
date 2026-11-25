# Setting the cloud up by hand

What `scripts/deploy.sh` does, step by step, plus the manual device identity and running the Functions locally. For a normal install use [deploy.md](deploy.md).

Placeholders are in `<angle-brackets>`: `<rg>` resource group, `<name>` the Bicep prefix (default `bbcube`), `<functions-name>` / `<functions-host>` / `<hub-name>` / `<dps-name>` / `<kv-name>` / `<storage-name>` the Bicep outputs, `<device-id>` the cube's IoT Hub device id.

## 1. Prerequisites and local tools

| Tool | Why | Check |
| --- | --- | --- |
| Azure CLI 2.6x+ with Bicep | deployment, Key Vault, DPS enrollment | `az version`, `az bicep upgrade` |
| `azure-iot` CLI extension | DPS enrollments, twins, test messages | `az extension add --upgrade -n azure-iot` |
| Azure Functions Core Tools v4 (latest; Flex Consumption needs a recent build) | `func start`, `func azure functionapp publish` | `func --version` |
| .NET 10 SDK 10.0.100+ (`global.json`, `rollForward: latestFeature`) | build and publish `src/Cube.Functions` | `dotnet --version` |
| GitHub CLI | installation id lookup, repo checks | `gh auth status` |
| ESP-IDF 5.5 (`firmware/README.md`) | flashing the cube, not covered here | `idf.py --version` |

```sh
az login --tenant <tenant-id>
az account set --subscription <subscription-id>
az account show --query "{sub:id, tenant:tenantId}" -o table
# F1 IoT Hub is one per subscription (infra/README.md); if this prints a name, deploy with iotHubSku=S1
az iot hub list --query "[?sku.name=='F1'].name" -o tsv
# Flex Consumption is not in every region
az functionapp list-flexconsumption-locations --query "[].name" -o tsv
```

Flex Consumption (FC1) must be available in `<location>`; `scripts/deploy.sh` uses `northeurope`.

## 2. Entra ID app registration for the pairing page

`infra/main.bicep` configures App Service authentication (`authsettingsV2`) with the `azureActiveDirectory` provider, issuer `https://login.microsoftonline.com/<tenant-id>/v2.0`, `clientId = pairingClientId`, allowed audience `api://<pairing-client-id>`, redirect-to-login for everything except `/api/webhooks/github` and `/api/pair/start/*`. The Functions code trusts the resulting `X-MS-CLIENT-PRINCIPAL` header and checks the `tid` claim against `Pairing__TenantId` (`src/Cube.Functions/Pairing/ClientPrincipal.cs`, `PairingFunctions.cs`).

Easy Auth's callback for the AAD provider is `https://<functions-host>/.auth/login/aad/callback` (also in `infra/README.md`). The host name only exists after the deployment, so create the registration now and add the redirect URI in step 4.

```sh
# single tenant; note the appId (this is pairingClientId)
az ad app create --display-name "bluebox-cube-pairing" --sign-in-audience AzureADMyOrg --query appId -o tsv
az ad app update --id <pairing-client-id> --identifier-uris "api://<pairing-client-id>"
az ad sp create --id <pairing-client-id>
az account show --query tenantId -o tsv   # pairingTenantId; defaults to the deployment tenant in main.bicep
```

Portal, if preferred: Entra ID → App registrations → New registration → name, "Accounts in this organizational directory only", no redirect URI yet → Register. Then Expose an API → Set Application ID URI → accept `api://<pairing-client-id>`. No scope and no client secret are needed: without a secret Easy Auth uses the implicit ID-token flow, which is why step 4 enables ID token issuance **(verify: Flex Consumption + authsettingsV2 behaves like other App Service plans)**.

Edit `infra/main.bicepparam`:

```bicep
param pairingClientId = '<pairing-client-id>'
param gitHubAppId = '<github-app-id>'          // from step 3
// param pairingTenantId = '<tenant-id>'       // only if the sign-in tenant differs from the deployment tenant
```

Client id and app id are not secrets, but the file is committed; decide whether to keep real values in git or pass them with `-p` at deploy time.

## 3. GitHub App

Create the App with the fields, permissions and events in [deploy.md, GitHub App parameters](deploy.md#42-github-app-parameters), with the webhook **inactive**: the webhook URL needs the Functions host name, so finish it in step 6. Generate a webhook secret with `openssl rand -hex 32` and keep it for step 5.

After "Create GitHub App":

1. **App ID** is in the About section → `gitHubAppId` in `infra/main.bicepparam` → app setting `GitHub__AppId` (`Infrastructure/Options.cs`).
2. Private keys → **Generate a private key** → a `.pem` downloads → Key Vault secret `github-app-private-key` (step 5). Delete the local file afterwards.
3. Install App → your account → "Only select repositories" → pick the repos the cube should show (the code reads at most 20, `GitHubAppSource.MaxRepos`).
4. **Installation id**: after installing you land on `https://github.com/settings/installations/<installation-id>`; the number in the URL is it. CLI alternative: `gh api /user/installations --jq '.installations[] | {id, app_slug}'` **(verify scopes of your gh token)**. The id is typed into the pairing claim (step 8) and stored per device in Table `cube` (`Infrastructure/DeviceStore.cs`); it is not an app setting.

## 4. Deploy the infrastructure

```sh
az group create -n <rg> -l <location>
az deployment group create -g <rg> -f infra/main.bicep -p infra/main.bicepparam \
  --query properties.outputs -o json
# later: az deployment group show -g <rg> -n main --query properties.outputs
```

If F1 is taken: add `-p iotHubSku=S1`. Outputs (`infra/main.bicep`): `functionsName`, `functionsHostName`, `iotHubHostName`, `dpsIdScope`, `keyVaultName`, `storageName`. Use `functionsHostName` as `<functions-host>` everywhere; newer Function apps get a regional default host name, do not guess it.

What is created (`infra/main.bicep`, `infra/README.md`) and roughly what it costs **(verify in the pricing calculator)**:

| Resource | Name | Cost note |
| --- | --- | --- |
| IoT Hub | `<name>-hub-<suffix>` | F1 free (8 000 msg/day, twin patches count); S1 ≈ €25/month |
| DPS S1 | `<name>-dps-<suffix>` | per operation, a few provisionings = cents |
| Storage StorageV2 LRS, shared keys off | `<name><suffix>` | cents |
| Key Vault standard, RBAC | `<name>-kv-<suffix>` | per 10k operations; one secret read per poll ≈ cents |
| Functions Flex Consumption FC1, .NET 10 isolated, system identity | `<name>-plan`, `<name>-func-<suffix>` | a 1-minute timer stays inside the monthly free grant |
| Role assignments for the Functions identity | Key Vault Secrets Officer (reads, and writes the pending device keys and owner tokens), IoT Hub Data Contributor, Event Hubs Data Receiver (on the hub), Storage Blob Owner / Table / Queue Contributor | — |

Logs, metrics and spans go to Dynatrace, not to an Azure resource (ADR 0025). A cloud deployed before that still has Application Insights and Log Analytics; a re-deployment does not delete them. Delete them once:

```sh
az resource delete -g <rg> -n <name>-ai --resource-type Microsoft.Insights/components
az resource delete -g <rg> -n <name>-logs --resource-type Microsoft.OperationalInsights/workspaces
```

Now finish the app registration from step 2:

```sh
az ad app update --id <pairing-client-id> \
  --web-redirect-uris "https://<functions-host>/.auth/login/aad/callback" \
  --enable-id-token-issuance true
```

Portal equivalent: App registration → Authentication → Add a platform → Web → the URI above → tick **ID tokens** → Save.

Verify:

```sh
az resource list -g <rg> -o table
az functionapp show -g <rg> -n <functions-name> --query "{state:state, host:defaultHostName, identity:identity.principalId}"
az role assignment list --assignee <principalId> --all -o table   # 8 roles, 6 without voice
az iot dps linked-hub list --dps-name <dps-name> -g <rg> -o table  # the hub is linked by Bicep
```

Role assignments on a fresh identity can take several minutes to apply; a Functions app deployed immediately may log 403s from Key Vault or the hub until then.

## 5. Key Vault secrets

Names are fixed in `src/Cube.Functions/Infrastructure/SecretNames.cs`. The vault is RBAC-only, so give yourself a role first.

```sh
az role assignment create --role "Key Vault Secrets Officer" --assignee <your-upn> \
  --scope $(az keyvault show -n <kv-name> --query id -o tsv)
az keyvault secret set --vault-name <kv-name> -n github-app-private-key -f <path-to>.pem
# the secret through a private file, never on a command line
(umask 077; f=$(mktemp) && trap 'shred -u "$f" 2>/dev/null || rm -f "$f"' EXIT && read -rsp 'webhook secret: ' s && printf '%s' "$s" > "$f" && unset s && az keyvault secret set --vault-name <kv-name> -n github-webhook-secret -f "$f" -o none)
```

For the whole cloud, written by `scripts/deploy.sh` ([deploy.md](deploy.md)): `bluebox-token`, and optionally `dynatrace-url`, `dynatrace-credential`.

Per device, written by `PairingClaim` only when the pairing overrides the cloud's values, never by hand: `bluebox-token-<device-id>`, `dynatrace-url-<device-id>`, `dynatrace-credential-<device-id>`. A per-device secret wins over the install-level one, and the install-level one is read only for cubes paired by the install owner (`SourceFactory`, `Owner__ObjectId`). Key Vault secret names allow only letters, digits and dashes, so choose a device id like `cube-01`.

## 6. Functions: settings, deployment, local run

Settings the code reads (`Infrastructure/Options.cs`, `Program.cs`, `Functions/DeviceEvents.cs`); the Bicep sets every required one:

| Setting | Required | Set by | Meaning |
| --- | --- | --- | --- |
| `AzureWebJobsStorage__accountName` | yes | Bicep | identity-based host storage and the `cube` table |
| `IotHub__HostName` | yes (`[Required]`) | Bicep | `RegistryManager` / `ServiceClient` over RBAC |
| `IotHubEventsName` | yes | Bicep | Event Hub-compatible name for `%IotHubEventsName%` in the trigger |
| `IotHubEventsConnection` | yes | Bicep | Key Vault reference to `iothub-events-connection` (the built-in endpoint accepts only a shared access key, not Entra ID) for `Connection = "IotHubEventsConnection"` |
| `KeyVault__Uri` | yes (`[Required]`) | Bicep | secrets |
| `Telemetry__OtlpEndpoint`, `Telemetry__OtlpToken` | no | Bicep | Key Vault references to `dynatrace-otlp-endpoint` and `dynatrace-ingest-token` (ADR 0025); empty or unresolved = no telemetry export |
| `GitHub__AppId` | for GitHub | Bicep param | App JWT issuer |
| `GitHub__BlueboxLogins__0` | no (default `bluebox[bot]`) | hand | logins counted as "by Bluebox" **(verify the real bot login)** |
| `Pairing__TenantId` | recommended | Bicep | tenant check on the claim |
| `Pairing__CodeLifetime` | no (default `00:10:00`) | hand | pairing code TTL |
| `Sources__BlueboxMcpUrl`, `Sources__Timeout` | no (defaults) | Bicep / hand | MCP endpoint, 10 s timeout |
| `Owner__GitHubLogin`, `Owner__GitHubInstallationId` | no | Bicep (`deploy.sh`) | defaults for pairing; `0` / empty = the pairing page asks |
| `Owner__BlueboxWorkspaceId`, `Owner__BlueboxWorkspaceName` | no | Bicep (`deploy.sh`) | default Bluebox workspace |
| `Firmware__Repository`, `Firmware__InstallationId` | no | Bicep param / hand | firmware updates (ADR 0006): repository whose releases are offered (default `bluebox-hq/cube`) and the installation that covers it (default `Owner__GitHubInstallationId`); the App needs Contents: Read there |
| `Firmware__GitHubTimeout`, `Firmware__ImageIdleTimeout`, `Firmware__ImageTimeout` | no (defaults `00:00:30`, `00:00:30`, `00:10:00`) | hand | firmware body-read deadlines: the whole release list or a `SHA256SUMS`; the longest gap between image bytes from GitHub; one image download, GitHub to cube |

The two settings the trigger refers to have flat names on purpose.
On Linux the host cannot resolve a binding setting whose name contains `__` (`'%IotHub__EventsName%' does not resolve to a value`) and does not start; settings read only by the code through options can keep the `Section__Key` form.

`host.json`: Event Hubs `maxEventBatchSize: 32`, `telemetryMode: OpenTelemetry`. Only the worker exports (`Infrastructure/Telemetry.cs`); the host's own logs stay in the Function App's log stream. Do not add `FUNCTIONS_WORKER_RUNTIME`; Flex Consumption takes the runtime from `functionAppConfig`.

**Updating an existing cloud from a release (no SDK, no `func`).** Every GitHub release carries `bbcube-functions-vX.Y.Z.zip`, the Functions built from the same commit as that release's firmware, with its SHA-256 in `SHA256SUMS`. With the Azure CLI alone:

```sh
v=vX.Y.Z   # the release whose firmware the cubes run, or newer
gh release download "$v" -R bluebox-hq/cube -p "bbcube-functions-$v.zip" -p SHA256SUMS
grep "bbcube-functions-$v.zip" SHA256SUMS | sha256sum -c -   # shasum -a 256 -c - on macOS
az functionapp deployment source config-zip -g <rg> -n <functions-name> --src "bbcube-functions-$v.zip"
```

Without `gh`, download the two files from the release page. The same procedure step by step, with verification and what to do when it fails, is in the [user guide](user-guide.md#updating-the-cloud-to-a-new-release-with-the-azure-cli). Infrastructure changes still need `scripts/deploy.sh` (or the `az deployment group create` line below); the release notes say when a release needs one.

Or build and deploy the code yourself (either way):

```sh
cd src/Cube.Functions && func azure functionapp publish <functions-name>
# or
dotnet publish src/Cube.Functions -c Release -o out && (cd out && zip -r ../app.zip .)
az functionapp deployment source config-zip -g <rg> -n <functions-name> --src app.zip
az functionapp function list -g <rg> -n <functions-name> --query "[].name" -o tsv
# expect: DeviceEvents GitHubWebhook PairingClaim PairingStart PollTimer
az functionapp function keys list -g <rg> -n <functions-name> --function-name PairingStart --query default -o tsv
```

Now activate the GitHub App webhook (App settings → Webhook → Active, URL `https://<functions-host>/api/webhooks/github`, the secret from step 3 → Save). GitHub sends a `ping`; the Function answers `{"ignored":"ping"}` with 200.

Run locally against the real hub: copy `local.settings.json.example` to `local.settings.json`, fill it, `az login`, `func start`.

```sh
az iot hub connection-string show -n <hub-name> --default-eventhub -o tsv       # → IotHubEventsConnection (local only)
az iot hub show -n <hub-name> --query properties.eventHubEndpoints.events.path -o tsv  # → IotHubEventsName
```

Your user needs Key Vault Secrets User, IoT Hub Data Contributor and (if you replace `UseDevelopmentStorage=true` with `AzureWebJobsStorage__accountName=<storage-name>`) Storage Blob Data Owner + Table Data Contributor; otherwise run Azurite. The local and cloud `DeviceEvents` both read the `$Default` consumer group — stop the cloud app (`az functionapp stop`) while debugging locally. `PairingClaim` has no Easy Auth locally; send `X-MS-CLIENT-PRINCIPAL: <base64 of {"claims":[{"typ":"oid","val":"<your-oid>"},{"typ":"tid","val":"<tenant-id>"}]}>`.

## 7. DPS enrollment for the first cube (manual path only)

**Most cubes skip steps 7 and 8.** The normal path is self-registration (ADR [0014](adr/0014-self-registration-without-dps.md)): the cube makes its own device key, registers through the Functions, and gets its IoT Hub identity when the owner approves it on the pairing page.
The user guide walks through it: [Pairing a cube](user-guide.md#pairing-a-cube).
Use the DPS enrollment below and the walkthrough in step 8 only for the manual `pair/start` path, which needs a function key.

The hub is linked by Bicep (step 4). One individual enrollment, symmetric key, registration id = device id (`firmware/main/net/dps.c` falls back to the registration id when DPS returns no `deviceId`; set both anyway):

```sh
az iot dps enrollment create -g <rg> --dps-name <dps-name> --enrollment-id <device-id> --device-id <device-id> \
  --attestation-type symmetrickey --provisioning-status enabled
az iot dps show -n <dps-name> -g <rg> --query properties.idScope -o tsv                     # ID scope, 0ne…
az iot dps enrollment show -g <rg> --dps-name <dps-name> --enrollment-id <device-id> --show-keys \
  --query attestation.symmetricKey.primaryKey -o tsv                                       # enrollment key
```

The firmware signs `<idScope>/registrations/<registrationId>` with the enrollment key directly (`net/dps.c`, `net/sas.c`), then uses the same key as the device key against the assigned hub (`net/iothub.c`); that is exactly what an individual symmetric-key enrollment gives. Use lowercase letters, digits and dashes, under 120 characters (the setup portal's `maxlength`, `firmware/main/net/portal.c`). An initial twin is not needed: the firmware treats a twin without `desired.cube` and `desired.pairing` as empty (`main.c`, `on_desired`) and ignores other keys.

**Pairing start URL.** The cube asks for its code by POSTing to `<pairing-start-url-without-query>/<registrationId>?<query>` (`main.c`), so the value is `https://<functions-host>/api/pair/start?code=<pairingstart-function-key>` (`PairingStart` is `AuthorizationLevel.Function`, decided). The cube takes it from the setup portal field "Pairing start URL" or from a DPS `registrationState.payload.pairingUrl`, which only a custom allocation policy webhook can return **(verify)** — for the first cube type it into the portal. The phone page is derived from it: the cube's QR encodes `https://<functions-host>/api/pair?code=XXX-XXX` (`PairingPage.cs`, behind Easy Auth, no key in it). Without the URL the cube shows "waiting for a code…" and the owner triggers the code from a laptop (step 8).

Setup portal on the cube (`firmware/README.md`, `net/portal.html`): with the phone, scan the QR on the cube to join `Bluebox-Cube-XXXX`; then run `bash scripts/cube-setup-qr.sh` in Cloud Shell (it reads `~/bbcube.env`) and scan the QR it prints with the same phone. The setup page opens with the DPS ID scope, device id, enrollment key and pairing start URL filled in (they travel in the URL fragment and never reach a server). Pick your Wi-Fi from the scanned list, type its password, Save. The same four values can still be typed by hand under "Enter the device identity by hand".

## 8. Pairing walkthrough

Cube (`main.c` status lines): "setting the clock…" → "registering with Azure…" → "connecting to IoT Hub…" → "waiting for the first state…" → **STEP 2 / 3 · PAIRING**, "waiting for a code…" with a spinner (no QR without `pairingUrl`), LEDs breathing blue.

Issue the code (this is what the cube would do itself with a `pairingUrl`):

```sh
curl -sS -X POST "https://<functions-host>/api/pair/start/<device-id>?code=<pairingstart-function-key>" -H "Content-Length: 0"
# {"code":"ABC-DEF","expiresAt":"…"}  — the cube shows it within seconds (desired.pairing, TwinWriter.WritePairingAsync)
```

The code lives 10 minutes (`PairingOptions.CodeLifetime`). `409 already paired` means the Table row is paired already; hold BOOT for 5 s to reset the cube.

**The pairing page.** Scan the QR on the cube (or open `https://<functions-host>/api/pair?code=XXX-XXX`), sign in with an account from `<tenant-id>` (Easy Auth). If `scripts/deploy.sh` stored the install parameters, the page says so (`GET /api/pair/defaults`) and asks only for the code. The Bluebox token, GitHub login, installation id and workspace move under "Override the cloud defaults". Without install parameters, fill them in. The page posts `PairingFunctions.ClaimRequest` to `/api/pair/claim` from the same origin (`PairingPage.cs`). Dynatrace comes from the install parameters; a per-cube Dynatrace override is possible only through the claim API (`dynatraceUrl`, `dynatraceCredential`). Expect "Paired <device-id>": the Function verifies the installation has repositories, stores a per-cube token in Key Vault if one was given, clears `desired.pairing`, runs one refresh and writes `desired.cube`; the cube shows the greeting, then the live screens.

Without a phone, the same claim from a laptop: sign in at `https://<functions-host>/.auth/login/aad`, then on the `/.auth/me` tab run in the console:

```js
await (await fetch('/api/pair/claim', { method: 'POST', headers: { 'Content-Type': 'application/json' },
  body: JSON.stringify({ code: 'ABC-DEF', blueboxToken: '<bluebox-token>', gitHubInstallationId: <installation-id>, gitHubLogin: '<github-login>' }) })).json()
```

With install parameters, `{ code: 'ABC-DEF' }` alone is enough.

Where the inputs come from:

- **Bluebox token**: Bluebox → Account → Access tokens, per `contracts/sources.md` / Bluebox user guide "Connect a Coding Agent" **(verify the current UI path)**. It is an unscoped, full-identity token (ADR 0005, L6); paste it only into the claim. Test it first with the same handshake `McpHttpClient` sends: `curl -sS https://app.bluebox.ai/v1/mcp -H "Authorization: Bearer <bluebox-token>" -H "Content-Type: application/json" -H "Accept: application/json, text/event-stream" -H "MCP-Protocol-Version: 2025-06-18" -d '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"bluebox-cube","version":"0.1"}}}'` — a 401/403 here is the token, not the deployment.
- **Workspace**: id and name from the MCP tool `list_workspaces` (`contracts/sources.md`); the id becomes the `X-Workspace-Id` header (`SourceFactory.cs`). Optional.
- **GitHub installation id** and **login**: step 3; the login is used for "Assigned to me" and review requests (`GitHubAppSource.cs`) and in the merge comment (`DeviceEvents.cs`).


## 9. Verification checklist

```sh
az iot hub device-twin show -n <hub-name> -d <device-id> --auth-type login --query "properties.desired.cube.sources"
az functionapp config appsettings list -g <rg> -n <functions-name> --query "[?starts_with(name,'IotHub__')].name" -o tsv
az storage entity show --account-name <storage-name> --table-name cube --partition-key device --row-key <device-id> --auth-mode login
```

| Check | How | Good looks like |
| --- | --- | --- |
| Twin has `desired.cube` | first command above | `bluebox` and `github` sections `ok`, `dynatrace_not_connected` where expected (`contracts/sources.md`) |
| `PollTimer` runs | Portal → Function app → PollTimer → Invocations, or Logs: `traces \| where message startswith "Polling"` | one run per minute, "Polling 1 paired cube(s)" |
| Webhook deliveries | GitHub App → Advanced → Recent Deliveries; push a commit or open a PR | 200 with `{"refreshed":1}`; unknown events `{"ignored":…}` |
| Device events arrive | lift and put down the cube; Table row `AwaySince` changes; `DeviceEvents` invocations in Logs | no `Event from … failed` warnings |
| Device events, dry run without the cube | `az iot device send-d2c-message -n <hub-name> -d <device-id> --data '{"type":"put_down","at":"2026-01-01T00:00:00Z"}'` | same as above |
| Hold-to-merge round trip | on a `ready` PR hold the screen 1.5 s (`firmware/README.md`); or send `{"type":"issue_hold_token","requestId":"r1","repo":"<owner>/<repo>","number":<n>,"sha":"<head-sha>"}` and receive the reply with `az iot device c2d-message receive -n <hub-name> -d <device-id>` (cube must be offline for that) | `hold_token` reply with a token, then `merge_result {"merged":true}` and the PR comment "Merged from Bluebox Cube by @<login>" (ADR 0004) |
| Easy Auth | unauthenticated `GET https://<functions-host>/api/pair/claim` | redirect to Microsoft login; `/api/webhooks/github` and `/api/pair/start/x` do **not** redirect |

Do not run `az iot hub monitor-events` while verifying: it reads the same `$Default` consumer group as `DeviceEvents` and steals messages.

## 10. Troubleshooting the manual device identity

| Symptom | Likely cause | Fix |
| --- | --- | --- |
| Cube: `DPS register HTTP 401` | wrong enrollment key, or key pasted with whitespace; clock not set (SAS expiry) | re-copy the primary key; the firmware waits for SNTP first, check Wi-Fi allows UDP 123 |
| Cube: `DPS register HTTP 404` | wrong ID scope or registration id not enrolled | compare with `az iot dps enrollment show`; ids are case-sensitive |
| Cube: `DPS enrollment disabled` / `failed` | enrollment disabled or no linked hub | `--provisioning-status enabled`; `az iot dps linked-hub list` |
| Cube: `connection refused (…) - check device key and hub` (`net/iothub.c`) | device key ≠ enrollment key (e.g. enrollment re-created after the device was registered), or hub cached in NVS is stale | delete the device in the hub and re-provision, or hold BOOT to wipe NVS |
