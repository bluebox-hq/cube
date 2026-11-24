# Bluebox Cube

<p align="center">
  <img src="docs/images/cube-on-desk.webp" alt="The printed cube on a desk: a red backlit Bluebox logo on the side and the investigations screen on the round display" width="640">
</p>

**Your desk buddy for AI-assisted engineering.** One glance, no laptop, no tab switching: are your apps and services healthy ([Bluebox](https://bluebox.dynatrace.com)), are tasks and pull requests waiting for you on GitHub, have your coding sessions finished?

## Build your own

About 6 hours of work, printing included, plus delivery from your electronics shop.

### What you need

| | |
| --- | --- |
| **Electronics** | Waveshare ESP32-S3-Touch-AMOLED-1.75, two 8-LED WS2812B rings, a WS2812B strip (9 LEDs used), a 3500 mAh Li-Po battery, a USB-C panel socket, Dupont wires, heat shrink |
| **Enclosure** | a multi-colour 3D printer (the author uses a Bambu Lab A1 with AMS lite), navy, white and clear PLA, 7 M3 heat-set inserts, 7 M3 × 8 and 3 M2 × 5 screws |
| **Tools** | soldering iron, multimeter, side cutters, a paper clip |
| **Cloud** | an Azure subscription (you pay for what it uses), a GitHub App you create, a Bluebox access token; Dynatrace is optional |

Exact part numbers and shops: [bill of materials](docs/hardware/bom.md).

### Steps

| # | Step | Guide |
| :-: | --- | --- |
| 1 | Order the parts | [bill of materials](docs/hardware/bom.md) |
| 2 | Print parts A, B, C and the LED carrier; print the test coupon first | [print files and settings](docs/enclosure/v4.2-print.md) |
| 3 | Solder and wire the side rings, the top strip, the rear USB-C socket and the battery | [wiring and netlist](docs/hardware/README.md) |
| 4 | Create the GitHub App, then run `scripts/deploy.sh` in Azure Cloud Shell; it prints your cloud code | [deployment guide](docs/deploy.md) |
| 5 | Flash the firmware over USB; later updates come over the air from GitHub releases | [firmware](firmware/README.md#build) |
| 6 | Join Wi-Fi, type the cloud code on the cube and pair it on your phone | [user guide](docs/user-guide.md#pairing-a-cube) |

## Demo

<p align="center">
  <img src="docs/images/cube-demo.gif" alt="Animated demo on a drawn cube: the sleep clock, picking the cube up, investigations, a voice question, swiping to REPO, holding to merge a PR, issues, coding agents and the side light" width="800">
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
