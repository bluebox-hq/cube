# Bluebox Cube

A 3D-printed desk cube that shows what [Bluebox](https://bluebox.dynatrace.com) and GitHub are doing right now — and lets you talk to the agent and merge a ready PR without opening a browser.

- **Top:** 1.75" round AMOLED with investigations, findings, routines, PRs and issues.
- **Sides:** backlit Bluebox logos — blue when the agent works alone, white while something runs, amber when it waits for you, red when a problem has nobody on it.
- **Voice:** lift the cube, ask about an investigation, get the report read back (Azure AI Foundry Voice Live).
- **Merge:** a green PR with approvals and passing checks merges when you hold the screen for 1.5 s. Put the cube on its side and auto-merge pauses.

## How it works

```
GitHub / Bluebox / Dynatrace ──webhooks──▶ Azure Functions (C#) ──▶ IoT Hub device twin ──▶ cube
                                                 ▲                                           │
                                                 └──────── events: lift, hold, side ─────────┘
```

All logic lives in Azure. The cube only renders the state it receives and reports gestures. Secrets never reach the device — pairing happens on your phone against your own Azure stack.

| Part | Where | Status |
| --- | --- | --- |
| Design system (screens, web panel, LEDs, enclosure top) | [`docs/design`](docs/design/README.md) | done |
| Decisions | [`docs/adr`](docs/adr) | ongoing |
| Architecture diagrams (cloud, firmware, hardware, CI/CD) | [`docs/architecture`](docs/architecture) | current |
| User guide: pairing a cube, configuring it and its sources, updating the cloud | [`docs/user-guide.md`](docs/user-guide.md) | written |
| Docs index: hardware, enclosure, history, agents | [`docs`](docs/README.md) | current |
| State contract (cloud ↔ cube) | `contracts/` | v1 |
| Cloud: Functions, infra (Bicep) | `src/`, `infra/` | built, not deployed |
| Browser simulator | `src/Cube.Simulator` | done |
| Firmware (ESP-IDF + LVGL) | [`firmware/`](firmware) | first build, untested on the board |
| Voice relay (Voice Live) | — | next |
| Enclosure (Bambu Lab) | `hardware/` | after firmware |

## Hardware

Waveshare ESP32-S3-Touch-AMOLED-1.75 (display, touch, IMU, dual mic + AEC, codec, PMIC) · 3 × 8-LED WS2812B rings · 3.7 V Li-Po · USB-C charging socket. Enclosure and wiring: `hardware/SPEC.md`.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Security issues: [SECURITY.md](SECURITY.md).

## Credits

Created by [Paweł Siwek](https://github.com/pawelsiwek).

## License

Code and documentation: [Apache License 2.0](LICENSE). Attribution and third-party notices: [NOTICE](NOTICE). The Bluebox name and logo are trademarks of Dynatrace and are not covered by this license.
