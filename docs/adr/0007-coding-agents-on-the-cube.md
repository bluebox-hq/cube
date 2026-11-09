# 7. Coding agents on the cube: Claude Code hooks and the Copilot coding agent

Date: 2026-11-09 · Status: accepted

## Context

The owner runs coding agents next to Bluebox: Claude Code sessions on the laptop and the GitHub Copilot coding agent on GitHub.
They stall silently when they wait for him (a permission prompt, a question, a review), and he only notices when he looks.
The cube already sits on the desk and wakes for things that need him.
ADR 0002 keeps all logic in the cloud and every token away from the device; ADR 0005 allows documented APIs only.

## Decision

The cube gets a third context, "CODING AGENTS", fed by a new optional twin section `agents` (`contracts/cube-state.schema.json`).
It shows, per session, which agent works on which project and whether it is working, waiting for the owner (`needs_approval`, `needs_answer`, `needs_review`), done, failed or idle.
Nothing on it is actionable: the owner answers on the laptop or on GitHub.

### Sources

1. **Claude Code**, through its documented [hooks](https://code.claude.com/docs/en/hooks) ([guide](https://code.claude.com/docs/en/hooks-guide)).
   A small script (`docs/hooks/cube-hook.sh`, `cube-hook.ps1`) runs on `SessionStart`, `UserPromptSubmit`, `PreToolUse`, `PermissionRequest`, `PermissionDenied`, `PostToolUse`, `PostToolUseFailure`, `Notification` (matchers `permission_prompt`, `elicitation_dialog`, `elicitation_url_dialog`, `agent_needs_input`, `elicitation_complete`, `elicitation_response`), `SubagentStop`, `Stop`, `StopFailure` and `SessionEnd`, and posts to `POST /api/agents/claude-code/events`.
   The mapping to states is in `contracts/sources.md` and `Cube.Core/Projection/ClaudeCodeEvents.cs`.
   `idle_prompt` (about 60 s after every finished turn) does not count as a question: it would turn every finished session into "needs you".
   The notification type reaches the script as an argument from its matcher, so the mapping does not depend on a payload field name.
2. **GitHub Copilot coding agent**, derived from data the GitHub App already reads.
   GitHub documents that Copilot, assigned to an issue, [opens a draft pull request linked to it](https://docs.github.com/en/copilot/how-tos/use-copilot-agents/cloud-agent/troubleshoot-cloud-agent) and [requests a review from you when it has finished](https://docs.github.com/en/copilot/how-tos/use-copilot-agents/cloud-agent/use-cloud-agent-on-github); REST assigns it as `copilot-swe-agent[bot]` ([API](https://docs.github.com/en/copilot/how-tos/use-copilot-agents/cloud-agent/use-cloud-agent-via-the-api)).
   Draft Copilot PR → `working`; ready, or review requested from the owner → `needs_review`; failed check run → `failed`; merged or closed → `done`; assigned issue whose timeline links no Copilot PR yet → `working`.
   The agent tasks API has the real task states (`waiting_for_user`, `failed`, ...) but accepts only user-to-server tokens, not the App's installation token, so it is not used.

### Privacy

The twin, the table and the request body carry only: the state, the project folder name (Claude Code) or repository name (Copilot), a tool **name**, `PR #n` / `issue #n` or an error kind, and timestamps.
Never prompts, command text, tool input or output, file paths or contents, diffs, transcript paths or assistant messages.
The hook script strips everything else before sending; the endpoint refuses any body with another field (HTTP 400), so a hook that forwards the raw payload stores nothing.
Session ids are stored as a per-owner SHA-256 prefix.

### Auth

The hook authenticates with a per-owner hook token: "Connect Claude Code" on the pairing page (behind App Service authentication) creates it, shows it once and stores its SHA-256, like a device key.
Creating a new one replaces the old one in a single write of the owner's row, so only the newest token is ever valid; revoking it deletes the owner's sessions.
The events route is excluded from App Service authentication (`infra/main.bicep`) and checks the token itself.
The cube never receives any token; it reads the twin as before.

### Retention and twin writes

A session without activity for 24 h is dropped; `done` and `failed` turn `idle` after 30 min; `working` turns `idle` after 15 min of silence.
Waiting sessions stay until they change or reach 24 h, because silence is what waiting looks like.
Hook events arrive for every tool call; IoT Hub F1 counts every patch.
So the twin is written at once only when a session starts or stops waiting for the owner, or fails; other changes go out with the next minute's poll (and only if the state changed).
Hooks are sent in the background and may arrive out of order; each carries the time it fired and the cloud drops one older than the last applied event of its session.
When the section disappears (last source disconnected) the cloud writes `agents: null`, because twin patches merge.

## Consequences

- One more table (`agents`, created by the Functions) and one more excluded path; no new GitHub App permission or event.
- Copilot costs two REST calls per repository every 5 minutes, plus one per open Copilot PR; webhooks refresh it at once.
- The Copilot author login in pull requests is not documented; the logins are configurable (`GitHub__CopilotLogins`) and must be checked against a real Copilot PR.
- A Copilot session that stops on an error is only seen through a failed check or an idle draft; GitHub documents no REST signal for it reachable with an installation token.
- A question Claude asks in plain text at the end of a turn shows as `done`, not `needs_answer`: telling them apart needs the message text, which never leaves the laptop.
- Firmware hides the context when `agents` is absent, unavailable or has no sessions; a session newly waiting for the owner wakes the cube and jumps to it.
