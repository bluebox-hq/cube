---
name: release
description: How a bluebox-cube release is cut — one manual workflow, versioning, what goes into a release and what to check first. Use when asked about releasing, tagging, changelog or versions.
---

# Release

One workflow, no release PR: **Actions → Release → Run workflow → version** (e.g. `0.2.0`), or push a tag `v0.2.0`. It builds the firmware at that commit with `FIRMWARE_VERSION` set to the version, creates the tag and the GitHub release with generated notes, and attaches `bluebox-cube-vX.Y.Z.bin` (flash at `0x0` with esptool) and `SHA256SUMS`. `v0.*` and `-suffix` versions are marked pre-release. Re-running with an existing version replaces the assets.

Versioning follows Conventional Commits by hand: `feat` → minor, `fix` → patch, breaking → major (minor while below 1.0).

Before running it, check:
- `main` is green.
- If `contracts/` changed: the simulator, the Functions and the firmware in the release understand the new schema, and the ADR is linked in the release notes.
- No `*.example` file carries real values.

The workflow never touches Azure; deploying the Functions follows `docs/deploy.md`.

## Never

- Release while a security advisory is open on the affected component.
- Reuse a version for different code; bump instead.
