# Deploying the cloud

The cube needs its own cloud in your Azure subscription. `scripts/deploy.sh` creates it and prints a three-character cloud code; you type that code on the cube.

1. [Quick start](#1-quick-start)
2. [Upgrade](#2-upgrade)
3. [Teardown](#3-teardown)
4. [Advanced](#4-advanced): [install parameters](#41-install-parameters), [GitHub App parameters](#42-github-app-parameters), [troubleshooting](#43-troubleshooting)

Setting the cloud up without the script, a manual device identity and running the Functions locally: [manual-setup.md](manual-setup.md).

## 1. Quick start

### 1.1 Prepare

You need these before you run the script. Steps a and b are required; c and d are optional.

**a. Azure.** A subscription in which you can create a resource group, role assignments (the **Owner** role, or **Contributor** plus **User Access Administrator**) and an app registration in Entra ID. A subscription can hold only one free (F1) IoT Hub. Check with `az iot hub list --query "[?sku.name=='F1'].name" -o tsv`; if it prints a name, set `param iotHubSku = 'S1'` in `infra/main.bicepparam` after the clone in 1.2 (about €25 a month).

**b. GitHub App.** It lets the cloud read your repositories and merge a pull request when you hold the cube.

1. Open `https://github.com/settings/apps/new`. For repositories in an organization, use the organization's *Settings → Developer settings → GitHub Apps → New GitHub App* instead. In an organization only an **owner** can install the App (step 5); a GitHub App manager can create it but not install it, so have an owner do step 5 and give you the installation id.
2. Fill it in:
   - **GitHub App name**: `<your-login>-bluebox-cube`;
   - **Homepage URL**: any URL, for example your fork;
   - **Webhook → Active**: leave it ticked, or **Subscribe to events** below does not show. **Webhook URL**: `https://example.com/` for now. **Secret**: empty. The real URL and secret come from `deploy.sh` in 1.2; you replace them in 1.3. Until then GitHub's deliveries to example.com fail, which does no harm;
   - **Repository permissions**:
     - Metadata: Read-only;
     - Contents: Read and write;
     - Pull requests: Read and write;
     - Issues: Read-only;
     - Checks: Read-only;
     - Actions: Read-only.
   - **Subscribe to events**: Issues, Pull request, Pull request review, Check suite, Workflow run, Push. Each event shows up only after its permission above is set, and only while the webhook is active.
   - **Where can this GitHub App be installed?**: Only on this account.
3. Select **Create GitHub App**. Note the **App ID** at the top of the page.
4. Under **Private keys**, select **Generate a private key**. A `.pem` file downloads.
5. Select **Install App** in the App's left menu, pick your account or organization, choose **Only select repositories**, then pick the repositories the cube should show (at most 20).
6. After the install, the browser is on `https://github.com/settings/installations/<number>` (for an organization `https://github.com/organizations/<org>/settings/installations/<number>`). Note that number: it is the **installation id**.

**c. Bluebox access token** (for Bluebox findings and sessions on the cube). In Bluebox:
1. Open your profile menu, then **Account → Access tokens → Create token**.
2. Copy the token. The token carries your full Bluebox identity, so paste it only into the script.

**d. Dynatrace tokens** (for the Environment screen and the cloud's own telemetry). Create one or both of these:

| Token | Used for | Where | Scopes |
| --- | --- | --- | --- |
| Platform token | the cube reads problems, services, hosts and logs | **My platform tokens** (`https://myaccount.dynatrace.com/platformTokens`), for your environment | `storage:buckets:read`, `storage:events:read`, `storage:metrics:read`, `storage:entities:read`, `storage:logs:read` |
| Access token (ingest) | the cloud sends its logs, metrics and spans to Dynatrace | the environment: **Access tokens → Generate new token** | `logs.ingest`, `metrics.ingest`, `openTelemetryTrace.ingest` |

You also need the environment URL, `https://<id>.apps.dynatrace.com`.

### 1.2 Deploy

1. Open Azure Cloud Shell (`shell.azure.com`, or the `>_` icon in the Azure portal) in **Bash**.
2. Upload the `.pem` from step b: **Manage files → Upload**. It lands in `~`.
3. Run, with your App ID:

   ```sh
   git clone https://github.com/bluebox-hq/cube.git ~/bluebox-cube 2>/dev/null; cd ~/bluebox-cube && git pull -q
   GH_APP_ID=<app-id> bash scripts/deploy.sh
   ```

4. Answer the questions: your GitHub login, the installation id, then the tokens from steps c and d. Tokens are typed hidden. Press Enter to skip an optional value.

The script stores the `.pem` in Key Vault and deletes the local file. At the end it prints:

```
  ┌──────────────────────────────┐
  │   CLOUD CODE:   K7P          │
  └──────────────────────────────┘
  ...
  Webhook URL    https://<host>/api/webhooks/github   <- set it in the GitHub App settings
  ...
  Webhook secret (new, also in ~/webhook.secret): copy it into the GitHub App now
```

Below that it lists every install parameter and whether each token was accepted.

### 1.3 Point the webhook at the cloud

1. In the GitHub App: **Settings → Webhook**. For an organization App, open it from the organization's settings.
2. **Active** stays ticked.
3. **Webhook URL**: replace `https://example.com/` with the `Webhook URL` the script printed.
4. **Webhook secret**: the content of `~/webhook.secret`.
5. Select **Save changes**.
6. Delete the local copy of the secret: `rm ~/webhook.secret`.

Check it: **Advanced → Recent Deliveries**, open the first delivery (`ping`), select **Redeliver**. It should show 200.

### 1.4 Pair the cube

Type the cloud code on the cube, then pair it on your phone: [user guide, Pairing a cube](user-guide.md#pairing-a-cube).

## 2. Upgrade

**Everything (code, infrastructure, settings).** Run the same commands as in [1.2](#12-deploy), in Cloud Shell:

```sh
cd ~/bluebox-cube && git pull -q && bash scripts/deploy.sh
```

On a re-run the script:
- keeps the cloud code, the stored tokens and the answers in `~/bbcube.env`;
- asks only for what is still missing.

Release notes say when a release changes infrastructure.

**Code only, from a release, without a clone.** [User guide, Updating the cloud to a new release with the Azure CLI](user-guide.md#updating-the-cloud-to-a-new-release-with-the-azure-cli).

**The cube's firmware.** The cubes update themselves from the cloud. Settings: [user guide, Settings](user-guide.md#settings) (**Firmware**).

## 3. Teardown

The names are in `~/bbcube.env` (`RG`, `FUNC`, `KV`, `APPID`).

```sh
. ~/bbcube.env
az group delete -n "$RG" --yes
az keyvault purge -n "$KV"      # otherwise the vault name stays reserved for 7 days
az ad app delete --id "$APPID"  # the pairing page's app registration
rm ~/bbcube.env
```

If voice was on, purge its AI Services resource too, or the name stays blocked for 48 hours. Get the name and region with `az cognitiveservices account list-deleted -o table`, then:

```sh
az cognitiveservices account purge -g "$RG" -n <name> -l <region>
```

Then:
- **GitHub:** open the App, then **Advanced → Delete GitHub App**. This also removes its installation.
- **Bluebox:** revoke the token under **Account → Access tokens**.
- **Dynatrace:** revoke the platform and ingest tokens.
- **Cube:** hold BOOT for 5 seconds to erase Wi-Fi and the cube's identity.

## 4. Advanced

### 4.1 Install parameters

`deploy.sh` asks for each value once. The answers that are not secret go to `~/bbcube.env`. Tokens go to Key Vault only, never to a command line, `~/bbcube.env` or Bicep.

| Question | Environment variable | Stored as | Empty means |
| --- | --- | --- | --- |
| GitHub App id | `GH_APP_ID` | `~/bbcube.env`, app setting `GitHub__AppId` | no GitHub data |
| Path to the `.pem` (asked only when none is found in `~`) | `GH_PEM` | Key Vault `github-app-private-key` | no GitHub data |
| Your GitHub login | `OWNER_LOGIN` | app setting `Owner__GitHubLogin` | asked on the pairing page |
| Installation id | `OWNER_INSTALLATION_ID` | app setting `Owner__GitHubInstallationId` | asked on the pairing page |
| Bluebox MCP URL | `BLUEBOX_MCP_URL` | app setting `Sources__BlueboxMcpUrl` | `https://app.bluebox.ai/v1/mcp` |
| Bluebox workspace id / name | `BLUEBOX_WORKSPACE_ID`, `BLUEBOX_WORKSPACE_NAME` | app settings `Owner__BlueboxWorkspace*` | the token's default workspace |
| Bluebox access token | `BLUEBOX_TOKEN` | Key Vault `bluebox-token` | asked on the pairing page |
| Dynatrace environment URL | `DYNATRACE_URL` | Key Vault `dynatrace-url` | no Environment screen |
| Dynatrace platform token (asked only with the URL) | `DYNATRACE_TOKEN` | Key Vault `dynatrace-credential` | no Environment screen |
| Dynatrace ingest token | `DYNATRACE_INGEST_TOKEN` | Key Vault `dynatrace-ingest-token` | no telemetry export |
| Dynatrace OTLP endpoint (asked only with the ingest token) | `DYNATRACE_OTLP_ENDPOINT` | Key Vault `dynatrace-otlp-endpoint` | no telemetry export; the default is derived from the environment URL: `https://<id>.live.dynatrace.com/api/v2/otlp` |

Where the cloud goes is set by these variables. Set them on the first run; the script saves them to `~/bbcube.env`.

| Variable | Default | |
| --- | --- | --- |
| `RG` | `rg-bbcube` | resource group |
| `LOC` | `northeurope` | region |
| `NAME` | `bbcube` | prefix of every resource name |
| `VOICE_LOCATION` | `LOC` | region of the voice resource; on the command line it replaces the saved value |
| `SUB` | the current `az` subscription | subscription |

**Without a terminal** (CI), the script takes every value from the environment variables above and skips what is missing.

**Changing an answer.** Edit or delete its line in `~/bbcube.env`, then run the script again.

**Lost `~/bbcube.env`** (for example a new Cloud Shell storage). Without it the script picks a new cloud code, and the cubes know only the old one. Run it with the old code in lower case, plus `RG`, `LOC` or `NAME` if you changed them:

```sh
CODE=k7p bash scripts/deploy.sh
```

The tokens are still in Key Vault and are kept.

**Replacing a token.** Run the script again and answer `n` to "Keep it?". The cloud uses the new Bluebox or Dynatrace platform token from its next poll, within a minute. A new ingest token or OTLP endpoint takes effect after `az functionapp restart -g <rg> -n <functions-name>`.

**Who uses the stored values.** Only the account that ran `deploy.sh` pairs a cube with the code alone. Only that account's cubes read the stored Bluebox and Dynatrace values. Anyone else in the tenant fills in their own token, login and installation id on the pairing page. To hand the cloud to another account, that account runs `deploy.sh`.

**Free IoT Hub already in use.** A subscription has one F1 hub. If it is taken, set `param iotHubSku = 'S1'` in `infra/main.bicepparam` before you run the script. S1 costs about €25 a month.

**Voice.**
- The voice resource is created in `VOICE_LOCATION` with a `gpt-5.4-mini` deployment of 20 000 tokens per minute.
- If the deployment fails with `InsufficientQuota`, or because that region has no fast transcription, run again with another region, e.g. `VOICE_LOCATION=swedencentral bash scripts/deploy.sh`.
- Then delete the resource left in the old region.
- To deploy without voice, set `param voiceEnabled = false` in `infra/main.bicepparam`.

**What gets created**, in one resource group:

| Resource | Name | Cost |
| --- | --- | --- |
| Function App on Flex Consumption | `<NAME>-<code>`, plan `<NAME>-plan` | within the monthly free grant |
| IoT Hub F1 (or S1) | `<NAME>-hub-<suffix>` | free (S1 about €25 a month) |
| Device Provisioning Service | `<NAME>-dps-<suffix>` | cents |
| Storage account | `<NAME><suffix>` | cents |
| Key Vault | `<NAME>-kv-<suffix>` | cents |
| Azure AI Services (voice) | `<NAME>-voice-<suffix>` | per question |
| App registration (Entra ID) for the pairing page sign-in | `<NAME>-pairing` | free |

**Old monitoring resources.** A cloud deployed before telemetry went to Dynatrace still has Application Insights and Log Analytics. The script does not delete them. Delete them once:

```sh
az resource delete -g <rg> -n <name>-ai --resource-type Microsoft.Insights/components
az resource delete -g <rg> -n <name>-logs --resource-type Microsoft.OperationalInsights/workspaces
```

### 4.2 GitHub App parameters

| Field | Value |
| --- | --- |
| GitHub App name | `<your-login>-bluebox-cube`. It must be unique on GitHub; with `bluebox-cube` in the name, `deploy.sh` finds the downloaded `.pem` in `~` by itself |
| Homepage URL | any URL |
| Callback URL | empty |
| Request user authorization (OAuth) during installation | off |
| Webhook → Active | on; GitHub shows the events only for an active webhook |
| Webhook URL | `https://example.com/` at creation, then the `Webhook URL` printed by `deploy.sh`, `https://<host>/api/webhooks/github` ([1.3](#13-point-the-webhook-at-the-cloud)) |
| Webhook secret | the content of `~/webhook.secret` (made by `deploy.sh`, stored as Key Vault `github-webhook-secret`) |
| Where can this GitHub App be installed? | Only on this account |

Repository permissions:

| Permission | Access | Used for |
| --- | --- | --- |
| Metadata | Read | list of repositories (mandatory) |
| Contents | Read and write | merging a pull request; reading firmware releases |
| Pull requests | Read and write | pull requests, reviews, the merge and its comment |
| Issues | Read | issues and their types |
| Checks | Read | check runs on a pull request |
| Actions | Read | needed to subscribe to `workflow_run` |

Events to subscribe to: **Issues**, **Pull request**, **Pull request review**, **Check suite**, **Workflow run**, **Push**.

Branch rulesets still apply to a merge from the cube. A rule such as a required review makes the merge fail with GitHub's message.

### 4.3 Troubleshooting

The cloud's own warnings and errors: in Dynatrace, `fetch logs | filter service.name == "bluebox-cube-functions" and in(loglevel, {"WARN", "ERROR"})`. Without the ingest token, look at the Function App's **Log stream** in the Azure portal.

| Symptom | Cause | Fix |
| --- | --- | --- |
| Deployment fails: a free IoT Hub already exists | one F1 hub per subscription | [S1](#41-install-parameters) |
| Deployment fails: `InsufficientQuota`, or no fast transcription in the region | voice model quota or region | [another `VOICE_LOCATION`](#41-install-parameters) |
| Deployment fails: "There is already a site linked to the specified Flex Consumption serverfarm" | an older Function App is still on `<NAME>-plan` | the script asks to delete it; answer `y`, or run the `az functionapp delete` it prints. Key Vault, hub and secrets stay |
| Deployment fails: the name of an AI Services resource is taken | a deleted voice resource is still soft-deleted (48 h) | `az cognitiveservices account purge` ([Teardown](#3-teardown)) |
| Summary line `Functions … (NOT answering yet …)` | the app is still starting, or the code upload failed | wait a minute; open the Function App in the portal; run the script again |
| Summary line `Bluebox token stored, but Bluebox answered 401/403` | token wrong or revoked | new token in Bluebox; [replace it](#41-install-parameters) |
| Summary line `Dynatrace stored, but … answered …` | wrong URL or missing scopes on the platform token | check the URL and the [scopes](#11-prepare) |
| Summary line `Telemetry stored, but … refused the ingest token` | missing scopes on the ingest token | [scopes](#11-prepare) |
| Summary line `GitHub App id not set yet` | `GH_APP_ID` was empty | `GH_APP_ID=<id> bash scripts/deploy.sh` |
| Webhook delivery 401 | secret in GitHub differs from `github-webhook-secret` | `az keyvault secret show --vault-name <kv-name> -n github-webhook-secret --query value -o tsv`, paste it into the App |
| Webhook delivery 200 `{"refreshed":0}` | the cube was paired with another installation id | pair again with the id from [step b](#11-prepare) |
| Pairing page: "no repositories on that installation" | the App is installed with no repositories, or the id is wrong | GitHub → Settings → Applications → the App → **Configure** → add repositories |
| Pairing page: sign-in loops or `AADSTS50011` | the app registration lacks the redirect URI | run the script again; it sets `https://<host>/.auth/login/aad/callback` |
| `/api/pair/claim` 401 after signing in | the account is not in the tenant of the deployment | sign in with an account of that tenant |
| Merge from the cube fails with 403 | the App lacks Contents: write, or a branch ruleset blocks it | [permissions](#42-github-app-parameters); the ruleset still applies |
| 403 from Key Vault, IoT Hub or Storage right after the first deployment | role assignments take 5–10 minutes | wait, then `az functionapp restart -g <rg> -n <functions-name>` |
| A source on the cube shows `not_connected` | the token for it is missing or refused | the summary line of `deploy.sh`; [replace the token](#41-install-parameters) |
