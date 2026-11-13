# Hardware

The physical cube: one board, one LED chain, a battery and a printed enclosure.
The source of truth for dimensions is [`hardware/SPEC.md`](../../hardware/SPEC.md); this page summarises what is on `main`.
Back to the [index](README.md).

## Board

One board only, the Waveshare ESP32-S3-Touch-AMOLED-1.75 (ADR [0003](../adr/0003-waveshare-esp32-s3-touch-amoled-1.75.md)).
Nothing is soldered to it; external parts plug into its 8-pin header and MX1.25 connectors.

```mermaid
flowchart LR
    subgraph board["Waveshare ESP32-S3-Touch-AMOLED-1.75"]
        mcu["ESP32-S3R8<br/>240 MHz, 8 MB PSRAM<br/>16 MB flash"]
        amoled["1.75 in round AMOLED<br/>466 × 466, touch"]
        imu["QMI8658 IMU"]
        adc["ES7210<br/>two front mics + echo reference"]
        dac["ES8311 codec<br/>SPK connector"]
        pmic["AXP2101 PMIC<br/>charger, power path"]
        usb["board USB-C<br/>flashing, serial log"]
        hdr["8-pin header<br/>IO18 IO17 IO16 RXD TXD 3V3 GND VBUS"]
        bat["BAT MX1.25"]
    end
    mcu -- "display + touch" --> amoled
    mcu -- "I2C" --> imu
    mcu -- "I2S + I2C" --> adc
    mcu -- "I2S + I2C" --> dac
    mcu -- "I2C" --> pmic
    usb --> pmic
    hdr -- "VBUS" --> pmic
    bat --> pmic
```

How the firmware uses it:

| Part | Firmware | Notes |
| --- | --- | --- |
| AMOLED + touch | LVGL through the BSP, [`ui/`](../../firmware/main/ui) | black backgrounds, sleep clock shifts against burn-in; UI rotated to the enclosure ([`ui/rotate.c`](../../firmware/main/ui/rotate.c)) |
| QMI8658 | [`hw/motion.c`](../../firmware/main/hw/motion.c), [`hw/nudge.c`](../../firmware/main/hw/nudge.c), [`hw/handheld.c`](../../firmware/main/hw/handheld.c) | lift, put down, orientation (side pauses auto-merge), auto-rotation, in hand |
| ES7210 | [`net/voice.c`](../../firmware/main/net/voice.c) | 16 kHz recording; the echo reference input is unused (ADR [0008](../adr/0008-talking-to-the-cube.md)) |
| ES8311 + speaker on SPK | `net/voice.c`, [`hw/sound.c`](../../firmware/main/hw/sound.c) | answers, chime, boot sound; speaker model (not verified) |
| AXP2101 | not used yet | battery level and dock detection are on the "Not yet" list; `reported.docked` is always true ([`firmware/README.md`](../../firmware/README.md)) |

## LED chain

One WS2812B chain on IO16, brightness capped at 30 % by default (5–60 % in the web panel).
The layout lives in [`hw/leds.c`](../../firmware/main/hw/leds.c) and the Kconfig menu *Bluebox Cube → LEDs* ([`Kconfig.projbuild`](../../firmware/main/Kconfig.projbuild)).

Default configuration on `main` (enclosure v4.2, `CUBE_LED_TOP_RING=n`, `CUBE_LED_FIELDS=y`, `CUBE_LED_FIELDS_OFFSET=16`, `CUBE_LED_FIELDS_DIN_AT_CODING=y`):

```mermaid
flowchart LR
    io16["IO16"] --> left["Left ring<br/>8 LEDs, 0-7<br/>twin leds.left"]
    left --> right["Right ring<br/>8 LEDs, 8-15<br/>twin leds.right"]
    right --> coding["CODING field<br/>16-18<br/>strip DIN end"]
    coding --> repo["REPO field<br/>19-21"]
    repo --> observe["OBSERVE field<br/>22-24"]
```

The three fields are one uncut WS2812B 144/m strip of 9 LEDs under dead-front windows labelled OBSERVE, REPO and CODING (ADR [0010](../adr/0010-top-led-fields.md), status *proposed*).
Their colours come from `leds.fields` in the twin, computed by `FieldsProjection` in the cloud.

Older wiring, `CUBE_LED_TOP_RING=y`:

```mermaid
flowchart LR
    io16["IO16"] --> left["Left ring 0-7"]
    left --> top["Top ring 8-15<br/>twin leds.front"]
    top --> right["Right ring 16-23"]
    right --> strip["Field strip from 24,<br/>if fitted"]
```

Built versus planned:

| Item | State |
| --- | --- |
| Three 8-LED rings, wired to the header (DI → IO16) | built, in the v2 enclosure ([`docs/HANDOFF.md`](../HANDOFF.md)) |
| Top 9-LED field strip | firmware and contract on `main`; enclosure v4.2 not printed (not verified on hardware) |
| Ring supply | the handoff says the rings take the header's 3V3; ADR 0003 describes VBUS through a 1N4007 — the wiring on the desk follows the handoff (not verified) |

## Power

```mermaid
flowchart LR
    charger["USB charger"] --> panel["USB-C panel socket<br/>back wall, power only"]
    panel -- "red → VBUS, black → GND" --> hdr["Board header"]
    hdr --> pmic["AXP2101<br/>charges, power path"]
    batt["Li-Po 1S 3.7 V 3500 mAh<br/>JST-BEC → MX1.25 adapter"] <--> pmic
    pmic --> sys["Board: ESP32-S3, display, codecs"]
    sys -- "3V3 on the header" --> leds["LED chain"]
    pc["Computer"] -.-> busb["Board USB-C<br/>flashing only"]
    busb -.-> pmic
```

- No dock, no pogo pins, no separate charger: the AXP2101 charges the battery from VBUS ([`hardware/SPEC.md`](../../hardware/SPEC.md), requirement 6).
- Never connect the panel socket and the board's own USB-C at the same time.
- The panel socket may not power from a USB-C to USB-C charger without CC resistors; a USB-A to USB-C cable always works.

## Enclosure

80 × 80 × 80 mm, 1.5 mm chamfers, navy PLA with logos printed in place in clear filament, Bambu Lab A1 with AMS.

### On `main` (v2, printed and assembled)

```mermaid
flowchart TB
    subgraph A["Half A: top + front + left"]
        a1["screen pocket, board on its M2 standoffs"]
        a2["left logo + ring chamber"]
        a3["3 bosses with M3 heat-set inserts"]
    end
    subgraph B["Half B: bottom + back + right"]
        b1["battery corner guides on the floor"]
        b2["USB-C panel socket, back wall"]
        b3["back and right logos + ring chambers"]
        b4["3 locating pins into A"]
    end
    B -- "3 × M3 × 8 from below" --> A
```

The model is generated by [`hardware/split/concept.py`](../../hardware/split/concept.py). The CAD model and its scripts are not in the repository.

### On the `feat/hardware-v3` branch (not on `main`)

The draft pull request for enclosure v3.1 and v4 carries CAD scripts and notes; summarised here only so the names are known:

- v4: **A** (front + left), **B** (bottom + back + right) and a **lid** (80 × 80 × 2.4, printed face down, clear "network" inlay, light cone for a top ring), hidden M3 screws.
- v4.1: the back wall joins the top as one L-shaped part, four back screws.
- v4.2 (top fields instead of the top ring) is described in `SPEC.md` and ADR 0010 on `main`; its model is not in the repository (not verified).

Parts named "C" or a "carrier" do not appear in the repository on any branch read for this page (not verified).

## Sources

- [`hardware/SPEC.md`](../../hardware/SPEC.md), [`docs/HANDOFF.md`](../HANDOFF.md), [`firmware/README.md`](../../firmware/README.md) (LEDs, Not yet)
- [`firmware/main/hw/leds.c`](../../firmware/main/hw/leds.c), [`firmware/main/Kconfig.projbuild`](../../firmware/main/Kconfig.projbuild)
- ADRs [0003](../adr/0003-waveshare-esp32-s3-touch-amoled-1.75.md), [0010](../adr/0010-top-led-fields.md)
- [`docs/hardware`](../hardware/README.md) for wiring and schematics; [`docs/design/system`](../design/system/README.md) for the enclosure top and LED language
