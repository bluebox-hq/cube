# Bluebox Cube — notes for Claude Code

Read `AGENTS.md` first; it applies to every agent. This file adds what is specific to Claude Code.

## Skills in this repo

- `ci-gate` — run before opening or updating a PR: what must be green and how to fix the usual failures.
- `pr-review` — how to review a PR here; use it when asked to review.
- `release` — how a release is cut; never tag or publish on your own.

## Working here

- Ask before: adding a dependency, changing `contracts/`, touching `infra/`, or editing anything under `docs/adr/`.
- A change in behaviour visible to the cube or the cloud needs a note in the PR description and, if it changes a decision, a new ADR (never edit an accepted one).
- Prefer small PRs. One concern per PR.
- Do not commit secrets, device keys, tokens or `local.settings.json`. Use `*.example` files.
- Commit messages follow Conventional Commits (`feat:`, `fix:`, `docs:`, `chore:`, `refactor:`, `test:`, `ci:`). Scope is the project folder, e.g. `feat(functions): …`, `fix(firmware): …`.
