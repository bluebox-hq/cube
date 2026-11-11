# Agents

Who did the work on the Bluebox Cube, what went wrong repeatedly, and the agents that now guard the line in Claude Code.
From 2026-10-29 to 2026-11-11 the work ran in one claude.ai coordinator chat that started about 45 subagents; the main session also did a lot itself (for example PR #55, #57–#59, #62–#65, #67–#69, #72, #73).
For the decisions see [`docs/adr`](../adr); for the path see [`docs/history`](../history/README.md).

## Roster: agents we worked with

| Date | Role | Task | Produced | Lesson |
| --- | --- | --- | --- | --- |
| 10-29 | Reviewer: electronics engineer | critical review of the first (XIAO + dock) design | blockers: charger without power path, 1N4007 drop, dock short, amplifier peaks | persona reviews before buying catch real issues |
| 10-29 | Reviewer: IoT maker | review against ESP32 pitfalls | half-duplex voice, amplifier shutdown pin, TLS/PSRAM discipline | its memory warning came true on 11-10 |
| 10-30 | Reviewer: product | honest product opinion | "the light is the value"; pair autonomy rate with revert rate | — |
| 11-05 | Docs: deploy runbook | [`docs/deploy.md`](../deploy.md) | runbook and 10 open pairing questions | doc agents surface design gaps |
| 11-05 | Repo admin | repository settings | labels only; the session proxy blocks settings writes | the owner changes settings in the UI |
| 11-05 | Enclosure CAD (OpenSCAD) | printable enclosure and dock | 31 STLs, never pushed, lost | push work in progress |
| 11-08 | CAD engineers (2) | split halves; v3 → v4.1 | v3.1, v4, v4.1 models (draft PR #19) | long CAD sessions |
| 11-08 | Sound designer | boot sound concepts | three concepts | — |
| 11-08 | Cloud developer | install-time parameters, Dynatrace Grail | PR #16 | — |
| 11-08 | Review fixers (2) | Copilot reviews of #11/#12 and #16 | 8 + 7 fixes, incl. a pairing authorisation hole | automated reviews find real security issues |
| 11-08 | Scripts developer | Flex plan conflict in `deploy.sh` | PR #20 (stacked on #16) | stacking PRs caused trouble |
| 11-09 | Reviewer: customer zero | product critique from the repository | ranking of strengths and risks | — |
| 11-09 | Firmware developer | boot sound stutter | PR #28 | pre-render audio, own priority |
| 11-09 | Firmware investigator | UI freeze after pairing, no hardware | PR #32 | reason from source; ship only provable fixes |
| 11-09 | Firmware + cloud QA | screens not showing | PR #37, #38 | flaky CI is investigated, not re-run |
| 11-09 | Firmware developer | contexts by colour, carousel, sleep | PR #39 | literal `ESP_LOG` formats |
| 11-09 | Review / conflict fixers (3) | findings on #37, #39, #40 | fixes with tests, merged `main` | check whether Copilot re-reviewed |
| 11-09 | Firmware + cloud developer | OTA through the cloud | PR #40, #42, ADR 0006 | merge the cloud side first |
| 11-09 | Cloud + firmware developer | coding agents context | PR #41, #43, ADR 0007 | coordinate ADR numbers |
| 11-09 | Electronics engineer | final shopping list, top LEDs | shopping list, strip decision | the field order was later superseded by the enclosure |
| 11-09 | CAD engineer | v4.2 cockpit top | v4.2 model, unsaved | end-of-timeline edits, not suppression |
| 11-09 | Firmware developers (3) | waiting screen, icons, morph | PR #44, #46, #48 | check a PR's state before pushing (#46 was already merged) |
| 11-09 | Designer + firmware developer | web panel look | panel artboards, PR #49 | — |
| 11-10 | Voice developer | speech in and out | PR #51 (ADR 0008), #53 | untested on hardware → the #55 memory bug |
| 11-10 | Firmware developers | admin notice, wake on pickup | PR #52, #54 | bot commits need workflow approval |
| 11-10 | Researcher | a separate mini uptime cube | evaluation (out of this repository) | — |
| 11-10 | Firmware investigator | PR-merged screen colour | PR #56 (race) | — |
| 11-10 | Designer: print graphics | top-panel icons | SVGs with nozzle simulation | check graphics for the nozzle |
| 11-10 | Designer | sleep screen | sleep clock artboards | — |
| 11-10 | CAD engineer | apply icons, export | inlays, final STL/3MF export | — |
| 11-10 | Firmware developer | sleep clock | PR #60 | compressed font failed later on the device |
| 11-10 | Contract + cloud + firmware | top LED fields | PR #61, ADR 0010 | asked about the default chain; never answered, merged anyway |
| 11-11 | Firmware developer | LED colour tuning | PR #66 | gamma on colour, not brightness |
| 11-11 | Docs: architecture | Mermaid diagrams | PR #70 | found the DPS and ADR 0003 inconsistencies |
| 11-11 | Firmware developer (UX) | friendly boot | PR #71 | — |
| 11-11 | Researcher | knowledge extraction for this move | the facts behind `docs/hardware`, `docs/history`, `docs/enclosure` | — |
| 11-11 | Auditor | agent instructions and guard drafts | `.claude/agents/*` (this PR) | — |

Two more claude.ai threads (electronics, enclosure, 2026-11-09/10) ran in parallel and were relayed by the owner by hand.
They could not talk to each other or to the coordinator, so the work went back to one session with subagents.

## Recurring failure patterns

| # | Pattern | Examples | Guard now |
| --- | --- | --- | --- |
| 1 | Internal RAM silently exhausted by each new feature, untested on hardware | #53 → #55 → #64 → #65 | ADR 0012, `firmware-guardian` |
| 2 | Wrong flash instructions | "merged image keeps settings" (wrong); 0x1000 nearly used; `ota_1` caveat | `firmware-guardian`, `pr-shepherd` |
| 3 | Host render taken as proof | compressed clock font | `firmware-guardian`, `design-system-reviewer` |
| 4 | Stacked PRs, pushes to merged PRs | #13, #20, #46 → #48 | `pr-shepherd` |
| 5 | ADR numbers colliding between parallel agents; ADRs left "proposed" | 0006/0007, 0009/0010 | `contract-adr-guardian` |
| 6 | Defaults that contradict the owner's hardware | `CUBE_LED_TOP_RING=n` with three rings wired | `firmware-guardian` |
| 7 | CAD: blocking dialogs, broken references after suppression, variable fonts, unsaved documents, nothing exported to the repository | v4.2 | ADR 0017 |
| 8 | Print graphics too thin for the nozzle | first v4.2 labels | `design-system-reviewer` |
| 9 | CI environment: billing block, bot-commit approvals, skipped CodeQL, old runner versions, re-runs on the old runner | #62 | `pr-shepherd`, ADR 0013 |
| 10 | Secrets pasted into the chat | a runner PAT, a hook token | `security-secrets-guardian` |
| 11 | Stale docs | HANDOFF, ADR 0003, README rings, AGENTS.md DPS wording | `docs-keeper` |
| 12 | Asserting before checking logs | "the cube still talks to the old cloud" | all: read the log first |

## Guard agents in Claude Code

Defined in [`.claude/agents/`](../../.claude/agents) and listed in [`CLAUDE.md`](../../CLAUDE.md).

| Agent | Writes? | Run when |
| --- | --- | --- |
| `firmware-guardian` | no | any diff in `firmware/`; a new task, buffer, font or NVS key |
| `contract-adr-guardian` | no | any diff in `contracts/`, `docs/adr/`, the projection, `cube_state.c`, or behaviour the cube or cloud can see |
| `design-system-reviewer` | no | any diff in `firmware/main/ui/`, `webpanel.html`, `portal.html`, `src/Cube.Simulator`, `docs/design/system`, LED colours |
| `cloud-functions-guardian` | no | any diff in `src/` or `infra/` |
| `security-secrets-guardian` | no | before every commit and push; when a token shows up in the conversation or a log |
| `docs-keeper` | Markdown only | at the end of a feature or fix branch, before the PR |
| `pr-shepherd` | commits, pushes a branch, opens a PR | when a change is ready, or CI is red |

Typical order for a firmware feature: implement → `firmware-guardian` and `design-system-reviewer` in parallel (plus `contract-adr-guardian` if the twin changed) → `docs-keeper` → `security-secrets-guardian` → `pr-shepherd`.
Subagents cannot call each other; the main session runs them.
None of them merges, tags, releases or force-pushes: the owner merges.

Not covered yet: rendering screens on a host build (the LVGL host harness is not in the repository), and a simulator guardian (the simulator lags the firmware: no context colours, no sleep or boot view).

## How work continues

See [`docs/migration-to-claude-code.md`](../migration-to-claude-code.md): where the context lives now, the cloud environment, the owner's rules, open items and a starter prompt.
