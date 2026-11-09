# Firmware updates

Per ADR 0006. Two HTTP endpoints on `src/Cube.Functions`, called by the cube only.
The cube never talks to GitHub and never holds a token; the cloud reads the releases with its GitHub App.

## Device authentication

Every request carries the cube's own device key, the one it sent to `POST /api/devices/hello` and the owner approved:

| Header | Value |
| --- | --- |
| `X-Cube-Key` | the device key, base64 of 32 bytes, exactly as sent to `devices/hello` |

The cloud compares the SHA-256 of the header with the hash it stored when the owner approved the cube (`DeviceRecord.KeyHash`, constant-time) and requires the identity to exist in IoT Hub.
It is the same proof as `devices/hello`; over TLS only, never logged.
The routes sit outside App Service authentication (`/api/devices/*`) like `devices/hello`.

| Status | When |
| --- | --- |
| `401` | `X-Cube-Key` missing or not a 32-byte base64 key |
| `403` | the key does not belong to `{deviceId}`, or the cube is not approved |

Cubes provisioned through a DPS individual enrollment (the manual path) have no stored key hash and get `403`; they are updated over USB.

## Check

```
GET /api/devices/{deviceId}/firmware?current=v0.10.0&channel=prerelease
X-Cube-Key: <device key>
```

| Parameter | |
| --- | --- |
| `current` | the running version, `esp_app_desc_t.version`: `vX.Y.Z`, `vX.Y.Z-suffix`, or a `git describe` build such as `v0.10.0-3-gabc1234-dirty` (counts as newer than `v0.10.0`, older than the next release). Anything else, or missing, counts as older than every release, so a cube on an unknown build is offered the newest one. |
| `channel` | `stable` (default): releases not marked pre-release. `prerelease`: all published releases. Anything else → `400`. |

`200` — the newest release on the channel that is newer than `current` and carries an app image ([schema](firmware-update.schema.json), [example](examples/firmware/update-available.json)):

```json
{
  "version": "v0.11.0",
  "size": 1987456,
  "sha256": "9f2c5d0e4b7a8c1d3e6f9a0b2c4d6e8f0a1b3c5d7e9f1a2b4c6d8e0f2a4b6c8d",
  "notes": "Firmware updates from the web panel; nightly auto-update.",
  "prerelease": true,
  "image": "/api/devices/cube-a1b2c3d4e5f6/firmware/v0.11.0/image"
}
```

`204` — nothing newer on the channel. Releases made before ADR 0006 have no app image and are never offered.

`notes` is a plain-text excerpt of the release notes, at most 600 characters.

## Image

```
GET /api/devices/{deviceId}/firmware/{version}/image
X-Cube-Key: <device key>
Range: bytes=0-        (optional)
```

`200` with `Content-Type: application/octet-stream` and `Content-Length`: the app-only image (`bluebox-cube-vX.Y.Z-app.bin`, the file that goes into an OTA slot, not the merged image).
With a `Range` header the cloud forwards it to GitHub and answers `206` with `Content-Range` when GitHub does.

The cube writes the bytes to the inactive OTA slot, then checks that their count equals `size` and their SHA-256 equals `sha256` from the check before it switches the boot partition.

## Errors

Error bodies are `{ "error": "<one sentence>" }`, as elsewhere in the Functions.

| Status | When |
| --- | --- |
| `400` | bad `deviceId`, `current` or `channel` |
| `401`, `403` | see Device authentication |
| `404` | `{version}` is not a published release with an app image |
| `502` | GitHub failed or timed out, or the release is unusable (image larger than an OTA slot, 6 MB; no SHA-256 in `SHA256SUMS`); logged |
| `503` | firmware updates are not configured in this cloud (no GitHub App, or no installation for the firmware repository); logged |

## Cloud configuration

| Setting | Default | |
| --- | --- | --- |
| `Firmware__Repository` | `pawel-siwek/bluebox-cube` | `owner/repo` whose releases are offered |
| `Firmware__InstallationId` | `Owner__GitHubInstallationId` | GitHub App installation that covers the repository |
| `Firmware__CacheFor` | `00:05:00` | how long the release list is cached |

The GitHub App needs repository permission `Contents: read` on that repository.

## Release assets

`release.yml` attaches, per release:

| Asset | |
| --- | --- |
| `bluebox-cube-vX.Y.Z.bin` | merged image, flash at `0x0` by USB (erases settings) |
| `bluebox-cube-vX.Y.Z-app.bin` | app only; served by the image endpoint |
| `SHA256SUMS` | `sha256sum` output for both, the source of `sha256` |
