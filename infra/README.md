# Infrastructure

One resource group, one Bicep file, no secrets in parameters.

| Resource | Why |
| --- | --- |
| IoT Hub (F1) | Device twin for the cube state, device-to-cloud events, direct methods |
| Device Provisioning Service (S1) | Per-device identity; the cube holds only its DPS key |
| Storage (StorageV2, no shared keys) | Functions host, Table for pairing codes and poll cursors |
| Key Vault (RBAC) | Bluebox token, Dynatrace credential and ingest token, GitHub App private key, webhook secret |
| Functions (Flex Consumption, .NET 10 isolated) | Webhooks, timer polls, twin writer, direct methods, pairing |

The Functions app has a system-assigned identity with Key Vault Secrets Officer (it stores each cube's pending key and the owner's tokens), IoT Hub Data Contributor and Storage data roles. Logs, metrics and spans go to Dynatrace over OTLP, not to an Azure resource (ADR 0025). Nothing uses connection strings except the DPS ↔ hub link, which Azure requires.

## Deploy

```
az group create -n bluebox-cube -l westeurope
az deployment group create -g bluebox-cube -f infra/main.bicep -p infra/main.bicepparam
```

Then, once:

```
# secrets the Functions read at runtime (names are fixed, see src/Cube.Functions)
az keyvault secret set --vault-name <keyVaultName> -n github-app-private-key -f github-app.pem
az keyvault secret set --vault-name <keyVaultName> -n github-webhook-secret --value <random>
```

Bluebox and Dynatrace credentials are never Bicep parameters. `scripts/deploy.sh` asks for them once and writes them straight to Key Vault (`bluebox-token`, `dynatrace-url`, `dynatrace-credential`). A pairing may add a per-device override. The non-secret install defaults are parameters: `blueboxMcpUrl`, `blueboxWorkspaceId`, `blueboxWorkspaceName`, `ownerObjectId` (the installing account; only it may pair with the defaults and only its cubes read the install-level secrets), `ownerGitHubLogin`, `ownerGitHubInstallationId`. See `docs/deploy.md`, section 4.1.

Pairing endpoints use App Service authentication with an Entra ID app registration: create one (single tenant, redirect URI `https://<functionsHostName>/.auth/login/aad/callback`, expose an API with id `api://<clientId>`) and pass its client id as `pairingClientId`. The GitHub webhook, the device's `pair/start` route and the device routes under `/api/devices/*` (`hello`, firmware updates) are excluded from authentication; the webhook is HMAC-verified, `pair/start` needs the function key, and the device routes check the cube's own key in code.

IoT Hub F1 allows one free hub per subscription. If it is taken, deploy with `-p iotHubSku=S1`.

`az bicep build --file infra/main.bicep` runs in CI; deployment is manual and never part of a workflow.
