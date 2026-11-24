# Assembly guide

How to put one cube together: enclosure v4.2, two side rings and the 9-LED top strip.
Pins and wires come from [wiring and netlist](README.md), parts from the [bill of materials](bom.md), the enclosure from [enclosure v4.2](../enclosure/README.md).

> Only the author has built a cube so far. Steps marked **check** are not written down for v4.2 yet: look at your parts before you commit to them, and open an issue with what you found.

## Before you start

- **Parts:** everything in the [bill of materials](bom.md), including 7 heat-set inserts M3 × 4 (OD 5), 7 screws M3 × 8 (ISO 7380) and 3 screws M2 × 5.
- **Tools:** soldering iron, multimeter, side cutters, heat gun or lighter for the heat shrink, a paper clip.
- **Printed parts:** A (front + left), B (bottom + right), C (top + back) and the carrier, from the [v4.2 print files](../enclosure/v4.2-print.md). Print the coupon first and pick the window skin thickness from it.
- **Strip width:** the carrier channel is 10.6 mm wide. A 10 mm strip fits; a 12 mm strip needs the channel widened to at least 12.6 mm and C reprinted.

Safety, for every step:

- Disconnect the battery before you solder or re-plug anything.
- Never plug the rear USB-C socket and the board's own USB-C at the same time: both feed the same VBUS.
- Never charge one cell from two chargers.

## 1. Battery adapter

Do this before the battery touches the board.

1. Board without USB and battery. Plug the MX1.25 pigtail into **BAT** and test continuity between header GND and each lead: the beeping lead is −, mark the other +.
2. On the battery, the red BEC lead must read +3.7 to 4.2 V.
3. Solder pigtail + to BEC red and − to BEC black, the two joints about 10 mm apart. Put 1.5 mm heat shrink on each joint and 4 mm over both.
4. Measure +3.7 to 4.2 V on the + of the MX1.25 plug.

## 2. Heat-set inserts

Press the 7 brass inserts into A's bosses with the soldering iron, straight and flush with the boss top.
Let them cool before you put a screw in.

## 3. Top strip into part C

The navy block inside C is the tub, open to the inside.

1. Solder three wires to the strip's DIN end, about 12 cm long: green to **DIN**, red to **+5V**, black to **GND**. End them in Dupont connectors **D1** (data), **D2** (+5V) and **D3** (GND).
2. Lay the strip LEDs-down into the three chambers, three LEDs per chamber, with the DIN end at **+x** (the CODING field). The strip's arrows then run right to left.
3. Lead the wires out at +x through the carrier's wire slot.
4. Press the carrier on until both latches click behind the ledges. To take it off again, bend the latches.

## 4. Rear USB-C socket into part C

1. Mount the panel socket in the round opening low in C's back wall. **Check:** how the socket is held in v4.2.
2. Plug a USB-A to USB-C cable into it and measure which lead carries about +5 V. Expect red, but trust the meter.
3. End the + lead in Dupont **D4** (F-F); it goes to header **VBUS**.
4. Splice the − lead into the strip's black GND wire on the C side, before D3.

Use a USB-A to USB-C cable for this socket: it has no 5.1 kΩ CC resistors, so a USB-C to USB-C charger may not power it.

## 5. Side rings

The left ring (RL) sits behind the logo in A, the right ring (RR) behind the logo in B.
**Check:** how the rings sit in their shrouds in v4.2 before you solder, so the wires leave on the right side.

1. Solder RL to RR with three short wires: RL **DO** to RR **DI**, RL **5V** to RR **5V**, RL **GND** to RR **GND**.
2. Solder three Dupont F wires to RL's input: yellow/green to **DI**, red/orange to **5V**, black/brown to **GND**. They go to the board header.
3. Solder three wires, about 8 cm, to RR's output: **DO**, **5V**, **GND**. End them in the counterparts of D1, D2 and D3.

No series resistor, capacitor or level shifter is fitted. Only if the strip flickers: 330 Ω in series with the strip's DIN and 100 µF / 6.3 V across its +5V and GND.

## 6. Board, screen and speaker

1. Put the screen into the round opening in A's front wall from the outside, glass flush with the wall.
2. Fix the board from the inside with 3 × M2 × 5 through the enclosure tabs into the board's standoffs. **Check:** the board's orientation in v4.2 so the USB-C and the PWR / BOOT switches line up with their openings.
3. Plug in the speaker that came with the board: its MX1.25 connector goes into **SPK**.
4. Connect the header. The LEDs run from **3V3**, not VBUS:

| Header pin | Wire | To |
| --- | --- | --- |
| 3 IO16 | data | RL DI |
| 6 3V3 | red/orange | RL 5V |
| 7 GND | black/brown | RL GND |
| 8 VBUS | D4 | rear USB-C socket + |

## 7. Test before you close

1. Flash the firmware over the board's own USB-C: [firmware](../../firmware/README.md#build).
2. Connect D1 to D3 between RR and the strip.
3. Power from the board's USB-C only. Both side rings light up: they never go dark, even before the cube has a state. Once the cube is paired, a top field in the wrong place means the strip's DIN end is not at +x.
4. Unplug USB, plug the battery into **BAT** and press **PWR**: the cube starts on battery.

## 8. Close the cube

1. Put the battery in. **Check:** where it lies in v4.2 so it clears the board and the ring shrouds.
2. Join B to A with 3 × M3 × 8 from the bottom.
3. Connect D1 to D4, then slide C on from the back. Tuck the wires so none sits under a screw block.
4. Fix C with 4 × M3 × 8 from the back.

The board's PWR and BOOT switches are reached with a paper clip through the 2.6 mm slots in the bottom:

- **PWR:** hold to power off, press to power on (on battery).
- **BOOT:** hold 5 s on a running cube for a factory reset; held while you plug in USB, it enters the bootloader for flashing.

## Next

Deploy the cloud and pair the cube: [deployment guide](../deploy.md), then [pairing](../user-guide.md#pairing-a-cube).
