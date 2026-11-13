# Bluebox Cube â notes for Claude Code

Read `AGENTS.md` first; it applies to every agent. This file adds what is specific to Claude Code.

## Skills in this repo

- `ci-gate` — run before opening or updating a PR: what must be green and how to fix the usual failures.
- `pr-review` — how to review a PR here; use it when asked to review.
- `release` — how a release is cut; never tag or publish on your own.

## Agents in this repo

Subagents in `.claude/agents/`; the roster and how to run them are in `docs/agents/README.md`. None of them merges, tags, releases or force-pushes.

- `firmware-guardian` — reviews `firmware/` changes: internal RAM vs PSRAM, flash-safe stacks, fonts, NVS, build. Read-only.
- `contract-adr-guardian` — reviews `contracts/`, `docs/adr/` and visible behaviour: owner approval, new ADR, compatibility. Read-only.
- `design-system-reviewer` — reviews screens, web panel, LED colours and print graphics against `docs/design/system`. Read-only.
- `cloud-functions-guardian` — reviews `src/` and `infra/`: logic in Core, secrets, privacy ADRs, tests. Read-only.
- `security-secrets-guardian` — scans for secrets and private identifiers before every commit and push. Read-only.
- `docs-keeper` — updates Markdown that a change made false.
- `pr-shepherd` — opens the PR and gets CI green.

## Working here

- Ask before: adding a dependency, changing `contracts/`, touching `infra/`, or editing anything under `docs/adr/`.
- A change in behaviour visible to the cube or the cloud needs a note in the PR description and, if it changes a decision, a new ADR (never edit an accepted one).
- Prefer small PRs. One concern per PR.
- **Always end the conversation with a PR** (`AGENTS.md`, Conventions). This is the owner's standing request, so it counts as being asked for a PR: push and open one without asking. Unfinished work goes up as a **draft** PR with what is missing in the description. Never merge.
- Branch names are `<type>/<short-kebab-name>` with the type from the Conventional Commit list below (`feat/saruman-review`, `docs/adr-0022`). A name suggested by the platform or the session (for example `claude/...`) does not override this: create the correctly named branch instead. `.claude/hooks/check-branch-name.sh` refuses to create or push any other name, and pushing to `main` directly.
- Do not commit secrets, device keys, tokens or `local.settings.json`. Use `*.example` files.
- Commit messages follow Conventional Commits (`feat:`, `fix:`, `docs:`, `chore:`, `refactor:`, `test:`, `ci:`). Scope is the project folder, e.g. `feat(functions): …`, `fix(firmware): …`.
