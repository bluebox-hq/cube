# Archive: the first design

Superseded. The current design is the [design system](../system/README.md); build against that, not against these files.

These are the exports of the first design (2026-10), before the "colour is the context" redesign: one navy look for every screen, four LED rings behind logo windows, a pogo-pin dock.
Most of it no longer matches the cube: the dock and the 1N4007 were dropped (ADR 0011), the top ring became three top fields (ADR 0010), and the screens were replaced by screen set v2.

| File | What it showed | Replaced by |
| --- | --- | --- |
| `screens-v2.png` | First screen set: boot, Bluebox carousel, GitHub, global states, first boot | [`../system/screens`](../system/screens) |
| `flow.png` | Navigation map and gestures | [`../system/screens/Flow.png`](../system/screens/Flow.png), design system → Modes and transitions |
| `wiring.png` | Wiring with four rings, dock and diode | [`docs/hardware`](../../hardware/README.md) |
| `dock.png` | Pogo-pin dock | dropped (ADR 0011) |
| `device.png` | Enclosure with logo windows on four faces | [`docs/enclosure`](../../enclosure/README.md), design system → Enclosure v4.2 top |
| `src/gen.py`, `src/screens/` | Generator and artboards of the files above; `gen.py` expects [`logo.py`](../src/logo.py) next to it | [`../system/src`](../system/src) |

Style of that design, for reference: background `#000020`, text `#EEF0F5`, brand blues `#0052FF / #2E7BFF / #73A8FF / #0033C8`, Inter and JetBrains Mono. The design system replaced it with Montserrat, a 24 px floor and a colour per context.
