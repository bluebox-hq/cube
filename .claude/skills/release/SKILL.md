---
name: release
description: How a bluebox-cube release is cut — one manual workflow, versioning, what goes into a release and what to check first. Use when asked about releasing, tagging, changelog or versions.
---

# Release

Releases are decided by the **release manager** (`.github/workflows/release-manager.yml`): after every green CI run on `main` it gives the commits since the last tag to an LLM (GitHub Models, `actions/ai-inference@v1`, policy in `.github/release-manager.md`) and either calls `release.yml` with the next version and the notes it wrote, or holds and says why in the job summary. Hard gates the model cannot override: CI green, a valid bump, nothing to release on an already tagged commit. To change what it releases, edit the policy file, not the workflow. A commit message with `[skip release]` holds it.

By hand: **Actions → Release → Run workflow → version** (e.g. `0.2.0`), or push a tag `v0.2.0`. It builds the firmware at that commit with `FIRMWARE_VERSION` set to the version, creates the tag and the GitHub release with generated notes, and attaches `bluebox-cube-vX.Y.Z.bin` (flash at `0x0` with esptool; erases settings), `bluebox-cube-vX.Y.Z-app.bin` (app only, served to the cubes by the cloud as a firmware update, ADR 0006) `bbcube-functions-vX.Y.Z.zip` (the cloud's Functions from the same commit, deployable with `az functionapp deployment source config-zip`, `docs/deploy.md`) and `SHA256SUMS` for all of them. `v0.*` and `-suffix` versions are marked pre-release. Re-running with an existing version replaces the assets.

Versioning follows Conventional Commits by hand: `feat` → minor, `fix` → patch, breaking → major (minor while below 1.0).

Before running it, check:
- `main` is green.
- If `contracts/` changed: the simulator, the Functions and the firmware in the release understand the new schema, and the ADR is linked in the release notes.
- No `*.example` file carries real values.

The workflow never touches Azure: it only packages the Functions; deploying them follows `docs/deploy.md`.

## Never

- Release while a security advisory is open on the affected component.
- Reuse a version for different code; bump instead.
