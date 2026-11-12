# Design system: contexts, screens, web panel

The cube's look since the "colour is the context" redesign, kept in the repo so it does not live only in the design project.
The design project (Claude Design) stays the place to change designs; re-export here after a change.
The firmware tokens in [`firmware/main/ui/theme.h`](../../../firmware/main/ui/theme.h) are the implementation and win where they differ.

| Folder | What |
| --- | --- |
| [`src/`](src) | The design project's artboards (`*.dc.html`, Claude Design format) and `canvas.json` (layout and notes) |
| [`screens/`](screens) | Every artboard rendered to PNG at 2× (466 px round screens become 932 px) |
| [`firmware/`](firmware) | Screens rendered from the real LVGL code on a host build: sleep clock, start-up |
| [`enclosure/`](enclosure) | Top panel inlays of enclosure v4.2: OBSERVE / REPO / CODING with icons, print-checked SVGs |

## Contexts: colour tells where you are

| Context | Background | Edge ring | Accent | Screens |
| --- | --- | --- | --- | --- |
| Bluebox (observability) | `#000020` navy | `#0033C8` | `#2E7BFF` / `#73A8FF` | Investigations, Findings, Routines, Environment |
| GitHub | `#000000` black | `#4A4D57` | `#C9CDD6` | Pull requests, Assigned to me |
| Coding agents | `#1C0C03` dark orange | `#E8692A` | `#E8692A`, amber `#F5C451` for "needs you" | Sessions waiting, working, done |
| Sleep | `#000000` | none | rainbow digits, grey shimmer | Sleep clock |

The 6 px ring at the edge carries the context, so black GitHub never looks like a dead screen. A full orange background was rejected (variant `ClaudeFull`): about 3:1 contrast with white text, it drowns the amber "needs you", and it lights the whole AMOLED.

![Contexts](screens/Main.png)
![GitHub](screens/GitHub.png)
![Coding agents](screens/ClaudeDeep.png)

## Colour tokens (`theme.h`)

| Token | Value | Use |
| --- | --- | --- |
| `C_TEXT` | `#EEF0F5` | primary text |
| `C_TEXT2` | `#C9CDD6` | secondary text |
| `C_MUTED` | `#AEB3C2` | captions, hints |
| `C_DIM` | `#5B6178` | decoration only, never text |
| `C_BLUE` / `C_BLUE_PALE` / `C_BLUE_DARK` | `#2E7BFF` / `#73A8FF` / `#0033C8` | Bluebox brand blues |
| `C_GREEN` | `#5EE39A` | ready, ok |
| `C_AMBER` | `#F5C451` | needs you, review, warning |
| `C_RED` | `#FF7A7A` | failed, critical |
| `C_SURFACE` / `C_LINE` | `#12152A` / `#1E2236` | panels, separators |

## Type

Montserrat, four sizes and nothing smaller. The cube is read from a distance.

| Token | Size | Use |
| --- | --- | --- |
| `T_HERO` | 48 px | the one number or word of the screen |
| `T_TITLE` | 32 px | a single headline (detail screens) |
| `T_PRIMARY` | 28 px | the item the screen is about |
| `T_BODY` | 24 px | everything else; the floor |
| `F_CLOCK` | 112 px | sleep clock digits only (generated font) |

Text stays inside `SAFE_W` = 360 px (`SAFE_X` 53) of the 466 px circle.

## Layout of a list screen

From the top:
1. Label in caps with letter spacing, in the context accent.
2. Hero count with a short word ("7 · 3 new").
3. Two rows: icon, title, meta line.
4. "+N more".
5. Hint ("tap for the report", "tap, then hold to merge").
6. Page dots in the context colour.

## Motion

Calm and cheap:
- **Entering a list:** rows rise in.
- **Activity:** icons spin while something runs; "needs you" breathes.
- **Carousel:** an arc on the edge counts 8 s per screen.
- **Sleep:** one timer every 2.5 s drives the hue drift of the digits, the grey shimmer of day and date, and the breathing icons. The whole layout shifts a few px every minute against burn-in.

All of it is off with reduced motion in the design files.

### AMOLED burn-in

- Backgrounds stay black or near-black; a full-colour background was rejected partly because it lights the whole panel.
- A layout that stays on for minutes (sleep clock, carousel, waiting) shifts a few px every minute; the sleep clock cycles 8 positions.
- Static elements breathe instead of standing still (sleep clock icons 50–100 % over 30 s, staggered).
- The rainbow ring variant of the sleep clock (`SleepClockB`) was rejected for burn-in.

### Content rules

- "-" means the source is down, "0" means zero; a field backed by Bluebox or Dynatrace shows its `unavailable` reason (ADR 0005).
- Screens with nothing to show are hidden, not shown empty.
- Copy is English and human ("coding buddy"): friendly words on boot and errors, technical detail in the log (PR #71).
- Generated fonts (the clock, the greeting) are uncompressed, carry their generation command in the header and only the glyphs they need; a compressed font rendered as garbage on the device (PR #67). A new font is a new asset: ask the owner first.
- Logos: the Bluebox mark only as it is in the firmware (`ui/logo.c`); the GitHub mark only as supplied by the owner (`ui/github_mark.c`); no other third-party logo, and none drawn from memory. The Bluebox name and logo belong to Dynatrace.

## Modes and transitions

![Flow](screens/Flow.png)

- **In hand:** you swipe.
- **Carousel:** put down and still for 10 s, if enabled in the panel.
- **Sleep clock:** 15 min without news, touch or movement.
- **Waking:** picking the cube up wakes it, and so does news that needs you if "Wake on new event" is on.
- **Talk:** picking the cube up starts a conversation (ADR 0009). Holding the screen is push-to-talk.

![Carousel](screens/Carousel.png)
![Waiting](screens/Waiting.png)

## Screens

| File | Screen |
| --- | --- |
| `Main` | Bluebox: investigations |
| `Carousel` | Findings in the carousel, with the countdown arc |
| `GitHub` | Pull requests (tap, then hold to merge) |
| `GitHubIssues` | Assigned to me: bugs and tasks |
| `ClaudeDeep` / `ClaudeFull` | Coding agents: chosen (dark) and rejected (full orange) |
| `Swipe` | Moving between contexts |
| `Waiting` | Nothing yet: waiting for signals |
| `Sleep` | The old sleep scene (cloud, zzz), replaced by the sleep clock |
| `src/SleepClockA` / `src/SleepClockB` | Sleep clock: rainbow digits (built) / rainbow ring (rejected). Their time and counters are filled by script, so see `firmware/sleep-clock.png` for the real screen |

From the firmware (host render, LVGL 9.3):

![Sleep clock](firmware/sleep-clock.png)
![Start-up: reaching Azure](firmware/boot-2-azure.png)
![Start-up: done](firmware/boot-5-final.png)

The start-up screens are from PR #71 (friendly start-up) and may change with it.

## Web admin panel

Same look and feel as the cube: navy, Montserrat, rounded cards, blue primary buttons, status chips per source.

| File | Page |
| --- | --- |
| `PanelSignIn` | Sign-in |
| `PanelStatus` | Status: this cube, sources, connection |
| `PanelPhone` | Status on a phone |
| `PanelSettings` | Settings |
| `PanelLogs` | Live log |
| `Panel` | Early settings sketch (carousel, sleep) |

![Panel status](screens/PanelStatus.png)
![Panel on a phone](screens/PanelPhone.png)

## Enclosure v4.2 top

Three LED fields under a dead-front skin, with white inlays: Bluebox icon and OBSERVE, GitHub mark and REPO, robot and CODING. Barlow Semi Condensed ExtraBold, 5 mm caps, every stroke and gap at least 0.8 mm for a 0.4 mm nozzle.

![Top panel](enclosure/top-panel-layout-lit.png)

## LED language

The LEDs say what needs the owner without looking at the screen.
The cloud decides every colour (ADR 0002); the firmware only draws it.

| LEDs | State | Meaning | Since |
| --- | --- | --- | --- |
| Side rings (Bluebox) | blue breathe | all fine, the agent handles it | first design, 2026-10-29 |
| | white spin | Bluebox investigates | first design, 2026-10-29 |
| | red breathe | an open critical finding nobody is working on | PR #50 |
| | all red | incident | first design, 2026-10-29 |
| | neutral 12 % | offline, no state yet, or "Off": never dark | PR #58 |
| Top fields | OBSERVE / REPO / CODING | precedence tables, two states alternate about 1.2 s and swap at the dim point, grey = source unavailable | ADR 0010, PR #61 |
| Cube on its side | REPO amber solid | auto-merge paused | ADR 0004, ADR 0010 |

Palette (tunable in the web panel's Lights tab, PR #66): blue `#0028FF`, white `#FFDCB4`, green `#00FF1E`, amber `#FF5A00`, red `#FF0000`, grey/neutral `#FFC896`.
Gamma 2.2 is applied to colour, not to brightness; brightness is capped at 30 % by default (5–60 %).
LED colours are deliberately more saturated than the screen tokens (`C_GREEN`, `C_AMBER`, `C_RED`): the same state, tuned for each medium.
Wiring and indices: [`docs/hardware`](../../hardware/README.md).

## Print graphics

Rules for anything printed on the enclosure, learned when the first labels vanished (2026-11-10):

- Every white stroke and every navy gap at least 0.8 mm for a 0.4 mm nozzle; check with a nozzle simulation before printing.
- Words at least 4.5–5 mm cap height, Barlow Semi Condensed ExtraBold; no Black weights (they close the counters) and no condensed cuts.
- An icon plus one short word, not long labels.
- Icons are single solid bodies; inlays 0.8 mm deep.
- No variable fonts in CAD geometry (Bahnschrift broke every boolean).
- Dead-front windows: invisible until lit, each field in its own walled chamber.

More on printing: [`docs/enclosure`](../../enclosure/README.md).

## Rendering

`screens/*.png` were rendered from `src/*.dc.html` with Playwright and Chromium, using the artboards' default props, Montserrat embedded and animations off. Screens that fill values by script (the sleep clock variants) render empty there; the firmware renders replace them.
