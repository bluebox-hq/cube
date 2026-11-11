# 11. Hardware baseline after ADR 0003: no dock, LEDs on 3V3, rings and a top strip

Date: 2026-11-12 · Status: proposed

## Context

ADR [0003](0003-waveshare-esp32-s3-touch-amoled-1.75.md) chose the Waveshare board and, in passing, the parts around it: four WS2812B rings, a dock feeding 5 V into the header's VBUS, and rings powered from VBUS through a 1N4007, so they light only on the dock.
None of that was built.
On 2026-11-06 the dock was dropped (the pogo pins were never bought) and a USB-C panel socket went into the back wall.
The owner wanted the LEDs to work on battery, and less soldering.
The build has had three rings (left, top, right) since enclosure v3, and enclosure v4.2 replaces the top ring with three LED fields over a 9-LED strip (ADR [0010](0010-top-led-fields.md)).
`docs/architecture/hardware.md` (PR #70) flagged the contradiction between ADR 0003 and the wiring on the desk.

## Decision

Supersedes the external-parts sentence of ADR 0003's decision and its second consequence; the choice of board stands.

1. **No dock, no pogo pins.** Power and charging come through a rear USB-C panel socket (two leads, power only) wired to the header's VBUS and GND. The AXP2101 charges the battery; no other charger is used.
2. **LEDs on 3V3.** Every LED takes the header's 3V3 rail, not VBUS, and has no diode in series, so the LEDs work on battery. The brightness cap (30 % by default) keeps the current near 0.5 A.
3. **One chain on IO16.** Today: left ring 0–7, top ring 8–15, right ring 16–23. Enclosure v4.2: left ring 0–7, right ring 8–15, then the 9-LED strip with its DIN end under CODING (16–18), REPO (19–21), OBSERVE (22–24), as ADR 0010 point 6 says. The top ring leaves the chain when the strip is fitted.
4. **Battery** Li-Po 1S 3500 mAh through a JST-BEC ⇄ MX1.25 adapter into BAT.
5. **Board switches** are used through paper-clip slots; the external TS12 switches built into v1/v2 stay wired to GND only and unused.

## Consequences

- Blue and white are dimmer at 3.3 V than at 5 V; the firmware palette and gamma compensate (PR #66).
- The panel socket and the board's own USB-C share VBUS: never plug both. Without CC resistors the socket needs a USB-A to USB-C cable or a charger that powers without them.
- Battery level and dock detection stay unimplemented; `reported.docked` is always true.
- Moving from three rings to the strip is a wiring change and a firmware option (`CUBE_LED_TOP_RING`); which default ships is an open owner decision.
- The netlist lives in [`docs/hardware`](../hardware/README.md).

## Evidence

PR #10 (three rings), #58 (side-ring floor), #61 (fields, Kconfig chain), #66 (palette, gamma), #70 (inconsistency found); electronics handoff of 2026-11-09; owner's wiring decision of 2026-11-11.
