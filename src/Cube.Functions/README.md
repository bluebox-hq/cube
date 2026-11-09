# Cube.Functions

Azure Functions (.NET 10 isolated). Reads the sources from ADR 0005, projects the state with `Cube.Core`, writes the device twin, answers device requests and merges PRs.

| Function | Trigger | Does |
| --- | --- | --- |
| `PollTimer` | every minute | refresh every paired cube (Bluebox has no webhooks) |
| `GitHubWebhook` | `POST api/webhooks/github` | verify HMAC, refresh the cubes on that installation |
| `DeviceEvents` | IoT Hub events | `put_down`, `orientation` (pause), `get_report` → `report`, `issue_hold_token` → `hold_token`, `hold_merge` → `merge_result` |
| `PairingStart` | `POST api/pair/start/{deviceId}` (function key) | issue a one-time code and put it in the twin |
| `PairingClaim` | `POST api/pair/claim` (Entra ID via App Service auth) | bind owner, GitHub installation, Bluebox token (+ optional Dynatrace) to the cube; only the code is required when the signed-in user is the install owner (`Owner__ObjectId`) and the cloud has install defaults |
| `FirmwareCheck` | `GET api/devices/{deviceId}/firmware` (device key, `X-Cube-Key`) | newest release on the cube's channel newer than its version, or 204 (ADR 0006, `contracts/firmware.md`) |
| `FirmwareImage` | `GET api/devices/{deviceId}/firmware/{version}/image` (device key) | stream the release's app image from GitHub to the cube, size-capped to one OTA slot |
| `PairingDefaults` | `GET api/pair/defaults` (Entra ID via App Service auth) | which install defaults the signed-in user may use (none unless they are the install owner; no secret values), so the page can mark fields optional |
| `ClaudeCodeConnect` | `GET`/`POST`/`DELETE api/agents/claude-code/token` (Entra ID via App Service auth, `X-Cube-Request: 1` to change) | "Connect Claude Code" on the pairing page: whether a hook token exists, create or replace it (shown once, SHA-256 stored), revoke it and forget the sessions (ADR 0007) |
| `ClaudeCodeHook` | `POST api/agents/claude-code/events` (hook token, excluded from App Service auth) | a Claude Code hook event from `docs/hooks` → session state in table `agents`; the twin is written at once only when a session starts or stops waiting for the owner, or fails, otherwise at the next poll |

Secrets live in Key Vault (`Infrastructure/SecretNames.cs`); the device never receives one. Sources are in `Sources/`: `BlueboxMcpSource` over a minimal MCP client, `GitHubAppSource` over Octokit with GitHub App auth, `DynatraceGrailSource` over `GrailQueryClient` (DQL on Grail, Platform Storage Query v1, platform token). Each secret is read per device first, then, only for cubes paired by the install owner, from the install-level entry `scripts/deploy.sh` wrote (`SourceFactory`). Dynatrace telemetry (log scans) is cached per environment and credential for 15 minutes, failures included.

Run locally: copy `local.settings.json.example` to `local.settings.json`, sign in with `az login` (DefaultAzureCredential), `func start`.
