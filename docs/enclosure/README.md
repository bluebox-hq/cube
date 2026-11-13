# Enclosure

The printed cube: versions, parts, colours, print settings and where the model lives.
How it evolved, with the mistakes, is in [`docs/history/enclosure-and-printing.md`](../history/enclosure-and-printing.md).
Board and wiring: [`docs/hardware`](../hardware/README.md). Dimensions: [`hardware/SPEC.md`](../../hardware/SPEC.md).
The decision to treat each version as a versioned artefact: ADR [0017](../adr/0017-enclosure-is-a-versioned-artefact.md).

## Versions

| Version | Date | What | Where |
| --- | --- | --- | --- |
| Concept | 2026-10-29 … 11-04 | 75 mm → 9 cm cube, four lit side windows, 1.28" screen on top, magnetic lid, pogo-pin dock | design canvas only |
| OpenSCAD v1 | 2026-11-05 | parametric body, lid, dock, inlays (31 STLs) | lost with an agent's worktree |
| v1/v2 split halves | 2026-11-06 … 08 | two 3-wall halves, USB-C socket low on the back, screen from outside, clear logos printed in place, TS12 under flexure pads | `hardware/split/concept.py` on `main`; **printed and assembled** |
| v3 / v3.1 | 2026-11-08 | CAD, no knife edges, 0.4 mm chamfers, slim ring rails, third ring under a round top window, buttons dropped | CAD model, not in the repository |
| v4 | 2026-11-09 | three parts with hidden M3 screws; lid with a clear "neural network" decor | CAD model, not in the repository |
| v4.1 | 2026-11-09 | **A** front + left, **B** bottom + right, **C** top + back as one L piece sliding on from the back; 7 inserts, 7 screws | draft PR #19 (`v41_build.py`) |
| **v4.2** | 2026-11-10 | cockpit top: three dead-front LED fields, tub + carrier for a 9-LED strip, icon + word inlays | print files (STL + 3MF) in [`hardware/print/v4.2`](../../hardware/print/v4.2), see [v4.2 print files](v4.2-print.md) |

The print files of v4.2, the version being printed now, are in the repository: [v4.2 print files](v4.2-print.md) (files, orientation, print notes, renders, checksums).
**Gap:** the model itself is not: no build script and no CAD model, only the exports, this page and the inlay SVGs in [`docs/design/system/enclosure`](../design/system/enclosure).
Getting the model in is an open owner decision.

## Parts of v4.2

Print files, orientation table, renders and a geometry check: [v4.2 print files](v4.2-print.md).


| Part | Body | Colour | Volume (cm³) | Print orientation |
| --- | --- | --- | --- | --- |
| A front + left | shell | navy | 29.52 | left logo wall down |
| | "b" logo | clear | 1.90 | |
| | diffuser disc behind the logo | white | 1.32 | |
| B bottom + right | shell | navy | 29.48 | right logo wall down |
| | "b" logo | clear | 1.90 | |
| | diffuser disc | white | 1.32 | |
| C top + back | lid, tub, screw blocks | navy | 30.84 | top face down (inlays and dead-front on the plate) |
| | 3 window diffusers + 20 inlay bodies | white | 0.60 | |
| Carrier | holds the strip in the tub | navy | 1.28 | flat plate down, latches up |
| Coupon | test plate: skins 0.2 / 0.3 / 0.4 mm, diffusers, sample labels | navy + white | 4.89 + 0.40 | labels down |

Checks run in CAD on 2026-11-10: interference 0 over the 46 bodies of A + B + C assembled and the 37 bodies of the coupon; one lump per body; at least 1 mm clearance to ring shrouds, back-screw blocks, side walls, A's groove, the board and the USB-C socket.
The coupon still carries the old text labels, not the icons.

### Key dimensions (v4.2)

- Windows 18 × 10 mm; dead-front skin 0.3 mm navy over a 0.6 mm white diffuser.
- Tub: three chambers about 20 × 12 mm, 8 mm deep, walls 1.2 mm; divider tips 1.0 mm ending 0.2 mm above the strip PCB; 0.6 mm catch ledges with 45° lead-in.
- Carrier: 1.2 mm body, 10.6 mm channel for a 10 mm strip, 3 × 6 mm wire slot at +x, two latch arms 0.8 × 6 × 5.7 mm with 0.45 mm hooks.
- Inlays 0.8 mm deep (`v42_inlay_depth`).
- CAD parameters are prefixed `v42_` (`v42_strip_w`, `v42_channel_w`, `v42_skin`, `v42_diff`, `v42_led_gap`, `v42_win_x`, `v42_win_y`, `v42_chamber_y`, `v42_wall`, `v42_inlay_depth`, …); `v42_chamber_y` must go to ≥ 12.6 mm for a 12 mm WS2813 strip.
- Screws: 4 × M3 × 8 from the back and 3 × M3 × 8 from the bottom (ISO 7380 button head) into M3 × 4 OD5 inserts; board on 3 × M2 × 5.

## Top panel graphics

Three fields, left to right: Bluebox icon + OBSERVE, GitHub mark + REPO, robot + CODING.
Barlow Semi Condensed ExtraBold, 5 mm caps, every white stroke and navy gap ≥ 0.8 mm, checked with a nozzle simulation.
The Bluebox icon is one solid body; the GitHub mark is the official one supplied by the owner; the robot follows the firmware's `icon_robot()`.
Files and rules: [`docs/design/system/enclosure`](../design/system/enclosure), [design system → print graphics](../design/system/README.md#print-graphics).

## Assembly of the top strip

The navy block inside C is the tub, open to the inside (it faces up while C prints face down).

1. Lay the 9-LED strip LEDs-down into the three chambers, three LEDs per chamber, DIN end at +x (CODING).
2. Lead the wires out at +x through the carrier's slot.
3. Press the carrier on until both latches click behind the ledges. To remove it, bend the latches.

## Printer and materials

- Bambu Lab A1 with AMS lite (4 colours), 0.4 mm nozzle, textured PEI plate.
- Navy: Fiberlogy Easy PLA Navy Blue. Clear: for the logos (PLA or PETG: not confirmed). White: PLA for diffusers and inlays.
- Dry Fiberlogy at 50 °C for 4 h.

## Print settings

| Setting | Value |
| --- | --- |
| Visible walls | outer wall 40 mm/s, 205–210 °C, 0.12 mm layers |
| First layer under the 0.3 mm window skin | 0.10–0.15 mm (0.3 is not a multiple of 0.2); elsewhere 0.2 mm |
| First layer speed | 30 mm/s; first-layer infill 40 mm/s; line width 0.5 mm |
| Elephant foot | ≤ 0.05 mm |
| Bed | 65 °C first layer, 60 °C after |
| Part fan | 0 % for the first 3 layers, full from layer 4 |
| Fuzzy skin | "Contour", thickness 0.2, point distance 0.5 — never on white or clear parts or the C face |
| Ironing | none on white or clear parts or the C face |
| Brim | outer only, 5 mm, gap 0.1 |
| Clear filament | prime tower, nozzle 10 °C cooler, dried spool, Z-hop 0.4 spiral, avoid crossing walls |
| Plates | **one part per plate** |

### First-layer tips

- Wash the PEI plate with warm water and dish soap; do not touch it with fingers.
- Run bed levelling and flow calibration after washing.
- Glue stick on large flat faces.
- Let the plate cool to about 30 °C before removing parts.
- Keep drafts away: the A1 is an open printer.

## Colours in Bambu Studio

An STL carries no colour.
Export one STL per part per colour (`<part>-navy`, `-white`, `-clear`) and load them together as **one object with several parts**, then assign filaments by part name.
A 3MF per part with one body per colour does the same in one file; colours are still assigned by hand (the Bambu import was not verified).
`hardware/split/make_3mf.py` is unreliable.

## Where the model and exports live

| What | Where |
| --- | --- |
| Exports of 2026-11-10 | [`hardware/print/v4.2`](../../hardware/print/v4.2): 11 STL and 5 3MF; orientation, filament per file and print notes on [v4.2 print files](v4.2-print.md), which replaces the export's `README.txt`. Originals in the owner's export folder `bluebox-print-v42/final/`, screenshots in `bluebox-print-v42/screens/` |
| Earlier exports | folder `bluebox-print-v42/` (superseded by `final/`) |
| Inlay SVGs and the top layout | [`docs/design/system/enclosure`](../design/system/enclosure) |


## Open

- Put the v4.2 model into the repository (script or build log; the exports and notes are in [`hardware/print/v4.2`](../../hardware/print/v4.2)) and decide on draft PR #19.
- Reprint A, B and the carrier one per plate (start with B); check that C's inlays read well and that white does not bleed into the windows (the Bluebox icon is only 0.17 mm inside the keep-out; move it 0.5 mm forward if it bleeds).
- Side logo walls as separate slide-in panels (5 parts), so a rebrand reprints only two panels — asked 2026-11-10.
- Per-LED lamps (3 per field): probably dropped in favour of alternating colours.
- A chamber and grille for a bigger speaker.
