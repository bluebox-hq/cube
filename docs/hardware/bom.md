# Bill of materials

Parts that are in the cube, parts that are owned but spare, parts still to buy, and ideas.
Wiring is in [README.md](README.md).

**Claude never buys anything; the owner orders.**
Agents write or update this list and say what is missing; the owner decides and buys.

## In the cube (owned, in use)

| Part | Exact | Qty | Shop | Since |
| --- | --- | --- | --- | --- |
| Board | Waveshare ESP32-S3-Touch-AMOLED-1.75 | 1 | Kamami | 2026-11-03 (ADR 0003) |
| LED rings | WCMCU-2812B-8 (8 × WS2812B) | 3 wired (variant 2a); 2 in variant 2b | Botland / Allegro | 2026-10-30 |
| Battery | Akyga Li-Pol 3500 mAh 1S, 68 × 55 × 6.7 mm, JST-BEC | 1 | Botland / Allegro | 2026-10-30 |
| Rear USB-C socket | ZLUSB GNC-KAB1 panel socket, 2 leads 150 mm | 1 | — | 2026-11-06 |
| Tact switches | TS12-050 (TYP-63) | 2 wired, unused (5 owned) | — | 2026-11-06 |
| Heat-set inserts | M3 × 4, OD 5 | 7 needed (count what is left) | — | — |
| Dupont wires | F-F and F-M, 10 and 20 cm | packs | Botland / Allegro | 2026-10-30 |
| MX1.25 cable | came with the board order | 1 | Kamami | 2026-11-03 (use unclear) |
| Filament | Fiberlogy Easy PLA Navy Blue; a clear filament (PLA or PETG, not confirmed); white PLA | spools | — | — |

Tools owned: soldering iron, multimeter, wire-wrap tool (useless on SMD pads).

## Owned, spare (from the first XIAO design, 2026-10-30)

| Part | Qty | Note |
| --- | --- | --- |
| Seeed XIAO ESP32-S3 + pin headers | 1 (maybe 2) | earmarked for other projects |
| GC9A01 1.28" round display | 1 | superseded by the AMOLED |
| LIS3DH accelerometer (Adafruit 2809) + Qwiic→Dupont cable | 1 | superseded by the QMI8658 |
| WCMCU-2812B-8 ring | 1 (4 bought, 3 found) | the top ring becomes spare in variant 2b |
| D4184 MOSFET modules | 2 | the dock that needed them was dropped |
| HW-373 (TP4056) charger | 1 | **do not use**: the AXP2101 charges the cell |
| 330 Ω resistor, 47 µF capacitor | — | unused |
| Magnets | 8 | the magnetic bottom lid was dropped |
| TS12-050 | 3 | spare |

Not bought: pogo pins and dock parts (dock dropped 2026-11-06); ReSpeaker Lite was chosen on 2026-10-30 and superseded by the Waveshare board on 2026-11-03 (whether it was bought is unclear).

## To buy for v4.2

List of 2026-11-09 (electronics handoff); nothing on it is confirmed bought.

| # | Part | Exact | Qty | Why | Shop (suggested) | Status |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | WS2812B strip | 144 LED/m, 5 V, 10 mm, 3 pads, IP30 (or IP65 with the sleeve removed) | 1 m (9 LEDs used) | top fields | Botland | the owner has a 4-wire strip; type not confirmed (WS2813?) |
| 1-alt | WS2813 strip | 144 LED/m, 12 mm, 4 pads | 1 m | same | Botland | needs the carrier channel widened to ≥ 12.6 mm |
| 2 | Molex PicoBlade 2P pigtail (MX1.25) | 15134-0201, 100 mm, 28 AWG, cut in half | 1 | battery adapter AD1 | RS, TME, Allegro | unknown |
| 3 | Screws M3 × 8 button head | **ISO 7380**, hex 2 mm, head Ø 5.7 × 1.65 (not DIN 912) | 7 (+2) | parts A/B/C into the inserts | RS, Allegro | to check |
| 4 | Screws M2 × 5 | DIN 912 A2, head Ø 3.8 × 2.0 | 3 (+2) | board to its standoffs | any | to check |
| 5 | Heat shrink | 1.5 / 2.5 (+4) mm | 1 set | joints | Gotronik or any | to check |
| 6 | Pin header 1 × 8 male 2.54 | straight | 1 | only if the header has no pins | any | only if needed |
| 7 | Solder with flux | — | — | — | — | check |

## Proposed, not decided

Do not buy these without the owner's decision.

| Part | Why | Waits for |
| --- | --- | --- |
| 40 mm full-range speaker, 4 Ω 3 W | louder, fuller voice | testing PR #69; an enclosure chamber and grille |
| Clear PLA | if the clear filament is PETG (strings, bonds poorly to PLA) | the owner confirming the filament |
| 1.51" transparent OLED (SSD1309) | an add-on display idea | a use case |
| 330 Ω resistor, 100 µF / 6.3 V capacitor | only if the strip flickers | wiring variant 2b |

## Running costs

The cloud runs in the owner's Azure subscription and the owner pays for it.
Shapes that drive the cost: IoT Hub F1 limits (8 000 messages/day, twin ≤ 32 KB, ADR 0002), the per-hour voice cap (ADR 0008), Container Apps runner jobs billed per use and a Basic container registry (ADR [0013](../adr/0013-ci-on-own-container-apps-runners.md)).
