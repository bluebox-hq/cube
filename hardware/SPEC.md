# Enclosure — requirements and component dimensions

Source of truth for the printed enclosure. The model (`hardware/split/concept.py`, OpenSCAD-free, `manifold3d`) takes every number from here; change a dimension here first, then in the model.

Units: mm. "Drawing" = Waveshare's dimension drawing for the ESP32-S3-Touch-AMOLED-1.75 (product page → Dimensions).

## Requirements (agreed with the owner)

1. **Cube 80 × 80 × 80** with a **45° chamfer of 1.5 on every edge and corner**. (v1 mixed R3 rounds with bed-side chamfers; the step where they met looked bad.) Printed on a **Bambu Lab A1** (AMS). Body in navy PLA, walls 2.4 (6 perimeters at 0.42). Inside: 75.2. The battery (68 × 55) sets the minimum. Slicer: elephant foot compensation 0.15.
2. **Two halves of three walls each**, no lid:
   - **A** = top + front + left;
   - **B** = bottom + back + right.
   They are joined by 3 screws from the bottom (bosses on A) and 3 locating pins (B into A's top plate).
3. **Display on the FRONT wall.** It is inserted from outside, with the glass flush with the wall. It is held by the board's own M2 standoffs, screwed from inside, so it does not wobble.
4. **Board access** (plus two real buttons on the top face, see TS12 below):
   - the board's USB-C takes a cable through a slot in the **top face** (flashing);
   - the on-board **PWR** and **BOOT** switches are reachable with a paper clip through slots in the bottom face. Both cannot be on the top, because the switches sit 146° from the USB-C around the rim.
5. **Logos (Bluebox "b")** on the left, right and back walls, printed **in place with the AMS** in **transparent filament**; no separate inserts. Behind each is a **WS2812B ring** in a light chamber. The top is plain. Faces are smooth except for the logos.
6. **Charging**:
   - A **USB-C panel socket low in the back wall**, wired to the board's header VBUS/GND. The board's AXP2101 charges the battery.
   - **No TP4056, no pogo pins, no dock.**
   - Never connect the panel socket and the board's own USB-C at the same time.
7. **Battery** lies flat on the floor of B, in corner guides.
8. **Cables** are held by **push-in clips** (C-shaped, press the wire in), not zip-tie bridges.
9. Nothing may be pressed by accident when the cube is laid on a side, because laying it on its side pauses auto-merge. Buttons are recessed or reachable only with a pin.
10. No part may be a loose island in the STL, except the logo counters, which print fused to the inlay in a multi-material print.

## Components

### Waveshare ESP32-S3-Touch-AMOLED-1.75 (standard)

| Item | Value | Source |
|---|---|---|
| Cover glass, outer | Ø 48.96 | drawing |
| Visible / active area | Ø 44.16 / Ø 43.76 | drawing |
| PCB | Ø 46.00 | drawing |
| Stack from the glass front | 0.60 / 1.10 / 2.05 (glass layers), 6.90 to PCB back, **10.40 to the end of the standoffs** | drawing |
| Mounting | 3 × **M2 standoffs, H 3.5**, on the back | drawing |
| Standoff positions, **drawing = back (component) side**, USB-C at +x, centre 0,0; seen from the screen side everything is mirrored (USB-C at −x) | (0, +20.50), (+13.75, −14.70), (−13.75, −14.70) | drawing |
| Plain holes | 2 × Ø 1.80; one at (+15.00, +16.50), the other near (−12.8, −18.7) (read off the drawing, not dimensioned) | drawing |
| USB-C | on the +x rim, axis y = 0, front of the receptacle 23.80 from centre; receptacle about 7.0–10.2 behind the glass | drawing / side view (estimated) |
| PWR, BOOT | side-actuated switches on the −x rim, 34° above (PWR) and below (BOOT) the x axis | drawing |
| 8-pin header, 2.54 | `IO18 IO17 IO16 RXD TXD 3V3 GND VBUS`, first pin at x = −12.70, row at y ≈ −18.30 | drawing, silkscreen |
| Battery connector | MX1.25 2P ("BAT"); speaker MX1.25 2P ("SPK") | Waveshare docs |
| Power | AXP2101: charges the Li-Po from VBUS; PWR held = off | schematic |

Screws: 3 × **M2 × 5** from inside through the enclosure tabs into the standoffs.

### Top fields (enclosure v4.2)

Three dead-front windows on the top, OBSERVE | REPO | CODING from left to right, each over its own walled chamber with 3 LEDs of one uncut **WS2812B 144/m strip of 9 LEDs** (62.5 cut to cut, DIN end at +x under CODING). The strip replaces the top ring and is the last element of the chain after the right ring: left ring 0–7, right ring 8–15, CODING 16–18, REPO 19–21, OBSERVE 22–24. Firmware mapping and options: `firmware/README.md` → LEDs; behaviour: ADR 0010.

### LED ring WS2812B, 8 LEDs (× 3, one per logo)

| Item | Value |
|---|---|
| Outer / inner diameter | **Ø 32 / Ø 16** |
| Height (seller) | 5 (PCB about 1.6 plus LEDs; verify) |
| Supply | 5 V, 18 mA per LED (seller); firmware caps brightness at 30 % |
| Enclosure | **Slides in sideways.** Solder the wires to the ring, push them through the Ø 10 hole in the chamber's back plate and pull them through from inside the cube. Then turn the ring so its solder pads trail and slide it in from the side of the chamber that faces the other half; that side is open while the halves are apart (left ring from the back, right ring from the front, back ring from the left). A 2.0 slot holds the PCB (Ø 32.3) and a 2.0 channel the LEDs (Ø 30.4). The back plate (2.6) stays closed except for the hole and a 1.4 × 4 groove that guides the wire behind the ring. Light chamber: a **funnel** 10 deep, from the logo window (44 × 51) down to the ring (Ø 30.4), in body colour. Its walls lean 34–46°, so it prints without supports trapped inside and spreads the light over the whole logo. Below about 8 deep the single LEDs show through. Logo 48 high. The PCB slot roof is a 32 mm bridge: let it bridge, do not support it, because supports would stay in the slot (paint a support blocker there if the slicer adds them) |

### Battery: Akyga Li-Pol 3500 mAh 1S 3.7 V

| Item | Value |
|---|---|
| Size | **68 × 55 × 6.7** |
| Connector | JST-BEC (the mating socket is included). **Needs an adapter to MX1.25 2P** for the board; check polarity with a meter before the first connection. |
| Enclosure | four L corner guides on the floor of B, 0.5 play per side, 5.7 high |

### USB-C panel socket (charging): ZLUSB GNC-KAB1

| Item | Value | Source |
|---|---|---|
| Type | waterproof round **press-in** panel USB-C socket, 2P: **power only, no data**; 20 V / 3 A; leads 150 mm, tinned | seller datasheet |
| Mounting diameter | **Ø 12** (round hole, drill or print) | seller datasheet |
| Body length | 16 (16.70 overall on the drawing) | seller datasheet / drawing |
| Flange | Ø 14.50, with a sealing gasket that must sit flat on the face | seller drawing / notes |
| Panel thickness for the clips | **not given**: confirm with `socket-test.stl` | |
| Wiring | red → header **VBUS**, black → header **GND** (the two pins at the end of the header); check red = + with a meter | seller pinout, Waveshare silkscreen |
| Enclosure | hole **Ø 12.2** (12 + 0.2 for FDM shrinkage) in the back wall at x = 27.5, z = 16.5: the flange stays on the flat face, clear of the back logo, and the body is clear of the battery. Test coupon: `python3 hardware/split/socket_test.py`, holes 12.0 / 12.2 / 12.4 (1, 2, 3 notches) in a 2.4 and a 1.2 wall | |
| Note | may not power from a USB-C → USB-C charger if it lacks the 5.1 kΩ CC resistors; a USB-A → USB-C cable always works | |

### Tact switch TS12-050 (TYP-63), 5 pcs, owned: 2 used (PWR, BOOT)

| Item | Value | Source |
|---|---|---|
| Body | **12.0 × 12.0**, height **5.0** (with actuator), THT | seller |
| Travel / force | 0.3 ± 0.15 / 160 ± 50 gf, return ≥ 40 gf; 12 V / 50 mA; 80 000 cycles | seller |
| Wiring | each in **parallel** to the board's own switch: two wires soldered to the pads of the on-board PWR / BOOT (each shorts its line to GND) | schematic |
| Enclosure | under the **top face**, at x = −14 (PWR) and x = +14 (BOOT), y = +8. **Pushed straight in from inside**, legs into the cube and towards front/back. Two snap hooks on its left and right (1.2 thick, 7 wide, 0.6 lip with a lead-in) catch the bottom edge of the body, so only the 5.0 height is relied on. 0.35 play per side. Above it is a **flexure pad** 10 × 10 on a 5 × 8 arm towards the back, 1.0 thick, with a Ø 5 × 2.0 nub 0.3 above the actuator. v1 print: a sliding channel with 0.15 play and 0.1 under the nub; the switch would not go in, and the pad on a 10 mm hinge was too stiff. |

### Owned, not used

- **TP4056 Li-Po charger** (USB-C): redundant, because the AXP2101 on the board charges. Do not connect two chargers to one cell.

## Enclosure features (current model)

| Feature | Value |
|---|---|
| Screen pocket | Ø 49.46 (glass + 0.25 per side), through the front wall into a cradle tube |
| Screw tabs | 3 × Ø 6, 2.0 thick, top face 10.40 behind the front face, Ø 2.4 holes |
| Board orientation | USB-C up into the top-face slot, PWR/BOOT down (34° either side of vertical), single standoff on the right (seen from the front). v1 print had the board mirrored: USB-C down behind the cradle wall |
| USB-C cable slot | 14 × 7.2 through the top face, 5.0–12.2 behind the front face |
| Switch pin slots | 2.6 wide, 5.0–11.0 behind the front face, radial, out through the bottom |
| Joining | bosses Ø 8 on A at (−33.5, −33.5), (33.5, −33.5), (−33.5, 33.5), each with a **heat-set brass insert M3 × 4, OD 5** (owned) in a Ø 4.2 × 5.5 hole. The 4.2 is a rule of thumb, about 0.8 under the OD; `socket-test.stl` has 4.0 / 4.2 / 4.4. Bosses are ribbed to A's walls. B's floor is thickened to 4.4 around each hole: Ø 3.4 clearance and a Ø 6.2 × 1.8 recess, so the head sits flush. **Screws: 3 × M3 × 8 button head (ISO 7380)** from below. v2 A and v2 B belong together; v2 A does not fit the v1 B. Pins Ø 3 from B at (0, 36.4), (36.4, 0), (31.5, 31.5) |
| Cable clips | C clips for 2.2 wire (r 1.1) and the USB-C lead (r 2.0), sunk 0.6 into the wall |
| Logos | printed **in place** from a second AMS filament: `half-X-logo-clear.stl` fills each window exactly (no clearance), the counter of the "b" is body colour |

## Print files (generated: `python3 hardware/split/concept.py`)

Per half, two STLs with one shared origin: `half-X-body.stl` (navy) and `half-X-logo-clear.stl` (transparent, printed in place by the AMS, never a separate insert).

In Bambu Studio, per half: drag **both files in together**, answer **"Yes"** to loading them as a single object with multiple parts, then right-click the logo part → filament 2. Lay A on its left face and B on its right face, so the logos are flat on the bed (Object → "Lay on face").

`make_3mf.py` (one plate, filaments pre-assigned) is **not reliable**: Bambu Studio loaded its parts as separate objects or merged them, in three attempts. Do not use it until it has been checked in Bambu Studio itself.

Slicer: Textured PEI plate, bed 60–65 °C, outer brim 5–8 mm (the R 4 edges at the bed overhang), first layer 30 mm/s; tree supports with a blocker in the ring slots. A logo that stands costs a filament change per layer, about 1 min each on the A1.

## Open

- USB-C panel socket dimensions (above).
- External TS12 buttons or paper-clip slots (above).
- Firmware: screen rotation and "upright" for a front-mounted screen, after the first fit.
