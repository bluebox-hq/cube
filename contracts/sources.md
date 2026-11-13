# Data sources

Per ADR 0005. Everything here is read by `src/Cube.Functions`; nothing here is reachable from the device.

## Bluebox MCP

| | |
| --- | --- |
| Endpoint | `https://app.bluebox.ai/v1/mcp`, MCP Streamable HTTP (JSON-RPC over HTTP) |
| Docs | Bluebox user guide, "Connect a Coding Agent" |
| Auth | `Authorization: Bearer <access token>` (Account → Access tokens); optional `X-Workspace-Id` |
| Secret storage | Key Vault secret `bluebox-token-<deviceId>`; entered on the phone during pairing |
| Poll | timer trigger every **60 s**; `list_services` every **5 min**; twin patched only on change |
| Failure | HTTP 401/403 → `sources.bluebox = "not_connected"` and a pairing hint; other errors or timeouts (10 s) → `source_error`, last good state kept with its timestamp |

Tools and the fields used:

| Tool | Used for | Fields |
| --- | --- | --- |
| `list_investigations` | Investigations screen, Findings (MCP-only tier), 30-day history | `investigation_id`, `title`, `status`, `investigation_status`, `severity`, `signals_count`, `created_at`, `updated_at`, `resolved_at`; filters `since` (7 d for screens, 30 d for history), `investigation_status`; paged by `cursor` |
| `get_investigation` | Report screen | header fields + `report_sections[]` keyed `summary`, `impact`, `root_cause`, `recommendation`, `evidence`, `tracking_issue`, `investigation_metadata` (markdown, may be `markdown_truncated`) |
| `list_services` | Entities needing attention (MCP-only tier) | `entity_id`, `service_name`, `environment`, `health`, `problem_count`; filter `has_problems=true` |
| `list_workspaces` | Workspace picker during pairing | ids and names |

Mapping of `investigation_status` to the cube: `open`, `investigating` → Investigating · `resolved`, `completed` → Resolved · `escalated` → Needs you · `archived`, `cancelled` → not shown.

`ask` / `get_ask_result` are never called, also not for talking to the cube: spoken answers come only from the cube's own twin ([voice.md](voice.md), ADR 0008).

Report details are not stored in the twin. The device sends a `get_report` message and the cloud answers with a `report` cloud-to-device message carrying the same `requestId` (see `cube-state.schema.json`, `events` and `replies`). IoT Hub direct methods only go cloud → device, so every device-initiated request uses this message pair.

## Dynatrace (own environment, optional)

| | |
| --- | --- |
| Applies when | the workspace's Dynatrace environment is the user's own and they can create a read credential |
| Preferred auth | OAuth client (client credentials) or platform token; DQL via Grail. Scopes: `storage:events:read`, `storage:metrics:read`, `storage:spans:read`, `storage:buckets:read` |
| Fallback auth | classic API token: `problems.read`, `metrics.read`, `entities.read` → Problems API v2, Metrics API v2, Entities API v2 |
| Secret storage | Key Vault `dynatrace-url-<deviceId>`, `dynatrace-credential-<deviceId>` |
| Poll | every **60 s** |
| Failure | missing credential → every Dynatrace-backed section `unavailable` with `dynatrace_not_connected`; errors → `source_error` |

Queries (DQL, preferred):

| Section | Query (sketch) |
| --- | --- |
| Findings | `fetch dt.davis.problems \| filter status == "OPEN" \| sort severity desc, start desc \| limit 5` |
| Requests/min | `timeseries requests = sum(dt.service.request.count), by:{} , interval: 1m, from: now()-1h` |
| Telemetry events/min | `timeseries events = sum(dt.ingest.events), interval: 1m, from: now()-1h` (verify metric key) |
| Entities needing attention | `fetch dt.entity.service`, `dt.entity.host`, `dt.entity.database` joined on open problems |
| Top services (ADR 0021) | `timeseries { requests = sum(dt.service.request.count), failures = sum(dt.service.request.failure_count), p95 = percentile(dt.service.request.response_time, 95) }, by: { dt.entity.service }, interval: 5m, from: now() - 1h` (verify metric keys; response time in µs) |

Scope names, metric keys and token UI paths must be verified against current Dynatrace docs before implementation.

## GitHub

| | |
| --- | --- |
| Auth | GitHub App installed on the user's repositories; installation token per request |
| Permissions | `issues: read`, `pull_requests: write` (merge), `checks: read`, `contents: read`, `metadata: read` |
| Events (webhooks) | `issues`, `pull_request`, `pull_request_review`, `check_suite`, `workflow_run`, `push`; HMAC verified before parsing |
| Reconcile | full re-read every **15 min** to heal missed webhooks |
| Used for | PR list and state, Assigned to me, merge (ADR 0004), 30-day issue/PR history, "while you were away" counts; firmware releases of `Firmware__Repository`, proxied to the cube (ADR 0006, [firmware.md](firmware.md)) |

Issues and PRs "by Bluebox" are those created by the Bluebox GitHub App or bot account; the login is configured per deployment, not hard-coded.

## Availability model

Every section in the twin is either

```json
{ "state": "ok", ... }
```

or

```json
{ "state": "unavailable", "reason": "not_supported_by_source" | "dynatrace_not_connected" | "source_error", "asOf": "2026-11-05T14:00:00Z" }
```

`asOf` is the last successful read, when there was one. The device shows the reason in the screen's empty state; the simulator must render all three.

## Coding agents (ADR 0007)

The `agents` section of the twin. Two sources, both optional; the section is left out when neither is connected.

### Claude Code

| | |
| --- | --- |
| Transport | Claude Code [hooks](https://code.claude.com/docs/en/hooks) run `docs/hooks/cube-hook.sh` (or `.ps1`), which posts to `POST /api/agents/claude-code/events` |
| Auth | `Authorization: Bearer <hook token>`; the token is created with "Connect Claude Code" on the pairing page, shown once, stored as SHA-256 in table `agents` (one row per owner in partition `hookowner` names the only valid token; `hooktoken` indexes hash → owner), replaced or revoked there |
| Body | `{"event","session","project","tool"?,"notification"?,"kind"?,"at"?,"title"?,"prompt"?,"answer"?}`, strings only, at most 8 KB; `title`, `prompt` and `answer` only when the owner set `CUBE_HOOK_CONTEXT=1` ([ADR 0023](../docs/adr/0023-session-titles-and-context-for-voice.md)): `title` = the session's `session_title`, `prompt` = the prompt of a `UserPromptSubmit`, `answer` = the `last_assistant_message` of a `Stop`; the cloud cuts and redacts them (title 48 characters, prompt 500, answer 1 000). Also in the body: `at` (`at` = laptop time in ms when the hook fired; the script sends requests in the background, so an event older than the last applied one of its session is dropped); any other field is refused with HTTP 400, so a hook that forwards Claude Code's whole payload stores nothing |
| Stored | per owner and hashed session id: project folder name, state, tool name or error kind, the title, the last prompt and the last answer (the last two only for the voice briefing, never in the twin), `since`, `updatedAt` and the last applied `at` (table `agents`, partition `cc-<owner>`, written with optimistic concurrency); rows older than 24 h are deleted when read (with their ETag, so a session refreshed meanwhile stays); revoking the token deletes them all |
| Twin | written at once when a session starts or stops waiting for the owner, or fails; every other change waits for the poll timer (60 s). The immediate write reuses the last source reads (Copilot included) and never polls. When the section disappears it is sent as `null`, because a twin patch merges |

Event → state:

| Hook event | State | Detail |
| --- | --- | --- |
| `SessionStart` (`startup`, `resume`, `clear`, `fork`) | `idle` | |
| `SessionStart` (`compact`) | unchanged | |
| `UserPromptSubmit` | `working` | |
| `PreToolUse` | `working` (`needs_answer` for `AskUserQuestion`) | tool name |
| `PermissionRequest`, `Notification` `permission_prompt` | `needs_approval` | tool name |
| `PostToolUse`, `PostToolUseFailure`, `PermissionDenied` | `working` | tool name |
| `Notification` `elicitation_dialog`, `elicitation_url_dialog`, `agent_needs_input`; `Elicitation` | `needs_answer` | |
| `Notification` `elicitation_complete`, `elicitation_response` | `working` | |
| `Notification` `idle_prompt` and the other types | unchanged | |
| `SubagentStop` | unchanged (refreshes a working session) | |
| `Stop` | `done` | |
| `StopFailure` | `failed` | error kind (`rate_limit`, ...) |
| `SessionEnd` | session removed | |

### GitHub Copilot coding agent

| | |
| --- | --- |
| Transport | the GitHub App above: the same webhooks trigger a refresh; the timer re-reads every 5 min (`GitHub__CopilotPollInterval`) |
| Calls | per repository: `GET /repos/{o}/{r}/pulls?state=all&sort=updated` (one page of 30), `GET /repos/{o}/{r}/issues?state=open&since=<24 h>` (one page of 30), for each open Copilot pull request `GET /repos/{o}/{r}/commits/{sha}/check-runs`, and for each open issue assigned to Copilot `GET /repos/{o}/{r}/issues/{n}/timeline` (its `cross-referenced` pull requests link the issue to Copilot's PR) |
| Who is Copilot | pull request author or issue assignee in `GitHub__CopilotLogins` (default `Copilot`, `copilot-swe-agent[bot]`, `copilot-swe-agent`); `GitHub__CopilotDetection=false` switches it off |
| Permissions | the existing `issues: read`, `pull_requests`, `checks: read`, `metadata: read`; no new event |
| Failure | `sources.copilot = error`, last good work kept with its time (same cache as the other sources) |

Work → state: open draft pull request → `working` (`PR #41`) · ready for review, or a review requested from the owner → `needs_review` · a failed or timed-out check run on its head → `failed` (`PR #41 checks`) · merged or closed → `done` (counted from the check's completion) · open issue assigned to Copilot whose timeline links no Copilot pull request → `working` (`issue #12`). A timer refresh within the interval reuses the last result with its status; a failed read stays `error` until a read succeeds.

### Retention

Applied by the projection on every write: a session without activity for 24 h is dropped; `done` and `failed` turn `idle` after 30 min; `working` turns `idle` after 15 min without an event. Sessions waiting for the owner stay until they change or reach 24 h.
