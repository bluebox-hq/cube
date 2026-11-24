# Bill of materials

Everything for one cube in its current build: enclosure v4.2 with two side rings and the 9-LED top strip ([README.md](README.md)).

## Electronics

| Part | Exact | Qty | Shop |
| --- | --- | --- | --- |
| Board | Waveshare ESP32-S3-Touch-AMOLED-1.75 (speaker included) | 1 | Kamami |
| LED rings | WCMCU-2812B-8 (8 × WS2812B 5050) | 2 | Botland / Allegro |
| LED strip | WS2812B, 144 LED/m, 5 V, 3 pads (+5V · DIN · GND), bare (IP20/IP30); 9 LEDs used, uncut | 1 m | Botland / Allegro |
| Battery | Akyga Li-Pol 3500 mAh 1S, 68 × 55 × 6.7 mm, JST-BEC | 1 | Botland / Allegro |
| Battery adapter | MX1.25 (Micro JST 1.25 / PicoBlade) 2-pin cable plug with leads, about 15 cm | 1 (+1 spare) | Allegro, TME |
| Rear USB-C socket | ZLUSB GNC-KAB1 panel socket, 2 leads 150 mm | 1 | Allegro |
| Dupont wires | F-F and F-M, 10 and 20 cm | 1 pack each | Botland / Allegro |
| Heat shrink | set with 1.5, 2.5 and 4 mm | 1 set | Allegro |
| Solder with flux | — | — | any |

**Strip width.** The carrier channel in part C is 10.6 mm wide.
A 10 mm strip fits as printed; most 144 LED/m strips are 12 mm and need the channel widened to ≥ 12.6 mm and C reprinted ([README.md, open questions](README.md#open-questions)).

## Fasteners

| Part | Exact | Qty | Use |
| --- | --- | --- | --- |
| Heat-set inserts | brass M3 × 4, OD 5 | 7 | in A's bosses |
| Screws | M3 × 8 button head, **ISO 7380**, hex 2 mm (not DIN 912) | 7 (+2) | A, B and C into the inserts |
| Screws | M2 × 5, DIN 912 A2 | 3 (+2) | board to its standoffs |

## Filament

Bambu Lab A1 with AMS lite, 0.4 mm nozzle ([enclosure](../enclosure/README.md#print-settings)).
Grams are solid bodies at 1.24 g/cm³ from the v4.2 print files (`docs/enclosure/v4.2-print.md`, PR #109); real use is lower for the bodies (infill) and higher overall (AMS purge, brim, the test coupon).

| Filament | Exact | For | Grams |
| --- | --- | --- | --- |
| Navy | Fiberlogy Easy PLA Navy Blue | A, B, C, carrier, coupon | about 120 (+6 coupon) |
| White | white PLA | diffusers, icon and word inlays | about 5 |
| Clear | transparent PLA | the two "b" logos | about 5 |

A 1 kg navy spool makes several cubes; any small spool of white and clear is enough.

## Tools

Soldering iron, multimeter, side cutters, heat gun or lighter for the heat shrink, a paper clip for PWR and BOOT.

## Not in the build

Optional, not in the current build: a 40 mm full-range 4 Ω 3 W speaker (needs a chamber and grille in a reprinted enclosure); 330 Ω and 100 µF / 6.3 V only if the strip flickers.

## Running costs

The cloud runs in your own Azure subscription, and you pay for it.
Shapes that drive the cost: IoT Hub F1 limits (8 000 messages/day, twin ≤ 32 KB, ADR 0002), the per-hour voice cap (ADR 0008), Container Apps runner jobs billed per use and a Basic container registry (ADR [0013](../adr/0013-ci-on-own-container-apps-runners.md)).
