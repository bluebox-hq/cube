# Bluebox Cube

**Your desk buddy for AI-assisted engineering.** One glance, no laptop, no tab switching: are your apps and services healthy ([Bluebox](https://bluebox.dynatrace.com)), are tasks and pull requests waiting for you on GitHub, have your coding sessions finished?

<p align="center">
  <img src="docs/images/cube-on-desk.webp" alt="The printed cube on a desk: a red backlit Bluebox logo on the side and the investigations screen on the round display" width="640">
</p>

- **Screen:** 1.75" round AMOLED with investigations, findings, routines, PRs and issues.
- **Sides:** backlit Bluebox logos — blue when the agent works alone, white while something runs, amber when it waits for you, red when a problem has nobody on it.
- **Voice:** lift the cube, ask about an investigation, get the report read back (Azure AI Speech and an Azure OpenAI model).
- **Merge:** a green PR with approvals and passing checks merges when you hold the screen for 1.5 s. Put the cube on its side and auto-merge pauses.

## Demo

<p align="center">
  <img src="docs/images/cube-demo.gif" alt="Animated demo on a drawn cube: the sleep clock, picking the cube up, investigations, a voice question, swiping to REPO, holding to merge a PR, issues, coding agents and the side light" width="400">
</p>

## What it shows

<p align="center">
  <img src="docs/images/screens/Main.png" alt="Investigations screen: 7 investigations, 3 new" width="180">
  <img src="docs/images/screens/Carousel.png" alt="Findings screen: 4 findings, 2 new" width="180">
  <img src="docs/images/screens/GitHub.png" alt="Pull requests screen: 6 open, tap then hold to merge" width="180">
  <img src="docs/images/screens/ClaudeFull.png" alt="Coding agents screen: 2 sessions need you" width="180">
</p>

## How it works

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/how-it-works-dark.svg">
    <img src="docs/images/how-it-works-light.svg" alt="GitHub sends webhooks and Bluebox is polled by Azure Functions in your own Azure. Functions write what the cube shows to its device twin in IoT Hub; the cube sends back lift, hold, tilt and voice questions. Your phone signs in to the pairing page, and tokens and keys stay in Key Vault, never on the cube." width="900">
  </picture>
</p>

More in the [architecture diagrams](docs/architecture).

## Build your own

About 6 hours, printing included, plus delivery from your electronics shop.

1. **Buy the parts:** the [bill of materials](docs/hardware/bom.md) lists the board, two LED rings and an LED strip, a Li-Po battery, wires, a USB-C socket, screws and three filaments.
2. **Print the enclosure** on a multi-colour printer: [print files and settings](docs/enclosure/v4.2-print.md).
3. **Wire the electronics:** [wiring and netlist](docs/hardware/README.md).
4. **Deploy the cloud** to your Azure subscription: [deployment guide](docs/deploy.md). `scripts/deploy.sh` does most of it.
5. **Flash the firmware:** [firmware](firmware/README.md). Later updates come over the air from GitHub releases.
6. **Pair the cube** on your phone: [user guide](docs/user-guide.md#pairing-a-cube).

## Status

Tested by the author: a printed cube runs on the author's desk against the author's own Azure deployment. Nobody else has built one yet, so expect rough edges in the build and deploy steps.

| Part | Where | Status |
| --- | --- | --- |
| Cloud: Functions, infra (Bicep) | `src/`, `infra/` | works, deployed by the author |
| Firmware (ESP-IDF + LVGL) | [`firmware/`](firmware) | works on the author's cube; updates itself from GitHub releases |
| Voice (speech to text, chat, text to speech) | `firmware/main/net/voice.c`, `src/Cube.Functions/Voice` | works on the author's cube |
| Enclosure v4.2 (Bambu Lab) | [`hardware/print/v4.2`](hardware/print/v4.2) | printed and assembled |
| Browser simulator | `src/Cube.Simulator` | works |
| State contract (cloud ↔ cube) | `contracts/` | v1 |
| Design system (screens, web panel, LEDs, enclosure top) | [`docs/design`](docs/design/README.md) | done |
| User guide: pairing a cube, configuring it and its sources, updating the cloud | [`docs/user-guide.md`](docs/user-guide.md) | current |
| Architecture diagrams (cloud, firmware, hardware, CI/CD) | [`docs/architecture`](docs/architecture) | current |
| Decisions | [`docs/adr`](docs/adr) | ongoing |
| Docs index: hardware, enclosure, history, agents | [`docs`](docs/README.md) | current |

## Hardware

Waveshare ESP32-S3-Touch-AMOLED-1.75 (display, touch, IMU, dual mic + AEC, codec, PMIC) · 3 × 8-LED WS2812B rings · 3.7 V Li-Po · USB-C charging socket. Enclosure and wiring: `hardware/SPEC.md`.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Security issues: [SECURITY.md](SECURITY.md).

## Credits

Created by [Paweł Siwek](https://github.com/pawelsiwek).

## License

Code and documentation: [Apache License 2.0](LICENSE). Attribution and third-party notices: [NOTICE](NOTICE). The Bluebox name and logo are trademarks of Dynatrace and are not covered by this license.
