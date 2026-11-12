# Hardware: electronics and wiring

What is wired inside the cube, pin by pin, and what is planned.
The diagrams in [`docs/architecture/hardware.md`](../architecture/hardware.md) show the shape; this page is the build reference.
Dimensions of the board and the enclosure are in [`hardware/SPEC.md`](../../hardware/SPEC.md); the enclosure itself is in [`docs/enclosure`](../enclosure/README.md); parts are in [`bom.md`](bom.md).

> Drawn from the build notes (handoffs of 2026-11-09/10 and the owner's messages of 2026-11-11); verify against the board before soldering.

| Schematic | What |
| --- | --- |
| [`schematics/system-overview.svg`](schematics/system-overview.svg) | board, header, power, battery, speaker, switches, LED connectors (variant 2a) |
| [`schematics/led-chains.svg`](schematics/led-chains.svg) | the LED chain for variant 2a (three rings) and 2b (two rings + strip), DIN/DOUT order, indices |
| [`schematics/switches.svg`](schematics/switches.svg) | two TS12 switches in parallel with PWR and BOOT, purple and white wires |

![System overview](schematics/system-overview.svg)

## Board

Waveshare ESP32-S3-Touch-AMOLED-1.75, the only board (ADR [0003](../adr/0003-waveshare-esp32-s3-touch-amoled-1.75.md); bought 2026-11-03, arrived 2026-11-05).

| Part | What | Used by |
| --- | --- | --- |
| ESP32-S3R8 | 2 × 240 MHz, about 512 KB internal SRAM, 8 MB octal PSRAM, 16 MB flash | everything; internal RAM is the scarce resource (ADR [0012](../adr/0012-internal-ram-budget-psram-first.md)) |
| AMOLED | 1.75" round, 466 × 466, CO5300 over QSPI, capacitive touch | LVGL 9.3 |
| QMI8658 | IMU | lift, put down, nudge, in hand, orientation, auto-rotation |
| ES7210 | ADC, two front microphones and an echo-reference input | voice (ADR 0008/0009); echo reference unused |
| ES8311 | codec with on-board amplifier to the **SPK** MX1.25 2P connector | boot sound, chime, voice answers |
| AXP2101 | PMIC: charges the Li-Po from VBUS, power path; holding **PWR** powers off | not read by the firmware yet (battery level, dock detection are on the "Not yet" list in [`firmware/README.md`](../../firmware/README.md)) |
| **BAT** | MX1.25 2P battery connector | battery through an adapter; which pin is + is **not confirmed** |
| USB-C on the rim | flashing, serial log, power | the computer only |
| PWR, BOOT | side-actuated SMD switches on the −x rim, 34° above and below the x axis | see [Switches](#switches) |

The board's 3V3 rail (DCDC1) is rated 2 A in the AXP2101 datasheet; the board schematic was not checked (not verified).

### 8-pin header

Order from the Waveshare drawing and the silkscreen.

| # | Pin | Used for |
| --- | --- | --- |
| 1 | IO18 | free (candidate I²C for an add-on) |
| 2 | IO17 | free |
| 3 | IO16 | WS2812B data, the whole LED chain |
| 4 | RXD | free |
| 5 | TXD | free |
| 6 | 3V3 | LED power rail (rings and strip) |
| 7 | GND | the only ground pin; every ground chains through the rings to it |
| 8 | VBUS | the rear USB-C panel socket (charging input) |

PWR and BOOT are **not** on the header.

## Parts in the netlist

| Ref | Part |
| --- | --- |
| `U1` | the Waveshare board (`U1.HDR.<pin>`, `U1.BAT`, `U1.SPK`, `U1.SW_PWR`, `U1.SW_BOOT`) |
| `RL`, `RT`, `RR` | left, top and right ring: WCMCU-2812B-8 (8 × WS2812B 5050), pad row `DI · 5V · GND · DO` |
| `ST` | top strip: WS2812B 144 LED/m, 9 LEDs, about 62.5 mm, pads `+5V · DIN · GND` (variant 2b) |
| `J1` | rear USB-C panel socket ZLUSB GNC-KAB1, two 150 mm leads, power only |
| `BT` | Akyga Li-Pol 3500 mAh 1S, JST-BEC plug |
| `AD1` | adapter JST-BEC ⇄ MX1.25 2P (Molex PicoBlade pigtail) |
| `SW1`, `SW2` | TS12-050 tact switches, "PWR" and "BOOT" |
| `SPK1` | the speaker supplied with the board |

Wire colours: data yellow/green, LED supply red/orange, GND black/brown, switch signal purple, switch GND white.

## Variant 2a: what is built (current)

Three rings and two TS12 switches, moved unchanged from the v3 build into the v4.2 print.
The owner decided on 2026-11-11 not to re-solder: "I am only moving it into the new enclosure".

| # | From | Wire | To | Notes |
| --- | --- | --- | --- | --- |
| 1 | U1.HDR.IO16 | data (Dupont F) | RL.DI | |
| 2 | U1.HDR.3V3 | red/orange (Dupont F) | RL.5V | the rings run from **3V3**, not VBUS |
| 3 | U1.HDR.GND | black/brown (Dupont F) | RL.GND | |
| 4 | RL.DO | data | RT.DI | soldered both ends, about 12 cm |
| 5 | RL.5V | red | RT.5V | two wires on one joint |
| 6 | RL.GND | black | RT.GND | two wires on one joint |
| 7 | RT.DO | data (F-M Dupont pair) | RR.DI | the separable A ⇄ B joint of v3 |
| 8 | RT.5V | red (F-M Dupont pair) | RR.5V | |
| 9 | RT.GND | black (F-M Dupont pair) | RR.GND | |
| 10 | RR.DO | — | not connected | end of the chain |
| 11 | J1 + | red lead → Dupont F | U1.HDR.VBUS | check red = + (about 5 V) with a meter first |
| 12 | J1 − | black lead | RR.GND | spliced with the GND wire from RT; the charge current returns through the ring GND chain, so keep those wires short and thick |
| 13 | BT + (red) | AD1 | U1.BAT + | polarity not confirmed, see [Battery adapter](#battery-adapter) |
| 14 | BT − (black) | AD1 | U1.BAT − | |
| 15 | SW1 leg 1 | **purple**, male Dupont pin | not connected, insulated | would go to the PWR signal pad |
| 16 | SW1 leg 2 | **white** | ring-chain GND | soldered |
| 17 | SW2 leg 1 | **purple**, male Dupont pin | not connected, insulated | would go to the BOOT signal pad (GPIO0) |
| 18 | SW2 leg 2 | **white** | ring-chain GND | soldered |
| 19 | SPK1 | MX1.25 2P | U1.SPK | as supplied |

LED indices: RL 0–7, RT 8–15, RR 16–23, `LED_COUNT` 24.
This needs `CUBE_LED_TOP_RING=y`; the default on `main` since PR #61 is `n` (variant 2b), so a cube wired as 2a and flashed with the default build shows the right-ring colours on the top ring and the field colours on the right ring (ADR [0010](../adr/0010-top-led-fields.md), consequences).
Which default to keep is an open owner decision.

No series resistor, no bulk capacitor and no level shifter are fitted anywhere.

## Variant 2b: v4.2 target (not wired)

Two side rings and a 9-LED strip under the three top fields, designed 2026-11-09/10 for enclosure v4.2.
Field order follows ADR [0010](../adr/0010-top-led-fields.md), which supersedes the order in the first shopping list.

| # | From | Wire | To | Notes |
| --- | --- | --- | --- | --- |
| 1 | U1.HDR.IO16 / 3V3 / GND | as 2a | RL.DI / 5V / GND | unchanged |
| 2 | RL.DO / 5V / GND | 3 wires | RR.DI / 5V / GND | the top ring comes out: RL→RT and RT→RR wires joined wire-to-wire, 3 joints with heat shrink |
| 3 | RR.DO | green, Dupont D1 (F-M) | ST.DIN | DIN end at **+x (right, CODING)**; the strip's arrows run right → left |
| 4 | RR.5V | red, Dupont D2 | ST.+5V | the strip also runs from 3V3 |
| 5 | RR.GND | black, Dupont D3 | ST.GND | J1 − spliced into this wire on the C side |
| 6 | J1 + | orange/yellow, Dupont D4 (F-F) | U1.HDR.VBUS | J1 sits in part C's back wall |
| 7 | ST.BIN (WS2813 only) | — | **open conflict** | see [Open questions](#open-questions) |
| 8 | BT, SPK1, SW1, SW2 | as 2a | as 2a | |

LED indices: RL 0–7, RR 8–15, CODING 16–18 (DIN end, right), REPO 19–21, OBSERVE 22–24, `LED_COUNT` 25.
Strip LED centres at x = +27.78, +20.83, +13.89, +6.94, 0, −6.94, −13.89, −20.83, −27.78 mm (pitch 6.944); field centres +20.83 (CODING), 0 (REPO), −20.83 (OBSERVE).
Part C comes off through the four Duponts D1–D4; wires about 12 cm from the strip to the Duponts and 8 cm from the Duponts to the right ring.
Solder joints: 11 for the top and C, plus 2 for the battery adapter.
Only if the strip flickers (not fitted): 330 Ω in series with ST.DIN, 100 µF / 6.3 V across ST.+5V/GND.

![LED chains](schematics/led-chains.svg)

## Firmware coupling

- One chain on IO16, in [`firmware/main/hw/leds.c`](../../firmware/main/hw/leds.c); Kconfig *Bluebox Cube → LEDs*: `CUBE_LED_TOP_RING`, `CUBE_LED_FIELDS`, `CUBE_LED_FIELDS_OFFSET` (24 with the top ring, else 16), `CUBE_LED_FIELDS_DIN_AT_CODING` (default y) (PR #61).
- Brightness cap 30 % by default, 5–60 % in the web panel's Lights tab; saturated palette with gamma 2.2 on colour, not on brightness (PR #66).
- Side rings never go dark: a 12 % neutral floor offline, before the first state, or "Off" (PR #58).
- Meaning of the colours: [`docs/design/system`](../design/system/README.md#led-language).

## Switches

Two TS12 switches were added in the v1/v2 build (2026-11-06) under flexure pads in the top; v3 dropped them in favour of paper-clip slots in the bottom.
They are still wired in the current build.

- Intended wiring: each TS12 **in parallel** with the board's SMD switch, one wire to the signal pad and one to GND; each on-board switch shorts its line to GND. The GND pad is the one with 0 Ω to header GND.
- Purple = signal, white = GND (owner's photo, 2026-11-11).
- PWR and BOOT exist only on the switch pads at the board rim; the header has neither and the firmware reads no button on IO17/IO18. So the purple wires cannot be plugged in without soldering to the pads.
- Decision (2026-11-11): **insulate both purple pins, leave white connected, hide the switches.** PWR (hold = power off) and BOOT (5 s on a running cube = factory reset, erases Wi-Fi and identity) stay reachable with a paper clip through 2.6 mm slots in the bottom.
- Not known: whether the purple wires were ever soldered to the pads in v1/v2.

![Switches](schematics/switches.svg)

## Power

- The AXP2101 charges the battery from VBUS (rear socket J1 or the board's USB-C) and runs the board from either.
- **Never plug J1 and the board's USB-C at the same time**: both feed the same VBUS.
- J1 has no 5.1 kΩ CC resistors, so a USB-C to USB-C charger may not power it; a USB-A to USB-C cable always works.
- The LEDs take the header 3V3, so they work on battery. 5 V for the rings was rejected on 2026-11-11: dark on battery, and 3.3 V data is marginal at 5 V supply.
- WS2812B is specified from 3.5 V; on 3.3 V blue and white are dimmer, red and orange are fine, and 3.3 V data from the ESP32 is reliable.
- The TP4056 module owned from the first design is not used: never two chargers on one cell.
- Disconnect the battery before soldering or re-plugging.

## Measurements and estimates

| Quantity | Value | Source |
| --- | --- | --- |
| 24 LEDs full white | about 1.4 A | wiring guide (estimate) |
| 24–25 LEDs at the 30 % cap | about 0.45–0.47 A (25 × about 19 mA) | electronics handoff, 2026-11-09 |
| One field in one colour | about 10 mA | electronics handoff |
| Firmware image | about 2 MB of a 6 MB OTA slot | PR #66 |
| Red on the rings looked pink | RGB(255,40,40), no gamma, 30 % cap, 3V3 supply → fixed in firmware | PR #66, 2026-11-11 |

Nothing has been measured on the bench with a meter yet beyond the battery checks below.

## Battery adapter

From the electronics handoff (2026-11-09); do it before the first plug-in.

1. Board without USB and battery. Plug the pigtail into BAT; test continuity between header GND and each lead: the beeping lead is −, mark the other +.
2. On the battery, the red BEC lead must read +3.7 to 4.2 V.
3. Solder pigtail + to BEC red and − to BEC black, joints offset by about 10 mm, 1.5 mm heat shrink on each and 4 mm over both.
4. Measure +3.7 to 4.2 V on the + of the MX1.25 plug before plugging it into BAT.

## Speaker

The board's amplifier and the small speaker (about 1 W, no chamber) sound quiet and flat (2026-11-11).
PR #69 added loudness normalisation (up to +12 dB) and the codec at 100 %.
Proposed, not decided and not bought: a 40 mm full-range 4 Ω 3 W cavity speaker on the same SPK connector, which needs a 10–20 cm³ chamber and a grille in a reprinted enclosure.

## Ideas evaluated, not adopted

- 1.51" transparent OLED (SSD1309, 128 × 64) on IO17/IO18 I²C: no use case yet, nothing bought (2026-11-11).
- Heschen AD16-22D panel lamps, a cut 3 × 3 strip and a rigid 1 × 8 module for the top fields: replaced by one uncut 9-LED strip (2026-11-09).
- Pogo-pin dock with a 1N4007: dropped on 2026-11-06 (ADR [0011](../adr/0011-hardware-baseline-after-adr-0003.md)).

## Open questions

| # | Question | Since |
| --- | --- | --- |
| 1 | Default LED chain on `main`: keep `CUBE_LED_TOP_RING=n` (v4.2) or switch to `y` until the strip is soldered? | 2026-11-10 |
| 2 | The 4-wire strip the owner has (orange/green/red/white): WS2813 or another strip? If WS2813: BIN to GND (shopping list) or BIN insulated (2026-11-11 advice)? Check the datasheet; never BIN to 3V3. WS2813 is 12 mm wide and needs the carrier channel widened to ≥ 12.6 mm. | 2026-11-11 |
| 3 | Which BAT pin is +: measure (above). | 2026-11-09 |
| 4 | Restarts on the first voice hold (reset reason 1) and on pickup (reason not captured): supply dip when the microphones and amplifier start, or internal RAM? Capture `liveness: reset reason N`; try a direct 5 V / 2 A charger. | 2026-11-10 |
| 5 | Bigger speaker: after testing PR #69. | 2026-11-11 |
| 6 | Put this netlist into `hardware/` next to `SPEC.md` (the handoff asked to ask first). | 2026-11-09 |
