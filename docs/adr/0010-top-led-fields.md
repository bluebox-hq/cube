# 10. Three LED fields on the top of the cube

Date: 2026-11-10 · Status: proposed

## Context

Enclosure v4.2 replaces the round top window and its 8-LED ring with three small fields side by side, like cockpit annunciators: dead-front windows labelled **OBSERVE** (left), **REPO** (middle) and **CODING** (right).
Each field has its own walled light chamber over 3 LEDs of one uncut WS2812B 144/m strip of 9 LEDs.
The owner wants each field to say one thing at a glance: Bluebox and Dynatrace, GitHub, and the coding agents of ADR 0007.
Sometimes a field has two things to say at once (a pull request ready to merge and another one failing), and he wants to see both rather than have one hide the other.
ADR 0002 keeps every decision in the cloud, so the cube must receive the colours, not derive them.

## Decision

1. **Contract.** The twin's `leds` section gets an optional `fields` object with `observe`, `repo` and `coding`.
   A field is `{"color", "pattern", "alt"?}`: the ring colours plus `grey` (the dim neutral glow of an unavailable source), the ring patterns, and an optional second colour `alt`.
   The property is additive, so `v` stays 1: older firmware ignores it and newer firmware tolerates its absence.
2. **Alternation.** When more than one state applies, the field shows the two most important ones: `color` is the first, `alt` the second, `pattern` is `pulse`.
   The firmware shows each colour for about 1.2 s, rising and falling smoothly, and swaps them near the dim point, so the field never strobes.
   A third state and beyond is not shown on the field (the screen still lists everything).
3. **Rules and precedence**, most important first. The neutral states never pair with anything.

   | Field | 1st | 2nd | 3rd | 4th | Nothing applies | Source unavailable |
   |---|---|---|---|---|---|---|
   | OBSERVE | red breathe: an open critical finding (same rule as the front LEDs) | white spin: Bluebox investigates | | | blue breathe | grey solid: Bluebox poll failed or findings unavailable |
   | REPO | green breathe: a pull request ready to merge | red breathe: a pull request with failing checks or changes requested (`changes_requested`) | amber breathe: a review waits, or issues are assigned | white spin: checks run | blue breathe | grey solid: GitHub poll failed |
   | CODING | amber pulse: a session waits for the owner | red breathe: a session failed | white spin: an agent works | green pulse: a session finished less than 2 min ago | off | grey solid: the agents section is unavailable; off when no agent source is connected |

   So a critical finding while Bluebox investigates alternates red ⇄ white (the front LEDs keep spinning white, as before), a ready and a failing pull request alternate green ⇄ red, and a waiting and a failed session alternate amber ⇄ red.
   Attention comes before activity: what the owner can act on now, then what is broken, then what waits, then what runs.
4. **Overrides.** Incident mode turns all three fields red breathe, like the rings.
   While auto-merge is paused (cube on its side) REPO is amber solid, as the back LEDs are; the firmware applies this at once from its own orientation, the cloud confirms it with the next state.
5. **Firmware fallback.** Before the first state, offline, or with a twin that has no `fields`, every field glows dim neutral white, the same level as the side rings' floor.
6. **Chain.** The strip is the last element on IO16, after the side rings; the top ring is removed:
   left ring 0–7, right ring 8–15, CODING 16–18 (the strip's DIN end, on the right), REPO 19–21, OBSERVE 22–24, `LED_COUNT` 25.
   Brightness stays capped at 30 %.
   Kconfig keeps this configurable: `CUBE_LED_TOP_RING` for an older cube with the top ring (then the strip starts at 24), `CUBE_LED_FIELDS_OFFSET` and `CUBE_LED_FIELDS_DIN_AT_CODING` for a strip mounted elsewhere or turned round.

## Consequences

- Without the top ring the twin's `front` colour has no LEDs on a v4.2 cube; OBSERVE carries its meaning.
  `front` stays in the contract for older cubes and the simulator.
- The finished-session flash depends on the projection running: it lasts until the first state written 2 min or more after the session finished.
- REPO turns red for any open pull request in `changes_requested`, which also covers a requested change without failing checks; the GitHub source does not tell them apart today.
- A cube flashed with the default configuration but still wired with the top ring shows the right-ring colours on the top ring and field colours on the right ring; such a cube needs `CUBE_LED_TOP_RING=y`.
