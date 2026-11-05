---
name: release
description: How a bluebox-cube release is cut — release-please, versioning, what goes into a release and what must be checked before the release PR is merged. Use when asked about releasing, tagging, changelog or versions.
---

# Release

Releases are automated. You prepare; the maintainer merges.

1. Every merge to `main` with Conventional Commits updates the open **release PR** created by release-please (`.github/workflows/release.yml`). `feat` bumps minor, `fix` bumps patch, `!` or `BREAKING CHANGE` bumps major.
2. Before the release PR is merged, check:
   - `main` is green.
   - If `contracts/` changed: the simulator and the firmware in the same release understand the new schema, and the ADR is linked in the changelog entry.
   - Firmware releases carry a `firmware/version.txt` matching the tag; OTA refuses to downgrade.
   - No `*.example` file was committed with real values.
3. Merging the release PR creates the tag and the GitHub release with the generated changelog.
4. Deploy is manual and documented in `infra/README.md` once it exists; the release workflow never touches Azure.

## Never

- Create tags by hand or edit `CHANGELOG.md` by hand.
- Publish a release while a security advisory is open on the affected component.
