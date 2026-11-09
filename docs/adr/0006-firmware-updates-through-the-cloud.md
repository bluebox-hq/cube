# 6. Firmware updates through the cloud

Date: 2026-11-09 · Status: accepted

## Context

Every firmware change today means connecting the cube to a computer and flashing `bluebox-cube.bin` at `0x20000` in a browser flasher.
The partition table already has two OTA slots (`ota_0`, `ota_1`, 6 MB each), but no firmware writes to the second one and every cube boots `ota_0`.

The firmware repository is private, so release assets cannot be downloaded anonymously.
The cube could hold a GitHub token and download releases itself, but:

- The smallest permission that can read release assets of a private repository is `Contents: read`, which is also read access to the whole source tree, its history and every other release.
  A fine-grained token cannot be narrowed to "release assets only".
- The cube keeps its settings in NVS, which is not encrypted on this board; anyone holding the cube for a minute can read a token out of flash.
- ADR 0002 and `AGENTS.md` rule 3: the device holds Wi-Fi credentials and its own identity only.

The cloud (`src/Cube.Functions`) already authenticates to GitHub as a GitHub App, and every cube already proves who it is to the cloud with its own device key (`POST /api/devices/hello`, see `contracts/firmware.md`).

## Decision

The cube never receives a GitHub token, or any other token, for updates. The cloud proxies the release.

1. **Source.** The GitHub App needs repository permission `Contents: read` on the firmware repository (`Firmware__Repository`, default `pawel-siwek/bluebox-cube`) and an installation that covers it (`Firmware__InstallationId`, default the install owner's `Owner__GitHubInstallationId`).
   The cloud lists releases with an installation token, caches the list for a few minutes, and streams the app-only asset `bluebox-cube-vX.Y.Z-app.bin` to the cube without keeping the whole file in memory.
   It refuses assets larger than one OTA slot.
2. **Endpoints.** `GET /api/devices/{deviceId}/firmware?current=…&channel=…` answers the newest release newer than `current` on the channel (`200` with version, size, SHA-256 and notes) or `204` when the cube is up to date.
   `GET /api/devices/{deviceId}/firmware/{version}/image` streams the image.
   Both are authenticated with the cube's device key, checked against the hash the cloud stored when the owner approved the cube — the same proof `devices/hello` uses. No anonymous download exists.
   The contract is `contracts/firmware.md`.
3. **Integrity.** The SHA-256 comes from the release's `SHA256SUMS`, written by `release.yml` next to the image.
   The cube hashes what it wrote to flash and switches the boot partition only when the hash and the size match.
   TLS (the cube already verifies the cloud's certificate against the bundled roots) protects the transfer; the hash protects against a truncated or corrupted write.
4. **Channels.** `stable` offers releases that are not marked pre-release; `prerelease` offers both.
   All releases are pre-releases while the version is below 1.0, so the cube defaults to `prerelease`.
   Which release a cube gets is decided in the cloud; the cube only reports its version and channel.
5. **When.** On demand from the cube's web panel, and automatically once a night in a quiet window when the owner left auto-update on.
6. **Rollback on the device, without touching the bootloader.** `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE` needs a new bootloader, and replacing the bootloader means flashing the merged image, which erases NVS (Wi-Fi, identity, panel password).
   Instead the application checks itself: before switching it records the previous partition and the new version in NVS; after the restart the new image must connect to the cloud and keep its UI alive within a few minutes.
   If it does not, or it restarts more than twice before getting there, it sets the boot partition back to the previous slot and restarts.
   The outcome is shown in the web panel.

## Consequences

- Releases attach the app-only image (`bluebox-cube-vX.Y.Z-app.bin`) and list it in `SHA256SUMS`. Releases made before this ADR have no app image and are never offered; the first update-capable firmware is flashed by hand once.
- After the first update a cube may run from `ota_1`. Flashing `bluebox-cube.bin` at `0x20000` by hand then writes the inactive slot and changes nothing; the README says so.
- Granting `Contents: read` lets the cloud read the source of the repositories in the installation. The cloud already had it for the GitHub screens (`contracts/sources.md`); the App's private key stays in Key Vault.
- Any cube the owner approved can download the firmware. That is acceptable: it is the firmware the cube runs.
- An image that boots but breaks something the health check does not cover (a screen, a gesture) is not rolled back automatically; the fix is the next release, or a USB flash.
- The check runs in the application, so it cannot help an image that crashes before its first lines of `app_main` run on every boot. Such an image needs a USB re-flash. With the bootloader's own rollback that case would be covered too; it can be enabled later together with a full re-flash, and would supersede this point.
