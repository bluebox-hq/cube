# Hardware: electronics and wiring

What is wired inside the cube, pin by pin.
The current build is enclosure v4.2: two side rings, a 9-LED strip under the three top fields, and no extra switches.
The diagrams in [`docs/architecture/hardware.md`](../architecture/hardware.md) show the shape; this page is the build reference.
Dimensions of the board and the enclosure are in [`hardware/SPEC.md`](../../hardware/SPEC.md); the enclosure itself is in [`docs/enclosure`](../enclosure/README.md); parts are in [`bom.md`](bom.md).
Step by step: [assembly guide](assembly.md).

> Drawn from the build notes; verify against the board before soldering.

| Schematic | What |
| --- | --- |
| [`schematics/system-overview.svg`](schematics/system-overview.svg) | board, header, power, battery, speaker, LED connectors |
| [`schematics/led-chains.svg`](schematics/led-chains.svg) | the LED chain: two rings and the top strip, DIN/DOUT order, indices |

![System overview](schematics/system-overview.svg)

## Board

Waveshare ESP32-S3-Touch-AMOLED-1.75, the only board (ADR [0003](../adr/0003-waveshare-esp32-s3-touch-amoled-1.75.md)).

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
| PWR, BOOT | the board's own side-actuated SMD switches on the −x rim | see [Buttons](#buttons) |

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
| `U1` | the Waveshare board (`U1.HDR.<pin>`, `U1.BAT`, `U1.SPK`) |
| `RL`, `RR` | left and right ring: WCMCU-2812B-8 (8 × WS2812B 5050), pad row `DI · 5V · GND · DO` |
| `ST` | top strip: WS2812B 144 LED/m, 9 LEDs, about 62.5 mm, pads `+5V · DIN · GND` |
| `J1` | rear USB-C panel socket ZLUSB GNC-KAB1, two 150 mm leads, power only |
| `BT` | Akyga Li-Pol 3500 mAh 1S, JST-BEC plug |
| `AD1` | adapter JST-BEC ⇄ MX1.25 2P (Molex PicoBlade pigtail) |
| `SPK1` | the speaker supplied with the board |

Wire colours: data yellow/green, LED supply red/orange, GND black/brown.

## Netlist

Two side rings and a 9-LED strip under the three top fields (ADR [0010](../adr/0010-top-led-fields.md) for the field order).

| # | From | Wire | To | Notes |
| --- | --- | --- | --- | --- |
| 1 | U1.HDR.IO16 | data (Dupont F) | RL.DI | |
| 2 | U1.HDR.3V3 | red/orange (Dupont F) | RL.5V | the LEDs run from **3V3**, not VBUS |
| 3 | U1.HDR.GND | black/brown (Dupont F) | RL.GND | |
| 4 | RL.DO / 5V / GND | 3 wires, soldered | RR.DI / 5V / GND | |
| 5 | RR.DO | green, Dupont D1 (F-M) | ST.DIN | DIN end at **+x (right, CODING)**; the strip's arrows run right → left |
| 6 | RR.5V | red, Dupont D2 | ST.+5V | |
| 7 | RR.GND | black, Dupont D3 | ST.GND | J1 − spliced into this wire on the C side |
| 8 | J1 + | orange/yellow, Dupont D4 (F-F) | U1.HDR.VBUS | J1 sits in part C's back wall; check red = + (about 5 V) with a meter first |
| 9 | BT + (red) | AD1 | U1.BAT + | polarity not confirmed, see [Battery adapter](#battery-adapter) |
| 10 | BT − (black) | AD1 | U1.BAT − | |
| 11 | SPK1 | MX1.25 2P | U1.SPK | as supplied |

LED indices: RL 0–7, RR 8–15, CODING 16–18 (DIN end, right), REPO 19–21, OBSERVE 22–24, `LED_COUNT` 25.
Strip LED centres at x = +27.78, +20.83, +13.89, +6.94, 0, −6.94, −13.89, −20.83, −27.78 mm (pitch 6.944); field centres +20.83 (CODING), 0 (REPO), −20.83 (OBSERVE).
Part C comes off through the four Duponts D1–D4; wires about 12 cm from the strip to the Duponts and 8 cm from the Duponts to the right ring.
No series resistor, no bulk capacitor and no level shifter are fitted.
Only if the strip flickers: 330 Ω in series with ST.DIN, 100 µF / 6.3 V across ST.+5V/GND.

![LED chain](schematics/led-chains.svg)

## Firmware coupling

- One chain on IO16, in [`firmware/main/hw/leds.c`](../../firmware/main/hw/leds.c); Kconfig *Bluebox Cube → LEDs*: `CUBE_LED_TOP_RING=n` (the default), `CUBE_LED_FIELDS`, `CUBE_LED_FIELDS_OFFSET` 16, `CUBE_LED_FIELDS_DIN_AT_CODING` (default y) (PR #61).
- Brightness cap 30 % by default, 5–60 % in the web panel's Lights tab; saturated palette with gamma 2.2 on colour, not on brightness (PR #66).
- Side rings never go dark: a 12 % neutral floor offline, before the first state, or "Off" (PR #58).
- Meaning of the colours: [`docs/design/system`](../design/system/README.md#led-language).

## Buttons

There are no extra switches.
The board's own PWR and BOOT switches on the rim are reached with a paper clip through 2.6 mm slots in the bottom:

- **PWR**: hold to power off; press to power on (on battery).
- **BOOT**: hold 5 s on a running cube for a factory reset (erases Wi-Fi and identity); held while plugging USB in, it enters the ROM bootloader for flashing.

## Power

- The AXP2101 charges the battery from VBUS (rear socket J1 or the board's USB-C) and runs the board from either.
- **Never plug J1 and the board's USB-C at the same time**: both feed the same VBUS.
- J1 has no 5.1 kΩ CC resistors, so a USB-C to USB-C charger may not power it; a USB-A to USB-C cable always works.
- The LEDs take the header 3V3, so they work on battery; 3.3 V data from the ESP32 is reliable at that supply.
- WS2812B is specified from 3.5 V; on 3.3 V blue and white are dimmer, red and orange are fine.
- Never two chargers on one cell.
- Disconnect the battery before soldering or re-plugging.

## Measurements and estimates

| Quantity | Value | Source |
| --- | --- | --- |
| 25 LEDs at the 30 % cap | about 0.47 A (25 × about 19 mA) | electronics handoff, 2026-11-09 |
| One field in one colour | about 10 mA | electronics handoff |
| Firmware image | about 2 MB of a 6 MB OTA slot | PR #66 |

## Battery adapter

Do it before the first plug-in.

1. Board without USB and battery. Plug the pigtail into BAT; test continuity between header GND and each lead: the beeping lead is −, mark the other +.
2. On the battery, the red BEC lead must read +3.7 to 4.2 V.
3. Solder pigtail + to BEC red and − to BEC black, joints offset by about 10 mm, 1.5 mm heat shrink on each and 4 mm over both.
4. Measure +3.7 to 4.2 V on the + of the MX1.25 plug before plugging it into BAT.

## Speaker

The board's amplifier and the small speaker (about 1 W, no chamber) sound quiet and flat.
PR #69 added loudness normalisation (up to +12 dB) and the codec at 100 %.
Proposed, not decided: a 40 mm full-range 4 Ω 3 W cavity speaker on the same SPK connector, which needs a 10–20 cm³ chamber and a grille in a reprinted enclosure.

## Open questions

| # | Question | Since |
| --- | --- | --- |
| 1 | Strip width: the carrier channel is 10.6 mm; WS2812B 144 LED/m strips are usually 12 mm and then need the channel widened to ≥ 12.6 mm and part C reprinted. | 2026-11-13 |
| 2 | Which BAT pin is +: measure (above). | 2026-11-09 |
| 3 | Restarts on the first voice hold and on pickup: supply dip when the microphones and amplifier start, or internal RAM? Capture `liveness: reset reason N`; try a direct 5 V / 2 A charger. | 2026-11-10 |
| 4 | Bigger speaker: after testing PR #69. | 2026-11-11 |
