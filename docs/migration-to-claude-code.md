# Moving the work into Claude Code

Until 2026-11-11 the cube was built from one claude.ai chat with subagents.
From now on the work continues in Claude Code sessions (in the cloud or on the owner's machine) on this repository.
This page says where the context lives, how the cloud environment is set up, which rules hold, what is open, and how to start.

## Where the context lives now

| What | Where |
| --- | --- |
| Rules for every agent | [`AGENTS.md`](../AGENTS.md), then [`CLAUDE.md`](../CLAUDE.md) |
| Decisions | [`docs/adr`](adr) (0001–0010 accepted or proposed; 0011–0017 proposed in this change) |
| How it is built | [`docs/architecture`](architecture/README.md) |
| Electronics, wiring, parts | [`docs/hardware`](hardware/README.md), [`docs/hardware/bom.md`](hardware/bom.md) |
| Enclosure and printing | [`docs/enclosure`](enclosure/README.md) |
| Design system | [`docs/design/system`](design/system/README.md) |
| What happened and why | [`docs/history`](history/README.md) |
| Agents | [`docs/agents`](agents/README.md), [`.claude/agents/`](../.claude/agents) |
| Skills | `.claude/skills/`: `ci-gate`, `pr-review`, `release` |
| Hooks | [`.claude/settings.json`](../.claude/settings.json) runs [`docs/hooks/cube-hook.sh`](hooks/README.md) so the cube shows this session |
| Deploy and runners | [`docs/deploy.md`](deploy.md), [`docs/ci-runner.md`](ci-runner.md) |
| Older state | [`docs/HANDOFF.md`](HANDOFF.md) (2026-11-09, historical) |

The claude.ai chat and its design canvases stay on the owner's account and machine; what matters from them is in the pages above.

## Cloud environment

Set in the Claude Code cloud environment ("Environment variables"); names only, values never in the repository or the chat.

| Variable | Used by | Where the value comes from |
| --- | --- | --- |
| `CUBE_HOOK_URL` | `docs/hooks/cube-hook.sh` | the Function's agents events URL, `https://bbcube-<code>.azurewebsites.net/api/agents/claude-code/events` |
| `CUBE_HOOK_TOKEN` | `docs/hooks/cube-hook.sh` | the pairing page, "Connect Claude Code" (shown once; "Replace the token" to rotate) |

Without them the hook does nothing.
The deploy script reads its own file of install parameters on the owner's machine (see [`docs/deploy.md`](deploy.md)); it is not needed in the cloud environment, because agents never deploy.

### Network allowlist

"Custom" network access with these domains, or the defaults plus:

| Domain | Why |
| --- | --- |
| `bbcube-<code>.azurewebsites.net` | the cube hook |
| `github.com`, `api.github.com`, `codeload.github.com`, `objects.githubusercontent.com` | git, `gh api`, release assets |
| `api.nuget.org` | `dotnet restore` |
| `registry.npmjs.org`, `playwright.azureedge.net` | simulator and its smoke test |
| `pypi.org`, `files.pythonhosted.org` | the contract schema check (`jsonschema`) |
| `components.espressif.com`, `dl.espressif.com`, `github.com/espressif` | ESP-IDF managed components, if building firmware locally |

Firmware builds normally run in CI on the Container Apps runners (ADR [0013](adr/0013-ci-on-own-container-apps-runners.md)); a session does not need ESP-IDF.

## Owner rules

Never:

- buy anything: write the list, the owner orders;
- merge, tag, release, force-push or delete branches; never resolve review threads for the owner;
- deploy to the owner's Azure: he runs `scripts/deploy.sh`;
- edit an accepted ADR (write a new one);
- give the cube a token of any kind;
- commit secrets, `local.settings.json`, or private identifiers (subscription, tenant, App or installation ids, host names, cloud codes, LAN addresses, e-mail addresses);
- echo a token pasted into the chat: treat it as exposed and say it must be regenerated;
- add brand marks: the Bluebox name and logo are Dynatrace's; only the repository's mark and the owner-supplied GitHub mark;
- publish anything in the owner's voice without his approval.

Ask before: adding a dependency (including fonts and other assets), changing `contracts/`, touching `infra/`, adding anything to `docs/adr/`.

Working style:

- Reply to the owner in Polish, briefly and to the point; code, comments, commits, docs and UI strings in English.
- Give results he can act on: the PR link, the CI run with the `firmware` artifact, the exact flash offset (app at 0x20000 keeps settings; merged at 0x0 erases them), one copy-paste snippet for zsh.
- Check logs and history before asserting; admit mistakes plainly; say what was not verified on hardware.
- Small PRs, one concern, based on `main`, never stacked; Conventional Commits with the folder as scope; one worktree per branch; `gh api` REST.
- Follow the latest instruction on who does the work: sometimes background agents, sometimes the main session itself.
- Previews (renders from the real code) before flashing, then the real cube.

## Open items (2026-11-11)

### Owner decisions

1. Default LED chain: keep `CUBE_LED_TOP_RING=n` (v4.2) or `y` until the strip is soldered; accept ADR 0010.
2. Accept ADRs 0011–0017 (or change them).
3. ESP-IDF: pin 5.5.1 or keep `v5.5` as CI and the runner image do.
4. Memory report in Status and the boot log, and an internal-RAM budget (ADR 0012).
5. REPO field red also for `changes_requested` without failing checks.
6. Enclosure: v4.2 files into the repository, draft PR #19, side logo walls as slide-in panels, per-LED lamps.
7. Clear filament: PLA or PETG.
8. Speaker upgrade after testing PR #69; wake word deferred or dropped; rebranding of the cube's name and logo; transparent OLED.
9. Guard set-up: `permissions.deny` in `.claude/settings.json`; the cloud stop hook that says "commit and push"; reviewers read-only or allowed to fix.
10. Monthly runner-image rebuild.

### In progress

- Voice with the full owner state and model tools, and a CNN-style ticker line: approved 2026-11-11, not built; needs a new ADR (changes ADR 0008 point 4) and a contract change; the owner wants the main session to do it, not agents.

### To check on the cube

- v0.21.x: web panel loads; boot sound on power-on; sleep clock digits sharp; router shows `bluebox-cube`; voice smooth and louder; friendly boot; Lights tab; pairing link.
- Restart on pickup or first voice hold: capture `liveness: reset reason N`.
- Conversation thresholds on real hands; sleep clock at 25 % brightness, time zone, "--:--" before SNTP.

### Hardware and printing

- Reprint A, B and the carrier one per plate; check C's inlays.
- Identify the 4-wire strip (WS2813?) and its BIN pin before soldering; rewire to v4.2, then flash the default firmware.
- Battery adapter: get the pigtail, check BAT polarity.

### Cloud and operations

- Delete the old resource group once the new cloud is confirmed; confirm the GitHub App webhook URL and secret.
- New hook token from the pairing page, then `CUBE_HOOK_TOKEN` in the cloud environment.
- Runner PAT expiry: rerun `setup-runner.sh` with a new token.
- `deploy.sh` fixes: clear error without `az login`, no new code when a cloud exists, macOS compatibility.
- Voice error messages that tell no network, a cloud error and voice not set up apart.

### Docs debt

- Refresh or retire `docs/HANDOFF.md`; README hardware line ("3 × 8-LED rings"); AGENTS.md rule 3 (DPS key), its Layout table and rule 6 (point to `docs/design/system`); `contracts/sources.md` (install-level Dynatrace secrets); `hardware/SPEC.md` for v4.2; `CONTRIBUTING.md` releases; the `ci-gate` and `release` skills (see the audit list in the PR that added this page).

## Starter prompt

Paste this into a new Claude Code session on the repository:

```text
You work on pawel-siwek/bluebox-cube. Read AGENTS.md, CLAUDE.md and docs/migration-to-claude-code.md first, then the ADRs and docs they point to for the task.
Reply to me in Polish, briefly. Code, docs and commits in English.
Rules: never buy, merge, tag, release, force-push or deploy; ask before contracts/, infra/, docs/adr/ or a new dependency; no secrets or private identifiers in the repo.
Work in a git worktree on a branch from main; one concern per PR; use gh api REST.
Run the guard agents from .claude/agents before opening a PR (firmware-guardian, design-system-reviewer, contract-adr-guardian, cloud-functions-guardian as relevant; then docs-keeper, security-secrets-guardian, pr-shepherd).
Task: <what to do>
```
