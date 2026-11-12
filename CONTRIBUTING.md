# Contributing

Thanks for looking at this. It is a one-person hobby project with a real product behind it, so the bar is "keep it working and keep it small".

## Before you start

- Open an issue first for anything bigger than a typo. Use the templates.
- Check `docs/adr/` — some decisions are deliberate even if they look odd.

## Workflow

1. Fork, branch from `main`: `<type>/<short-name>`, where type is `feat`, `fix`, `docs`, `chore`, `refactor`, `test` or `ci` (for example `feat/top-led-fields`).
2. Make the change with tests. Keep the PR to one concern.
3. Run what CI runs (see `AGENTS.md`).
4. Open a PR against `main`. The title is a Conventional Commit; it becomes the squash commit.
5. CI must be green and one maintainer review is required. PRs are squash-merged.

## Commit messages

[Conventional Commits](https://www.conventionalcommits.org): `type(scope): summary`.
Types: `feat`, `fix`, `docs`, `refactor`, `test`, `ci`, `chore`, `build`. Scopes: `core`, `functions`, `simulator`, `infra`, `firmware`, `hardware`, `docs`.
Breaking changes to the state contract use `feat(contracts)!:` and need an ADR.

## Releases

The release manager workflow (`.github/workflows/release-manager.yml`) decides after each green CI run on `main` and calls `release.yml`; maintainers can also run `release.yml` by hand. See `.claude/skills/release`.

## Code of conduct

By participating you agree to [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).
