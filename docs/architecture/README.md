# Architecture

Diagrams of how the Bluebox Cube is built, drawn from the code on `main`.
They describe what exists; the decisions behind it are in [`docs/adr`](../adr) and the contract between cloud and cube is in [`contracts/`](../../contracts).
Anything the diagrams could not confirm in code is marked **(not verified)**.

| Page | What it shows |
| --- | --- |
| this page | deployment picture, system context, Azure containers, trust boundaries |
| [cloud.md](cloud.md) | components inside the Functions app, every cache in the cloud and on the cube, and five sequence diagrams: GitHub webhook, pairing, voice, firmware update, Claude Code hook |
| [firmware.md](firmware.md) | FreeRTOS tasks, event flow, UI and voice state machines, internal RAM versus PSRAM |
| [hardware.md](hardware.md) | board, LED chain, power, enclosure parts |
| [ci-cd.md](ci-cd.md) | workflows, self-hosted runners on Azure Container Apps, release to OTA |

The diagrams are Mermaid blocks; GitHub renders them in place.

## Deployment

The whole deployment on one picture: the home LAN, the Azure resource group (with the CI runners in their own group) and the SaaS the cloud talks to.
The numbered arrows are explained under the picture.
It was drawn in Claude Design with the official Azure icons from `infra/main.bicep` and `src/Cube.Functions/README.md` as of 2026-11-12. The Mermaid diagrams below win if the two disagree.

![Bluebox Cube deployment: home LAN, Azure resource group, CI runners, SaaS](deployment/deployment.png)

## System context

The cube is a thin client (ADR [0002](../adr/0002-logic-in-azure-cube-is-a-thin-client.md)): every decision is made in the owner's own Azure resource group, and the cube only renders the device twin and reports gestures.
It holds its Wi-Fi credentials and its own device key, nothing else (AGENTS.md rule 3).
Every token for Bluebox, Dynatrace, GitHub and Azure AI stays in Key Vault or behind a managed identity.

```mermaid
flowchart TB
    owner(["Owner"])

    subgraph people["Owner's devices"]
        direction LR
        phone["Phone browser<br/>pairing page"]
        laptop["Laptop browser<br/>cube web panel"]
        cc["Claude Code<br/>cube-hook.sh / .ps1"]
    end

    cube["Bluebox Cube<br/>ESP32-S3, AMOLED, LEDs, mics"]

    subgraph azure["Owner's Azure resource group"]
        direction LR
        hub["IoT Hub + DPS"]
        func["Functions app<br/>Cube.Functions"]
        ai["Azure AI Services<br/>speech + chat model"]
    end

    subgraph ext["External sources, documented APIs only (ADR 0005)"]
        direction LR
        gh["GitHub<br/>App + webhooks,<br/>Copilot agent PRs"]
        bb["Bluebox MCP"]
        dt["Dynatrace Grail<br/>optional"]
    end

    owner -- "touch, hold, talk, lift" --> cube
    owner --> people
    laptop -- "LAN, port 80" --> cube
    phone -- "HTTPS, Entra ID" --> func
    cc -- "hook events, hook token" --> func
    cube <-- "MQTT/TLS: twin, events" --> hub
    cube -- "HTTPS + device key:<br/>hello, voice, firmware" --> func
    hub <-- "twin patches, D2C, C2D" --> func
    func -- "managed identity" --> ai
    gh -- "webhooks (HMAC)" --> func
    func -- "REST as the App" --> gh
    func -- "poll 60 s" --> bb
    func -- "DQL" --> dt
```

Notes:

- GitHub is real-time through webhooks; Bluebox has no outbound webhooks, so it is polled every minute (ADR [0005](../adr/0005-data-sources-public-apis-only.md), limitation L5).
- The GitHub Copilot coding agent has no hook: its sessions are derived from pull requests and issues the GitHub App already reads (ADR [0007](../adr/0007-coding-agents-on-the-cube.md)). With `CUBE_HOOK_CONTEXT=1` the hook also sends a session title (shown on the cube) and the last prompt and answer (voice briefing only; ADR [0023](../adr/0023-session-titles-and-context-for-voice.md)).
- The web panel is served by the cube itself on the local network and never reaches the cloud ([`firmware/main/net/webpanel.c`](../../firmware/main/net/webpanel.c)).
- The browser simulator ([`src/Cube.Simulator`](../../src/Cube.Simulator)) renders the same twin from [`contracts/examples`](../../contracts/examples); it is not connected to the cloud.

## Containers on the Azure side

Everything is one Bicep file, [`infra/main.bicep`](../../infra/main.bicep), deployed by [`scripts/deploy.sh`](../../scripts/deploy.sh).
The Functions app reaches every other resource with its system-assigned identity and Azure RBAC; the only shared keys are the DPS-to-hub link and the hub's Event Hub-compatible endpoint, which Azure requires.

```mermaid
flowchart TB
    subgraph rg["Resource group"]
        direction TB
        easy["App Service authentication<br/>authsettingsV2, Entra ID<br/>excluded: /api/webhooks/github,<br/>/api/pair/start/*, /api/devices/*,<br/>/api/agents/claude-code/events"]
        func["Function App<br/>Flex Consumption FC1, Linux<br/>.NET 10 isolated<br/>system-assigned identity"]
        plan["App Service plan FC1"]
        hub["IoT Hub<br/>F1 or S1<br/>device twins, D2C, C2D"]
        dps["Device Provisioning Service<br/>S1, hashed allocation"]
        st["Storage account<br/>StorageV2, no shared keys<br/>blob: functions-deploy<br/>tables: cube, agents"]
        kv["Key Vault<br/>RBAC, soft delete 7 d"]
        ai["Azure AI Services<br/>kind AIServices, S0, local auth off<br/>Speech + chat deployment"]
    end
    dt["Dynatrace<br/>OTLP/HTTP, outside Azure"]

    easy --> func
    plan --- func
    func -- "IoT Hub Data Contributor,<br/>Event Hubs Data Receiver" --> hub
    dps -- "iothubowner link" --> hub
    func -- "Key Vault Secrets Officer" --> kv
    func -- "Blob Owner, Table + Queue Data Contributor" --> st
    func -- "Speech User, OpenAI User" --> ai
    func -- "logs, metrics, spans<br/>ingest token from Key Vault" --> dt
```

The events trigger reads the hub's Event Hub-compatible endpoint with the `service` policy key, which Bicep stores in Key Vault as `iothub-events-connection` and the app reads as a Key Vault reference: that endpoint does not accept Entra ID.

What lives where:

| Resource | Holds |
| --- | --- |
| Table `cube` | one row per cube: pairing code, key hashes, owner, GitHub installation, workspace, last twin hash ([`DeviceStore.cs`](../../src/Cube.Functions/Infrastructure/DeviceStore.cs)) |
| Table `agents` | hook token hashes per owner and Claude Code sessions ([`AgentStore.cs`](../../src/Cube.Functions/Infrastructure/AgentStore.cs)) |
| Key Vault | GitHub App private key, webhook secret, install-level Bluebox and Dynatrace credentials, the Dynatrace ingest token and OTLP endpoint, per-cube overrides, a cube's pending key until it is approved, the hub events connection ([`SecretNames.cs`](../../src/Cube.Functions/Infrastructure/SecretNames.cs)) |
| IoT Hub twin | `properties.desired.cube` (the state, [`cube-state.schema.json`](../../contracts/cube-state.schema.json)), `desired.pairing`, `reported.cube` |
| AI Services | the chat model deployment and Speech; no keys, Entra tokens only |

DPS exists for the manual enrollment path (an individual enrollment typed into the cube's setup page).
A self-registered cube never talks to DPS: the Functions create its identity in IoT Hub directly when the owner approves it (see [cloud.md, pairing](cloud.md#b-first-boot-and-pairing)).

## Trust boundaries

| Caller | Route or channel | Proof |
| --- | --- | --- |
| Owner on the phone | `/api/pair`, `/api/pair/claim`, `/api/pair/defaults`, `/api/agents/claude-code/token` | Entra ID sign-in through App Service authentication; the code checks the tenant ([`ClientPrincipal.cs`](../../src/Cube.Functions/Pairing/ClientPrincipal.cs)) |
| GitHub | `POST /api/webhooks/github` | HMAC-SHA256 over the body with the webhook secret ([`GitHubWebhook.cs`](../../src/Cube.Functions/Functions/GitHubWebhook.cs)) |
| Cube, before approval | `POST /api/devices/hello` | none; it parks a key and gets a pairing code, and learns nothing about other cubes ([`DeviceHello.cs`](../../src/Cube.Functions/Pairing/DeviceHello.cs)) |
| Cube, after approval | `/api/devices/{id}/voice`, `/api/devices/{id}/firmware…` | `X-Cube-Key`, compared by SHA-256 with the hash stored at approval ([`DeviceKeyAuth.cs`](../../src/Cube.Functions/Pairing/DeviceKeyAuth.cs)) |
| Cube | MQTT to IoT Hub | SAS token signed with the device key ([`firmware/main/net/sas.c`](../../firmware/main/net/sas.c)) |
| Claude Code hook | `POST /api/agents/claude-code/events` | per-owner bearer hook token, stored as SHA-256 ([`ClaudeCodeHook.cs`](../../src/Cube.Functions/Functions/ClaudeCodeHook.cs)) |
| Manual DPS cube | `POST /api/pair/start/{id}` | function key |

## Sources

- [`infra/main.bicep`](../../infra/main.bicep), [`infra/README.md`](../../infra/README.md), [`docs/deploy.md`](../deploy.md)
- [`src/Cube.Functions/Program.cs`](../../src/Cube.Functions/Program.cs), [`src/Cube.Functions/README.md`](../../src/Cube.Functions/README.md)
- [`contracts/sources.md`](../../contracts/sources.md), [`contracts/firmware.md`](../../contracts/firmware.md), [`contracts/voice.md`](../../contracts/voice.md)
- ADRs [0002](../adr/0002-logic-in-azure-cube-is-a-thin-client.md), [0005](../adr/0005-data-sources-public-apis-only.md), [0006](../adr/0006-firmware-updates-through-the-cloud.md), [0007](../adr/0007-coding-agents-on-the-cube.md), [0008](../adr/0008-talking-to-the-cube.md)
