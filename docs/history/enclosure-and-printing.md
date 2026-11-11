# Enclosure and printing: how we got here

The discovery log of the printed enclosure, oldest first.
Each entry: symptom → what we tried → root cause → fix → lesson.
The current enclosure and how to print it are in [`docs/enclosure`](../enclosure/README.md); back to the [history index](README.md).

## Versions in one line

Original concept (2026-10-29) → OpenSCAD v1 with a dock (2026-11-05) → split halves v1/v2, printed (2026-11-06…08) → CAD v3/v3.1 (2026-11-08) → v4 → v4.1 (2026-11-09) → v4.2 cockpit top (2026-11-10) → v4.2 icon inlays (2026-11-10) → printing (2026-11-10/11).

## Discovery log

### First design reviewed before building (2026-10-29/30)

- **Symptom:** the first design (75 mm cube, XIAO ESP32-S3, 1.28" screen on top, four lit side windows, pogo-pin dock through a 1N4007) had not been checked by anyone.
- **Tried:** three independent persona reviews (electronics engineer, IoT maker, product reviewer).
- **Findings:** the HW-373 charger has no power path, the 1N4007 drops too much from 5 V, the dock could short, amplifier and Wi-Fi peaks; voice needs half-duplex. Product: the light is the value.
- **Fix:** 2026-11-03 switch to the all-in-one Waveshare board (ADR [0003](../adr/0003-waveshare-esp32-s3-touch-amoled-1.75.md)); 9 cm cube accepted.
- **Lesson:** critical reviews before buying are cheap.

### OpenSCAD enclosure lost (2026-11-05)

- **Symptom:** the parametric OpenSCAD model with a dock (31 STLs) existed only in an agent's worktree, never pushed.
- **Root cause:** a session restart lost the worktree.
- **Fix:** none needed: the dock was dropped the next day.
- **Lesson:** push work in progress; a worktree is not storage.

### No dock (2026-11-06)

- **Decision:** pogo pins were not bought; the dock went away. A USB-C panel socket low on the back wall feeds VBUS; two 3-wall halves; screen inserted from outside; logos printed in place in clear; TS12 PWR/BOOT under flexure pads in the top.
- **Recorded in:** ADR [0011](../adr/0011-hardware-baseline-after-adr-0003.md).

### v1/v2 printed badly (2026-11-06…08)

- **Symptom:** knife-edge corners at the 45° mitre, stringing; ring pockets clunky; the TS12 snap holder did not hold the switch; the flexure pad was too stiff.
- **Fix:** v3/v3.1 in CAD (2026-11-08): split without knife edges, 0.4 mm chamfers, plain back with only the USB-C socket, slim ring rails ("why such big holders, wouldn't light rails on 2 sides do?"), 0.6 mm white diffusers, the board's display tab on a rib with a teardrop cradle roof so A prints without supports; buttons dropped for paper-clip slots.
- **Lesson:** dry the filament (Fiberlogy at 50 °C for 4 h), slow outer walls (40 mm/s, 205–210 °C, 0.12 mm layers for visible walls).

### Top looked weak (2026-11-09)

- **Symptom:** v4 (three parts, hidden M3 screws, a clear "neural network" decor on the lid) still had a weak-looking round top, and three screws on top looked poor.
- **Fix:** v4.1 (commit 31f5990): part C is top + back as one L piece sliding on from the back, four M3 from the back plus three from the bottom: 7 inserts, 7 screws.
- **Lesson:** ask the owner on looks early; he decides by eye.

### Cockpit top (2026-11-09/10)

- **Symptom:** the owner wanted the top to read like cockpit annunciators.
- **Fix:** v4.2: three 18 × 10 mm dead-front windows (0.3 mm navy skin over a 0.6 mm white diffuser), a tub with three walled chambers over a 9-LED strip, a carrier with two snap latches; the round top ring and its cone removed (ADR [0010](../adr/0010-top-led-fields.md)).
- **What went wrong in CAD:** suppressing the v4 cone and decor upstream broke back screw holes, C's cut-paste bodies, grew half A to 45.9 cm³ and lost C's lid. Removal was redone with features at the end of the timeline. Bahnschrift (a variable font) failed every boolean (`ASM_INCONS_REL`). An open Move/Copy dialog blocked the MCP until the owner closed it.
- **Lesson:** never suppress upstream; add end-of-timeline features. No variable fonts for geometry. Close modal dialogs.

### Labels vanished (2026-11-10)

- **Symptom:** on the first print of C, the 3.0 mm Franklin Gothic labels broke up ("CODING AGENT") or became empty recesses.
- **Root cause:** letter strokes thinner than the 0.4 mm nozzle path.
- **Fix:** icon + one short word per field, Barlow Semi Condensed ExtraBold 5 mm caps, every white stroke and navy gap ≥ 0.8 mm, checked with a nozzle simulation; MONITOR renamed **OBSERVE** by the owner; middle field = official GitHub mark (owner-supplied); inlay depth 0.6 → 0.8 mm. Files in [`docs/design/system/enclosure`](../design/system/enclosure) (PR #72).
- **Lesson:** print graphics are checked for the nozzle before printing (design system rule).

### An STL has no colour (2026-11-10)

- **Symptom:** "I exported to STL and there is only one material".
- **Root cause:** STL carries no colour.
- **Fix:** export one STL per part per colour and load them in Bambu Studio as one object with several parts; since 2026-11-10 also one 3MF per part with one part per colour (colours still assigned by hand). `hardware/split/make_3mf.py` is unreliable.
- **Lesson:** name every body `<part>-<colour>`.

### Four parts on one plate failed (2026-11-10)

- **Symptom:** C printed fine, the other three tore off the plate.
- **Root cause:** the clear filament oozed at colour changes, the nozzle hit the blobs and lifted corners; brim ears too small.
- **Fix:** one part per plate, a prime tower, nozzle 10 °C cooler for clear, dry the spool, outer brim 5 mm, glue stick on big flat faces, Z-hop.
- **Lesson:** multi-colour parts print alone.

### Where does the strip go? (2026-11-11)

- **Symptom:** the owner did not recognise the navy "cuboid" inside C.
- **Answer:** it is the tub, open to the inside. Lay the strip LEDs-down into the chambers (3 per chamber), wires out at +x through the carrier slot, press the carrier until both latches click.
- **Lesson:** an assembly note belongs next to the export ([`docs/enclosure`](../enclosure/README.md#assembly-of-the-top-strip)).

## Still open

- Move v4.2 into the repository: build log or script, exports, README (ADR [0017](../adr/0017-enclosure-is-a-versioned-artefact.md)); draft PR #19 holds v3–v4.1.
- Side logo walls as separate slide-in panels (5 parts) — asked 2026-11-10.
- Per-LED lamps (3 per field) — probably superseded by alternating colours (ADR 0010).
- Room for a bigger speaker.
- A wider channel if the strip is a 12 mm WS2813.
- The test coupon still has the old labels.
