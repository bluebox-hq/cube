# Agent guide

This file is for any coding agent (Claude Code, GitHub Copilot, Codex, …). Humans should read it too.

## What this project is

A desk cube that renders Bluebox and GitHub state pushed from Azure and sends gestures back. The cube is a thin client; all decisions happen in the cloud. See `README.md` and `docs/adr/`.

## Layout

| Path | Purpose |
| --- | --- |
| `contracts/` | `cube-state.schema.json` (device twin, the only contract between cloud and cube), `examples/` (synthetic twins, round-tripped in tests), `sources.md` (where the data comes from) |
| `src/Cube.Core` | State model and event → state projection, C#, unit-tested |
| `src/Cube.Functions` | Azure Functions (.NET isolated): webhooks, twin updates, merge, pairing |
| `src/Cube.Simulator` | Browser cube that reads the same twin; the first client of every feature |
| `infra/` | Bicep for IoT Hub, DPS, Functions, Key Vault, Storage |
| `firmware/` | ESP-IDF + LVGL for the Waveshare board |
| `hardware/` | Enclosure, dock, print profiles |
| `docs/design` | Design, exported from the design project: `system/` is the design system and screens, `briefs/` the engineering briefs, `archive/` the superseded first design |
| `docs/adr` | Architecture decision records |

## Rules

1. **Contract first.** Any new screen or field starts in `contracts/`, then the simulator, then the firmware.
2. **Nothing on the device decides.** If you find yourself putting business logic in `firmware/`, stop and move it to `src/Cube.Core`.
3. **Secrets stay in Azure.** The device holds Wi-Fi credentials and its own device identity and key only; it registers itself through the cloud (ADR 0014).
4. **Tests go with the code.** `Cube.Core` is pure and fully unit-tested; Functions are tested with synthetic payloads in `src/Cube.Functions.Tests/payloads/`. Never commit real Bluebox or Dynatrace responses.
5. **Data comes only from documented APIs** (ADR 0005). No undocumented Bluebox endpoints, no scraping.
6. **Don't invent product behaviour.** Screen content, status names and colours come from the design system in `docs/design/system`. If the design doesn't cover something, ask.
7. **English everywhere** — code, comments, docs, commits, UI strings.

## Build and test

```
dotnet build && dotnet test            # cloud + core
cd firmware && idf.py build            # firmware (ESP-IDF 5.x)
```

CI runs the same commands plus CodeQL. A PR is mergeable only when CI is green and one review approved.

## Conventions

- Conventional Commits; PR title = squash commit message.
- Branches: `<type>/<short-kebab-name>`, type one of `feat`, `fix`, `docs`, `chore`, `refactor`, `test`, `ci`. Branch from `main`; reach `main` only through a pull request.
- **Every working session ends with a pull request.** The owner never wants work left on a branch without one. Before the conversation ends, push the branch and open a PR to `main`. If the work is not finished, open it as a **draft** and list in the description what is missing; mark it ready only when it is. Merging, tagging and releasing stay with the owner.
- C#: `dotnet format` clean, nullable enabled, no warnings.
- Firmware: `clang-format` (file in `firmware/`), no business logic, no blocking calls in the LVGL task.
- Docs: Markdown, one sentence per line is fine, no generated TOCs.
