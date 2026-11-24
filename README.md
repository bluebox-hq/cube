# Bluebox Cube

A 3D-printed desk cube that shows what [Bluebox](https://bluebox.dynatrace.com) and GitHub are doing right now — and lets you talk to the agent and merge a ready PR without opening a browser.

<p align="center">
  <img src="docs/images/cube-on-desk.webp" alt="The printed cube on a desk: a red backlit Bluebox logo on the side and the investigations screen on the round display" width="640">
</p>

- **Screen:** 1.75" round AMOLED with investigations, findings, routines, PRs and issues.
- **Sides:** backlit Bluebox logos — blue when the agent works alone, white while something runs, amber when it waits for you, red when a problem has nobody on it.
- **Voice:** lift the cube, ask about an investigation, get the report read back (Azure AI Speech and an Azure OpenAI model).
- **Merge:** a green PR with approvals and passing checks merges when you hold the screen for 1.5 s. Put the cube on its side and auto-merge pauses.

## Demo

<p align="center">
  <a href="docs/images/cube-demo.mp4"><img src="docs/images/cube-demo.gif" alt="Animated demo on a drawn cube: the sleep clock, picking the cube up, investigations, a voice question, swiping to REPO, holding to merge a PR, issues, coding agents and the side light" width="640"></a>
</p>

About 45 seconds on a drawn cube: the menu, a voice question, the REPO context and the side light. Click it for the [video](docs/images/cube-demo.mp4).

## What it shows

| Investigations | Findings | Pull requests | Coding agents |
| :---: | :---: | :---: | :---: |
| <img src="docs/design/system/screens/Main.png" alt="Investigations screen: 7 investigations, 3 new" width="180"> | <img src="docs/design/system/screens/Carousel.png" alt="Findings screen: 4 findings, 2 new" width="180"> | <img src="docs/design/system/screens/GitHub.png" alt="Pull requests screen: 6 open, tap then hold to merge" width="180"> | <img src="docs/design/system/screens/ClaudeFull.png" alt="Coding agents screen: 2 sessions need you" width="180"> |

Every screen is in the [design system](docs/design/README.md).

## How it works

```
GitHub / Bluebox / Dynatrace ──webhooks──▶ Azure Functions (C#) ──▶ IoT Hub device twin ──▶ cube
                                                 ▲                                           │
                                                 └──────── events: lift, hold, side ─────────┘
```

All logic lives in Azure. The cube only renders the state it receives and reports gestures. Secrets never reach the device — pairing happens on your phone against your own Azure stack.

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
