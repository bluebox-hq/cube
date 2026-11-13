# Design

What the cube, its web panel and its enclosure look like, and where each part of that lives.
The design project (Claude Design, private) is where designs change; after a change, re-export into this folder.
The firmware tokens in [`firmware/main/ui/theme.h`](../../firmware/main/ui/theme.h) are the implementation and win where they differ from the exports.

| Path | What |
| --- | --- |
| [`system/`](system/README.md) | **The design system** ("colour is the context"): contexts, colour and type tokens, list layout, header, ticker, freshness, rows, motion and burn-in, content rules, sleep clock, web panel, enclosure top, LED language, print graphics. Screen set v2 is designed there and built in the firmware (issues #83–#89). |
| [`system/screens/`](system/screens) | Every artboard rendered to PNG |
| [`system/src/`](system/src) | The design project's artboards (`*.dc.html`) and `canvas.json` |
| [`system/firmware/`](system/firmware) | Screens rendered from the real LVGL code: sleep clock, start-up |
| [`system/enclosure/`](system/enclosure) | Top panel inlays of enclosure v4.2 (OBSERVE / REPO / CODING), print-checked SVGs |
| [`briefs/`](briefs) | Engineering briefs: what a design needs from the cloud, the contract and the firmware. [Screen set v2](briefs/screens-v2-engineering.md) |
| [`src/logo.py`](src/logo.py) | Geometry of the Bluebox mark; the source for `firmware/main/ui/logo.c` and `hardware/export.py` |
| [`archive/`](archive/README.md) | The first design (before "colour is the context"): kept for history, do not build against it |

Related pages:

- Wiring, pins and schematics: [`docs/hardware`](../hardware/README.md).
- Enclosure versions and print files: [`docs/enclosure`](../enclosure/README.md).
- Data each screen shows and where it comes from: [`contracts/`](../../contracts) and [`docs/architecture`](../architecture/README.md).

Changing what the cube shows is a design change: update the design project first, re-export into `system/`, then implement (AGENTS.md rule 6).
