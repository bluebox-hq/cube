# Design

The source of truth is the design project (Claude Design, private). Exports here are what agents and contributors build against.

**Current design system** (contexts by colour, all screens, web panel, sleep clock, enclosure top): [`system/`](system/README.md). The files below are the earlier v2 exports.

| File | What |
| --- | --- |
| `screens-v2.png` | All cube screens at 466×466: boot, Bluebox carousel, GitHub, global states, first boot (Wi-Fi → pairing → optional Dynatrace) |
| `flow.png` | Navigation map and gestures |
| `wiring.png` | Electrical connections: header, LED rings, battery, dock |
| `dock.png` | Pogo-pin dock: top view and section |
| `device.png` | Enclosure views: isometric and face roles |

## Style

Matches the Bluebox app: background `#000020`, text `#EEF0F5`, muted `#8B90A0`, brand blues `#0052FF / #2E7BFF / #73A8FF / #0033C8`. Inter for UI, JetBrains Mono for the wordmark, IDs, versions and code. Pills with a 1 px border in the text colour: Resolved green, Investigating blue, HIGH / WARN amber, errors red. The same colours drive the LED windows.

## Interaction

- Swipe ← → moves within a context, ↑ ↓ switches Bluebox ↔ GitHub, swipe from the left edge goes back.
- Tap a row for detail; hold 1.5 s is the only action that changes the world (merge).
- Lift to wake, put down to sleep; cube on its side pauses auto-merge.
- Voice: "Read aloud" plays the report, hold "Reply" to speak.
- Sections backed by Bluebox or Dynatrace have an `unavailable` state (see `contracts/`); Routines shows it until Bluebox exposes routines.

Changing anything above is a design change: update the design project first, re-export, then implement.
