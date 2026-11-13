# Design system: contexts, screens, web panel

The cube's look since the "colour is the context" redesign, kept in the repo so it does not live only in the design project.
The design project (Claude Design) stays the place to change designs; re-export here after a change.
The firmware tokens in [`firmware/main/ui/theme.h`](../../../firmware/main/ui/theme.h) are the implementation and win where they differ.

**Screen set v2** (2026-11-12, after the owner lived with the cube) is designed here but not built yet: Bluebox is Environment → Findings → Investigations, every screen names its context, long titles scroll, PR rows show checks and comments, findings and issues carry badges. The firmware on `main` still has Pickup, Routines and History. What each element needs from the cloud and the contract: [`../briefs/screens-v2-engineering.md`](../briefs/screens-v2-engineering.md).

| Folder | What |
| --- | --- |
| [`src/`](src) | The design project's artboards (`*.dc.html`, Claude Design format) and `canvas.json` (layout and notes) |
| [`screens/`](screens) | Every artboard rendered to PNG at 2× (466 px round screens become 932 px) |
| [`firmware/`](firmware) | Screens rendered from the real LVGL code on a host build: sleep clock, start-up |
| [`enclosure/`](enclosure) | Top panel inlays of enclosure v4.2: OBSERVE / REPO / CODING with icons, print-checked SVGs |

## Contexts: colour tells where you are

| Context | Background | Edge ring | Accent | Screens |
| --- | --- | --- | --- | --- |
| Bluebox (observability) | `#000020` navy | `#0033C8` | `#2E7BFF` / `#73A8FF` | Environment (default), Findings, Investigations |
| Repo (GitHub) | `#000000` black | `#4A4D57` | `#C9CDD6` | Pull requests, Issues |
| Coding agents | `#1C0C03` dark orange | `#E8692A` | `#E8692A`, amber `#F5C451` for "needs you" | Sessions waiting, working, done |
| Sleep | `#000000` | none | rainbow digits, grey shimmer | Sleep clock |

The 6 px ring at the edge carries the context, so black GitHub never looks like a dead screen. A full orange background was rejected (variant `ClaudeFull`): about 3:1 contrast with white text, it drowns the amber "needs you", and it lights the whole AMOLED.

![Bluebox: Environment](screens/Environment.png)
![Bluebox: Findings](screens/Findings.png)
![Bluebox: Investigations](screens/Main.png)
![Repo: Pull requests](screens/GitHub.png)
![Repo: Issues](screens/GitHubIssues.png)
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
1. Context tag and screen label (see Header).
2. Hero count with a short word ("7 · 3 new"); the number is always the total.
3. Two rows: icon, title, meta line. Only the first title may scroll (see Ticker).
4. "+N more".
5. Hint ("tap for the report", "tap, then hold to merge").
6. Page dots in the context colour.

### Header: context tag above the screen label

Every screen says its context in words, not only in colour.

| Context | Tag (y 20) | Screen labels (y 54) |
| --- | --- | --- |
| Bluebox | `BLUEBOX`, `#73A8FF` | ENVIRONMENT, FINDINGS, INVESTIGATIONS |
| Repo | `REPO`, `#C9CDD6` | PULL REQUESTS, ISSUES |
| Coding agents | none: one screen, its name is the header | CODING AGENTS, ring orange |

- Tag: `T_BODY` (24 px) Bold, 4 px tracking, context accent, at y 20 (new `Y_CONTEXT`).
- Screen label: `T_BODY` Medium, 3 px tracking, `C_TEXT`, at `Y_HEADER` 54 as before.
- Why two lines, not "BLUEBOX · INVESTIGATIONS": that line is 419 px, the circle is 298 px wide at y 54. "BLUEBOX" (151 px) fits the 210 px chord at y 20. Nothing goes below the 24 px floor.
- "REPO" is the owner's word for the GitHub context, matching the REPO inlay on the lid.

### Ticker: titles that do not fit

![Ticker](screens/Ticker.png)

- Only the **first row** of a list scrolls, and only when its title is wider than its column. One ticker per screen: two moving lines are unreadable from a desk and cost twice the redraw.
- Every other row is cut with "…" as before. The scrolling row is cut hard at the column edge: the cut says it moves.
- **60 px/s**, linear (about 3.5 characters per second at 28 px). **1.5 s** at rest at the start before every loop. Circular: the end, a dim `•` in a 48 px gap, then the start again.
- **Carousel:** a screen with a ticker stays `max(8 s, 1.5 s + one loop + 0.5 s)`, at most 16 s, so the title is read once; the arc counts that time.
- **Reduced motion, night dimming, sleep:** no ticker, the title ends in "…". Detail screens never scroll; they wrap to two lines.
- **Burn-in:** moving text is harmless; the rest of the screen follows the usual rules.
- **LVGL:** one label of `title + gap + title` in a clipped box, moved by one `lv_anim` on `translate_x` (delay 1.5 s, `repeat_delay` 1.5 s). The redraw area is one row (about 320 × 34 px). `LV_LABEL_LONG_MODE_SCROLL_CIRCULAR` does the same loop but has no rest at the start; use it only if a pause can be added.

### Freshness: "as of 16:42"

One rule for every screen that shows how old its data is (Environment always, the empty and failing states everywhere):

- **What:** the time of the newest data point the cube shows, not when the cloud last polled. For Environment that is the end of the Dynatrace series; when Dynatrace answers but its newest point lags, the screen shows that older time, because that is how old the numbers are.
- **How:** local clock time from the cube's SNTP clock, 24 h, `T_BODY` in `C_MUTED`: "as of 16:42". Clock time, not "2 min ago": it does not change every minute, it matches the sleep clock, and the owner can compare it with the time on his wrist.
- **Stale:** older than 10 min (two of the cloud's 5-min service polls missed): amber, "stale · 16:12". The rows stay as last known; the status dots keep their colour.
- **Failing source:** "–", the reason, and the last time as "stale · 16:12" when there was any data.
- **No clock yet** (before SNTP): the time is left out; nothing is shown rather than a wrong time.
- Fits: "+9 healthy · stale · 16:12" is 268 px at 24 px, inside the 396 px chord at y 350.

### Rows

![Badges](screens/Badges.png)

- **Pull requests:** no status icon. The meta line is what GitHub shows: checks `✓ 4/4` (green when all pass, amber spinner and `2/4` while running, red `✗ 3/4` when one fails), a speech bubble with the comment count (hidden at 0), then `repo #n`. Drawn icons, no GitHub logos.
- **Findings:** title, then a category badge and the age, then the entity. Badge: 24 px SemiBold caps, 1 px tracking, 30 px tall, radius 6. AVAILABILITY red (`C_RED` on `C_RED_FILL`), ERROR amber (`C_AMBER` on `C_AMBER_FILL`), SLOWDOWN, RESOURCE, CUSTOM neutral (`C_TEXT2` on `C_LINE`). Any other category shows as CUSTOM; none, no badge.
- **Issues** (header `ISSUES`, ADR 0024; was FOR YOU): review requests first, eye icon, amber meta `review · repo #n`. Issues after them, with their type as a badge: BUG red, FEATURE blue (`C_BLUE_TEXT` on `C_BLUE_FILL`), TASK and custom types neutral (caps, cut at 10 characters). No type: no badge, meta `issue · repo #n`, never a "?". The hero is the total with the reviews as its word ("5 · 1 review"); it does not split by type.

### Environment: top 3 services

- Three services, worst first (failing, then slow, then by traffic). Services that are not measured are skipped.
- Each row: status dot (red failing, amber slow, green ok), name (`T_PRIMARY`), a sparkline of requests per minute over the last hour (110 × 34 px, in the status colour, blue when ok), and below: requests per minute and the one signal that matters, error rate or "p95 1.8 s" when slow, coloured when bad.
- No hero; the footer says "+9 healthy · as of 16:42": the services not shown and the time of the newest measurement (see Freshness). The sparklines always cover the last hour.
- Dynatrace not connected: the screen is hidden and Findings leads Bluebox. Connected but failing: the screen stays with "–" and the reason.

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
- Empty states: "0" only when the source answered. Then a short line ("Nothing for you", "No findings", "None running"), a line saying what is counted and the time of the newest data ("as of 16:42", see Freshness). A source that is not connected hides its screens; one that fails keeps them with "–" and the reason.

![Empty and unavailable states](screens/Empty.png)
- Copy is English and human ("coding buddy"): friendly words on boot and errors, technical detail in the log (PR #71).
- Generated fonts (the clock, the greeting) are uncompressed, carry their generation command in the header and only the glyphs they need; a compressed font rendered as garbage on the device (PR #67). A new font is a new asset: ask the owner first.
- Logos: the Bluebox mark only as it is in the firmware (`ui/logo.c`); the GitHub mark only as supplied by the owner (`ui/github_mark.c`); no other third-party logo, and none drawn from memory. The Bluebox name and logo belong to Dynatrace.

## Modes and transitions

![Flow](screens/Flow.png)

- **In hand:** you swipe.
- **Carousel:** put down and still for 10 s, if enabled in the panel.
- **Sleep clock:** 15 min without news, touch or movement.
- **Bluebox order:** Environment → Findings → Investigations; the cube opens Bluebox on Environment, or on Findings when Dynatrace is not connected.
- **Waking:** picking the cube up wakes it, and so does news that needs you if "Wake on new event" is on.
- **Talk:** picking the cube up starts a conversation (ADR 0009). Holding the screen is push-to-talk.

### Sleep clock: news since you last looked

![Sleep clock news](screens/SleepNews.png)

The owner wants the sleeping cube to say "pick me up, something arrived". Two variants were drawn; **A is chosen**.

- **A (chosen):** nothing new: the three counter icons are grey (`C_SLEEP_OFF`), counters as before. News in a source: its icon takes the context colour (Bluebox blues, Repo `C_TEXT`, coding agents orange; amber only when a session waits for the owner), gets a 10 px dot, and the change since the last pickup sits next to the counter ("3 +2", 24 px SemiBold in the accent). A 20° arc, 5 px, 80 % opacity, at the bottom edge under that icon, readable across the room.
- **B (rejected as default):** the macOS Dock: the icon hops and wears a count badge. A badge needs 24 px digits in a 30 px pill, which crowds the 32 px counters next to it (see the frame), and a red badge on every new item would spend `C_RED`, which means failed or critical. Kept from B: **one** hop (two 8 px bounces in 0.8 s) when news arrives, not repeated; never at night or with reduced motion.
- **"New"** = arrived since the cube was last picked up or touched; picking it up clears it.
- **Burn-in:** the arc moves with the 1-minute layout shift by sliding along the edge (±6° over the 8 positions), since it cannot move outward; it dims with the screen at night. The accent and dot change only when news arrives, on the existing 2.5 s sleep timer.
- **LED option:** the matching top field (OBSERVE / REPO / CODING, ADR 0010) could pulse slowly too; LED behaviour is decided in the firmware and the cloud, not here.

![Carousel](screens/Carousel.png)
![Waiting](screens/Waiting.png)

## Screens

| File | Screen |
| --- | --- |
| `Environment` | Bluebox: top 3 services with sparklines (the default Bluebox screen) |
| `Findings` | Bluebox: findings with category badges |
| `Main` | Bluebox: investigations, first title in the ticker |
| `Carousel` | Findings in the carousel, with the countdown arc |
| `GitHub` | Repo: pull requests with checks and comments (tap, then hold to merge) |
| `GitHubIssues` | Repo: issues, reviews first, issue type badges (replaces "Assigned to me: bugs and tasks") |
| `Ticker` | Static frames of the ticker: start, middle, seam |
| `Badges` | Finding categories and issue types |
| `Empty` | Empty and unavailable states |
| `ClaudeDeep` / `ClaudeFull` | Coding agents: chosen (dark) and rejected (full orange) |
| `Swipe` | Moving between contexts, screen map v2 |
| `Waiting` | Nothing yet: waiting for signals |
| `Sleep` | The old sleep scene (cloud, zzz), replaced by the sleep clock |
| (none) | Pickup ("PRs with no human, 30 d", "while you were away"), Routines, History ("last 30 days"): removed in screen set v2, never had their own artboards |
| `SleepNews` | Sleep clock with news since the last pickup: nothing new, A (chosen), B (Dock-style) |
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

`screens/*.png` were rendered from `src/*.dc.html` with Playwright and Chromium, using the artboards' default props, Montserrat embedded and animations off. Screens that fill values by script (the sleep clock variants) render empty there; the firmware renders replace them. Uploaded images (`/_blob/<id>`, the GitHub mark) are inlined from the design project's assets when rendering.
