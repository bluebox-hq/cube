"""Concept: cube split into two 3-face corners, screen inserted from outside, USB-C in the back wall."""
import math
import os
import sys
import types

import numpy as np

HW = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
src = open(os.path.join(HW, "export.py")).read().replace("CUBE = 90.0", "CUBE = 80.0").replace("LOGO_Z = 47.0", "LOGO_Z = 39.5").replace("LOGO_H = 56.0", "LOGO_H = 48.0").replace("CH_DEPTH = 13.5", "CH_DEPTH = 10.0").replace("CH_W = 50.0", "CH_W = 44.0").replace("RING_POCKET_D = 2.2", "RING_POCKET_D = 4.0").replace("RING_BACK_T = 1.2", "RING_BACK_T = 2.6").replace("RING_ID = 20.0", "RING_ID = 16.0").replace("RING_POCKET_CLEAR = 0.6", "RING_POCKET_CLEAR = 0.3").replace("INLAY_CLEAR = 0.2 ", "INLAY_CLEAR = 0.0 ")
ex = types.ModuleType("ex")
ex.__file__ = os.path.join(HW, "export.py")
sys.modules["ex"] = ex
exec(compile(src, "export.py", "exec"), ex.__dict__)
from manifold3d import Manifold  # noqa: E402

box, cyl_z, cyl_x, rot_z = ex.box, ex.cyl_z, ex.cyl_x, ex.rot_z
CUBE, HALF, INNER, WALL, EPS = ex.CUBE, ex.HALF, ex.INNER, ex.WALL, ex.EPS
OUT = os.path.dirname(os.path.abspath(__file__))

EDGE_R = 3.0                     # outer edges and corners rounded
RING_PCB_SLOT, RING_LED_SLOT = 2.0, 2.0   # ring PCB (about 1.6) and its LEDs (about 1.6), with play
RING_LED_D = 30.4                # the LEDs sit inside r 15; the PCB edge (r 16) is held by the strips outside
# Assembly: solder the wires to the ring, thread them through the small hole in the back plate, pull
# them through from inside the cube, then slide the ring in sideways (from the side of the chamber that
# faces the other half, open while the halves are apart). Turn the ring so its solder pads trail, on the
# entry side: the hole sits there, and a groove behind the ring guides the wire while it slides.
WIRE_HOLE, WIRE_GROOVE_W, WIRE_GROOVE_T, PAD_R = 10.0, 4.0, 1.4, 12.0
# Side each ring comes in from, as local +y (+1) or -y (-1) of its face frame; always the side facing the other half:
RING_SLIDE = {"right": -1, "back": 1, "left": -1}

# ---- board: Waveshare dimension drawing (ESP32-S3-Touch-AMOLED-1.75) -------------
GLASS_D = 48.96                  # cover glass, outer
PCB_D = 46.00
STACK_T = 10.40                  # glass front -> end of the M2 standoffs (6.90 to the PCB back + 3.5)
CLEAR = 0.25                     # radial play in the pocket
TAB_T, TAB_D = 2.0, 6.0          # screw tabs under the standoffs; M2 x 5 screws from inside
SCREW_HOLE = 2.4
# Waveshare's drawing shows the board from its BACK (component side). Seen from the screen side it is
# mirrored: USB-C at -x (180 deg), PWR/BOOT at +-34 deg around +x. (v1 print used the drawing as a front
# view, so the USB-C ended up pointing down behind the cradle wall.)
# Built as if on the top face (screen side up), then turned onto the front face:
# USB-C points up into the top-face slot, PWR/BOOT down, 34 deg either side.
BOARD_ROT = -90.0                # screen-side 180 deg (USB-C) -> up once the plate is turned to the front
SCREEN_FACE = "front"
# Access to the board itself, screen-side frame (drawing angles mirrored: 180 - a)
SWITCH_ANGLES = (34.0, -34.0)
SWITCH_DEPTH = (5.0, 11.0)       # behind the glass front; a slot, so the exact actuator depth does not matter
PIN_W = 2.6                      # paper clip / SIM tool
USB_DEPTH = (5.0, 12.2)          # plug overmould around the receptacle (centre about 8.6 behind the glass)
USB_W = 14.0
# Two TS12-050 tact switches (12.0 x 12.0, H 5.0, travel 0.3) under the TOP face, wired in parallel to the
# board's PWR and BOOT. The top face has a flexure pad over each (U-cut, hinge towards the back); a nub
# under the pad rests on the switch. Each switch is pushed straight in from inside, legs pointing into the
# cube, legs towards front/back; two hooks (left/right) catch the bottom edge of its body.
BUTTONS = [(-14.0, 8.0), (14.0, 8.0)]       # (x, y) on the top face: PWR left, BOOT right
SW, SW_H = 12.0, 5.0
PAD, PAD_GAP, PAD_T, NUB_D, NUB_L = 10.0, 0.6, 1.0, 5.0, 2.0
ARM_W, ARM_L = 5.0, 8.0          # the pad hangs on this arm (softer than a pad-wide hinge)
NUB_GAP = 0.3                    # actuator top below the nub (switch travel 0.3 +- 0.15)
SW_PLAY = 0.35                   # per side around the 12.0 body (FDM walls print thick)
HOOK_T, HOOK_W, HOOK_LIP, HOOK_LIP_H = 1.2, 7.0, 0.6, 1.2
STANDOFFS = [(-x, y) for x, y in [(0.0, 20.50), (13.75, -14.70), (-13.75, -14.70)]]   # drawing -> screen side
# battery: Akyga Li-Pol 3500 mAh 1S, 68 x 55 x 6.7 mm
BAT_L, BAT_W, BAT_T = 68.0, 55.0, 6.7          # Akyga 3500 mAh 1S
# USB-C panel socket in the back wall, low
# Round press-in waterproof USB-C socket ZLUSB GNC-KAB1, two leads (power only, red VBUS, black GND).
# Datasheet: mounting diameter 12 mm, body length 16 mm; seller drawing: flange O 14.50, overall 16.70.
# Panel thickness for the clips is not given: confirm with socket-test.stl (12.0 / 12.2 / 12.4 in 2.4 and 1.2).
SOCK_FLANGE_D, SOCK_LEN, SOCK_BODY_D = 14.5, 16.7, 12.0
SOCK_D = 12.2                    # 12 mm mounting hole + 0.2 for FDM shrinkage of small holes
SOCK_X, SOCK_Z = 27.5, 16.5      # flange clear of the rounded edge and the back logo; body clear of the battery
# joint
JOIN_SCREWS = [(-33.5, -33.5), (33.5, -33.5), (-33.5, 33.5)]   # bosses on A, screws from the bottom; clear of battery and pin slots
# Heat-set brass inserts M3, length 4, OD 5 (seller listing). Hole 4.2: rule of thumb ~0.8 under OD, not a
# seller figure; socket-test.stl has 4.0 / 4.2 / 4.4 to check. Screws: M3 x 8 button head (ISO 7380) from below.
INSERT_L, INSERT_D = 4.0, 4.2
JOIN_PAD = 0.0                    # 0: matches the B half already printed (v1); 2.0 would thicken B's floor for a deeper head recess
PINS = [(0.0, 36.4), (36.4, 0.0), (31.5, 31.5)]                # B's back/right walls -> A's top plate

C = np.array([0.0, 0.0, HALF])


def pyramid(face):
    h = HALF
    sq = {
        "top": [(x, y, CUBE) for x in (-h, h) for y in (-h, h)],
        "bottom": [(x, y, 0) for x in (-h, h) for y in (-h, h)],
        "front": [(x, -h, z) for x in (-h, h) for z in (0, CUBE)],
        "back": [(x, h, z) for x in (-h, h) for z in (0, CUBE)],
        "left": [(-h, y, z) for y in (-h, h) for z in (0, CUBE)],
        "right": [(h, y, z) for y in (-h, h) for z in (0, CUBE)],
    }[face]
    # grow slightly outward so the shell is fully covered
    pts = [tuple(C + (np.array(p) - C) * 1.02) for p in sq] + [tuple(C)]
    return Manifold.hull_points(pts)


def wedge(face):
    """Vertical 45-degree wedge (whole height) owned by a side face."""
    ang = {"right": 0, "back": 90, "left": 180, "front": 270}[face]
    tri = Manifold.hull_points([(0, 0, -1), (200, -200, -1), (200, 200, -1),
                                (0, 0, CUBE + 1), (200, -200, CUBE + 1), (200, 200, CUBE + 1)])
    return rot_z(tri, ang)


def clip_c(x, y, z, axis, r_in, gap_deg=70, length=6.0):
    """Push-in C clip: a ring with an opening, axis along X or Y, lying on a wall."""
    seg = 48
    ring = (Manifold.cylinder(length, r_in + 1.4, r_in + 1.4, seg) - Manifold.cylinder(length, r_in, r_in, seg))
    cut = Manifold.hull_points([(0, 0, -1), (50, -50 * math.tan(math.radians(gap_deg / 2)), -1),
                                (50, 50 * math.tan(math.radians(gap_deg / 2)), -1),
                                (0, 0, length + 1), (50, -50 * math.tan(math.radians(gap_deg / 2)), length + 1),
                                (50, 50 * math.tan(math.radians(gap_deg / 2)), length + 1)])
    return ring - cut, (r_in + 1.4)


def build():
    corners = [Manifold.sphere(EDGE_R, 48).translate([sx * (HALF - EDGE_R), sy * (HALF - EDGE_R), z])
               for sx in (-1, 1) for sy in (-1, 1) for z in (EDGE_R, CUBE - EDGE_R)]
    outer = Manifold.batch_hull(corners)
    # The edges around the left and right faces lie on the print bed: a round edge there leans out
    # ~50 deg from the very first layer and curls up. Make those edges a 45 deg chamfer instead.
    e = EDGE_R
    pts = [(sx * (HALF - e), sy * HALF, z) for sx in (-1, 1) for sy in (-1, 1) for z in (0.0, CUBE)]
    pts += [(sx * HALF, sy * (HALF - e), z) for sx in (-1, 1) for sy in (-1, 1) for z in (e, CUBE - e)]
    outer = outer ^ Manifold.hull_points(pts)
    shell = outer - box(-INNER, INNER, -INNER, INNER, WALL, CUBE - WALL)
    blk, _, _, air = ex.chamber_parts()
    wc = ex.window_cuts()
    x_back = ex.X_PLATE_IN + ex.RING_BACK_T          # back plate stays closed behind the ring
    # Light chamber as a funnel from the logo window to the ring: its walls lean 30-45 deg, so it
    # prints without supports whichever way the face lies (a box chamber needs supports that would
    # stay trapped inside), and it throws the light onto the whole logo.
    mouth = box(ex.INNER - 0.01, ex.INNER + EPS, -ex.CH_HALF, ex.CH_HALF, ex.CH_Z0, ex.CH_Z1)
    air = Manifold.batch_hull([mouth, ex.cyl_x(RING_LED_D, ex.X_LED - EPS, ex.X_LED, 0, ex.LOGO_Z)])

    def swept_disc(d, x0, x1, direction):
        disc = ex.cyl_x(d, x0, x1, 0, ex.LOGO_Z)
        return Manifold.batch_hull([disc, disc.translate([0, direction * 36.0, 0])])

    def ring_cut(face):
        sd = RING_SLIDE[face]
        pcb = swept_disc(ex.RING_OD + ex.RING_POCKET_CLEAR, x_back, x_back + RING_PCB_SLOT, sd)
        leds = swept_disc(RING_LED_D, x_back + RING_PCB_SLOT - EPS, ex.X_LED + EPS, sd)
        hole = ex.cyl_x(WIRE_HOLE, ex.X_PLATE_IN - 1, x_back + EPS, sd * PAD_R, ex.LOGO_Z)
        y0, y1 = sorted((sd * PAD_R, sd * 40.0))
        groove = box(x_back - WIRE_GROOVE_T, x_back + EPS, y0, y1, ex.LOGO_Z - WIRE_GROOVE_W / 2, ex.LOGO_Z + WIRE_GROOVE_W / 2)
        # the chamber's side on the entry side is open all the way down to the logo wall: the funnel
        # swept sideways, stopping short of the outer wall
        side = Manifold.batch_hull([air, air.translate([0, sd * 40.0, 0])]) ^ box(x_back, ex.INNER - 0.05, -60, 60, -10, 100)
        return pcb + leds + hole + groove + side

    parts = {q: {"add": [], "cut": [], "clear": [], "after": []} for q in "AB"}
    owner = {"top": "A", "front": "A", "left": "A", "bottom": "B", "back": "B", "right": "B"}
    for face, p in owner.items():
        parts[p]["add"].append(shell ^ pyramid(face))
    # weld the mitred seams between faces of the same half (touching solids stay separate otherwise)
    normal = {"top": (0, 0, 1), "bottom": (0, 0, -1), "front": (0, -1, 0), "back": (0, 1, 0),
              "left": (-1, 0, 0), "right": (1, 0, 0)}
    for f1, p1 in owner.items():
        for f2, p2 in owner.items():
            n1, n2 = np.array(normal[f1], float), np.array(normal[f2], float)
            if f1 >= f2 or p1 != p2 or abs(n1 @ n2) > 0.5:
                continue
            axis = np.cross(n1, n2)
            mid = C + (n1 + n2) * HALF                       # the shared edge, middle
            d = (n1 - n2) / np.linalg.norm(n1 - n2) * 0.6   # weld half-thickness
            pts = [tuple(q + s_ * d) for q in (C, mid + axis * (HALF + 1), mid - axis * (HALF + 1)) for s_ in (-1, 1)]
            weld = shell ^ Manifold.hull_points(pts)
            for f, q in owner.items():
                if q != p1:
                    weld = weld - pyramid(f)          # never reach into the other half at the corners
            parts[p1]["add"].append(weld)
    for face, ang in ex.FACES.items():
        if face == SCREEN_FACE:
            continue
        p = owner[face]
        w = wedge(face)
        parts[p]["add"].append(rot_z(blk, ang) ^ w)
        parts[p]["cut"] += [rot_z(air + ring_cut(face), ang), rot_z(wc, ang)]
        # logo printed in place from a second AMS filament (clear): it fills the window exactly;
        # the counter of the "b" stays body colour and fuses to the clear part
        wall = box(INNER - EPS, HALF, -HALF, HALF, 0, CUBE)
        counter = ex.extrude_pq_to_x(ex.LOGO_COUNTER, INNER - EPS, HALF)
        parts[p]["clear"].append(rot_z((wc ^ wall) - counter, ang))
        parts[p]["after"].append(rot_z(counter ^ wc, ang))

    # --- screen pocket, inserted from outside, glass flush with the top face
    scr_add, scr_cut = [], []
    tab_top = CUBE - STACK_T
    pocket_r = GLASS_D / 2 + CLEAR
    cradle = cyl_z(2 * pocket_r + 4.0, tab_top - TAB_T, CUBE - WALL + EPS) - cyl_z(2 * pocket_r, tab_top - TAB_T - 1, CUBE)
    scr_add.append(cradle)
    scr_cut.append(cyl_z(2 * pocket_r, tab_top, CUBE + 1))
    for x0, y0 in STANDOFFS:
        a = math.radians(BOARD_ROT)
        x, y = x0 * math.cos(a) - y0 * math.sin(a), x0 * math.sin(a) + y0 * math.cos(a)
        r = math.hypot(x, y)
        # tab: a bar from the cradle wall to the standoff, ending in a round pad
        bar = box(r, pocket_r + 0.5, -TAB_D / 2, TAB_D / 2, tab_top - TAB_T, tab_top)
        pad = cyl_z(TAB_D, tab_top - TAB_T, tab_top, r, 0)
        tab = rot_z(bar + pad, math.degrees(math.atan2(y, x)))
        scr_add.append(tab)
        scr_cut.append(cyl_z(SCREW_HOLE, tab_top - TAB_T - 1, tab_top + EPS, x, y))

    # USB-C of the board: a straight channel from the receptacle up through the top face
    scr_cut.append(box(-USB_W / 2, USB_W / 2, PCB_D / 2 - 3, HALF + 1, CUBE - USB_DEPTH[1], CUBE - USB_DEPTH[0]))
    # PWR / BOOT: radial pin slots, out through the bottom face
    pin_cuts = []
    for ang in SWITCH_ANGLES:
        sl = box(PCB_D / 2 - 1.5, 80, -PIN_W / 2, PIN_W / 2, CUBE - SWITCH_DEPTH[1], CUBE - SWITCH_DEPTH[0])
        pin_cuts.append(rot_z(sl, ang + BOARD_ROT))
    scr_cut += pin_cuts

    def to_front(m):
        return m.translate([0, 0, -HALF]).rotate([90, 0, 0]).translate([0, 0, HALF])
    parts["A"]["add"] += [to_front(m) for m in scr_add]
    parts["A"]["cut"] += [to_front(m) for m in scr_cut]
    parts["B"]["cut"] += [to_front(m) for m in pin_cuts]

    # --- TS12 buttons in the top face (part A)
    # v1 print: the switch could not slide into its channel (0.15 play, 0.1 under the nub, approach blocked)
    # and the 10 x 10 pad on a 10 mm hinge was too stiff. Now: the switch is pushed STRAIGHT IN from inside
    # the cube and two snap hooks catch the bottom edge of its body (the 5.0 height is the only dimension
    # we rely on); the pad hangs on a narrow 1.0 mm arm.
    top_in = CUBE - WALL
    for bx, by in BUTTONS:
        h = PAD / 2
        # flexure: pad + arm towards the back (+y), U-cut all round except the far end of the arm
        u = (box(bx - h - PAD_GAP, bx + h + PAD_GAP, by - h - PAD_GAP, by + h, top_in - 1, CUBE + 1)
             + box(bx - ARM_W / 2 - PAD_GAP, bx + ARM_W / 2 + PAD_GAP, by + h - EPS, by + h + ARM_L, top_in - 1, CUBE + 1))
        u = u - box(bx - h, bx + h, by - h, by + h + EPS, top_in - 2, CUBE + 2) \
              - box(bx - ARM_W / 2, bx + ARM_W / 2, by + h - 1, by + h + ARM_L + 1, top_in - 2, CUBE + 2)
        parts["A"]["cut"].append(u)
        # thin the pad and the arm from inside
        parts["A"]["cut"].append(box(bx - h, bx + h, by - h, by + h, top_in - 1, CUBE - PAD_T))
        parts["A"]["cut"].append(box(bx - ARM_W / 2, bx + ARM_W / 2, by + h - EPS, by + h + ARM_L, top_in - 1, CUBE - PAD_T))
        pad_under = CUBE - PAD_T
        nub_bot = pad_under - NUB_L
        parts["A"]["after"].append(cyl_z(NUB_D, nub_bot, pad_under + EPS, bx, by))
        sw_bot = nub_bot - NUB_GAP - SW_H                   # switch body bottom; actuator top NUB_GAP under the nub
        c0 = SW / 2 + SW_PLAY
        for sx in (-1, 1):
            # hook arm hanging from the top plate on the left and right of the switch
            xa, xb = sorted((bx + sx * c0, bx + sx * (c0 + HOOK_T)))
            parts["A"]["add"].append(box(xa, xb, by - HOOK_W / 2, by + HOOK_W / 2, sw_bot - HOOK_LIP_H, top_in + EPS))
            # lip under the switch body, with a lead-in on the bottom so it snaps over the body edge
            xi, xo = bx + sx * (c0 - HOOK_LIP), bx + sx * (c0 + EPS)
            lip = Manifold.hull_points([(xo, y, z) for y in (by - HOOK_W / 2, by + HOOK_W / 2)
                                        for z in (sw_bot - HOOK_LIP_H, sw_bot)]
                                       + [(xi, y, sw_bot) for y in (by - HOOK_W / 2, by + HOOK_W / 2)]
                                       + [(xi, y, sw_bot - 0.01) for y in (by - HOOK_W / 2, by + HOOK_W / 2)])
            parts["A"]["add"].append(lip)

    # --- battery tray on the floor of B: four corner guides, a strap slot each side
    def sbox(x0, x1, y0, y1, z0, z1):
        return box(min(x0, x1), max(x0, x1), min(y0, y1), max(y0, y1), z0, z1)
    for sx in (-1, 1):
        for sy in (-1, 1):
            ox, oy = sx * (BAT_L / 2 + 0.5), sy * (BAT_W / 2 + 0.5)       # inner corner of the guide
            z0, z1 = WALL - EPS, WALL + BAT_T - 1.0
            parts["B"]["add"].append(sbox(ox - sx * 10, ox + sx * 1.6, oy, oy + sy * 1.6, z0, z1)
                                     + sbox(ox, ox + sx * 1.6, oy - sy * 10, oy + sy * 1.6, z0, z1))

    # --- USB-C panel socket low in the back wall: round, pressed in from outside
    hole = Manifold.cylinder(10, SOCK_D / 2, SOCK_D / 2, 64).rotate([-90, 0, 0]).translate([SOCK_X, INNER - 2, SOCK_Z])
    parts["B"]["cut"].append(hole)
    # room for the body inside (it notches the back light chamber's side wall; harmless, inside the cube)
    body = (Manifold.cylinder(SOCK_LEN, SOCK_BODY_D / 2 + 1.0, SOCK_BODY_D / 2 + 1.0, 64).rotate([-90, 0, 0])
            .translate([SOCK_X, INNER - SOCK_LEN, SOCK_Z]))
    parts["B"]["cut"].append(body ^ box(-HALF, HALF, -HALF, INNER, WALL + 0.5, CUBE))

    # --- joint: bosses on A, screws from the bottom; pins from B into A's top plate
    for x, y in JOIN_SCREWS:
        boss_z = WALL + JOIN_PAD + 0.2
        parts["A"]["add"].append(cyl_z(8.0, boss_z, 14.0, x, y))
        # ribs to the A walls nearby (front y=-INNER, left x=-INNER) so the boss is not an island
        if y - 4 < -INNER + 6:
            parts["A"]["add"].append(box(x - 2, x + 2, -INNER - EPS, y, boss_z, 14.0))
        if x - 4 < -INNER + 6:
            parts["A"]["add"].append(box(-INNER - EPS, x, y - 2, y + 2, boss_z, 14.0))
        parts["A"]["cut"].append(cyl_z(INSERT_D, boss_z - 1, boss_z + INSERT_L + 1.5, x, y))   # insert + room for melt
        parts["A"]["cut"].append(cyl_z(3.2, boss_z, 13.0, x, y))                            # screw run-out
        # B: thickened floor pad, clearance hole, recess for an M3 button head (5.7 x 1.65)
        if JOIN_PAD > 0:
            parts["B"]["add"].append(cyl_z(9.0, WALL - EPS, WALL + JOIN_PAD, x, y) ^ box(-INNER + 0.2, INNER - 0.2, -INNER + 0.2, INNER - 0.2, 0, CUBE))
        parts["B"]["cut"].append(cyl_z(3.4, -1, WALL + JOIN_PAD + 1, x, y))
        parts["B"]["cut"].append(cyl_z(6.2, -1, 1.8 if JOIN_PAD > 0 else 1.2, x, y))   # head recess
        parts["B"]["cut"].append(cyl_z(9.6 if JOIN_PAD > 0 else 9.0, WALL + JOIN_PAD + 0.01, 15.0, x, y))   # room for A's boss
    for x, y in PINS:
        parts["B"]["add"].append(cyl_z(3.0, CUBE - WALL - 6, CUBE - WALL + 2.0, x, y))
        parts["B"]["add"].append(cyl_z(7.0, CUBE - WALL - 6, CUBE - WALL - 0.2, x, y) ^
                                 box(-INNER, INNER, -INNER, INNER, 0, CUBE))
        if x + 3.5 < INNER and y + 3.5 < INNER:     # corner pin: ribs to B's back and right walls
            parts["B"]["add"].append(box(x - 1.5, x + 1.5, y, INNER + EPS, CUBE - WALL - 6, CUBE - WALL - 0.2))
            parts["B"]["add"].append(box(x, INNER + EPS, y - 1.5, y + 1.5, CUBE - WALL - 6, CUBE - WALL - 0.2))
        parts["A"]["cut"].append(cyl_z(3.4, CUBE - WALL - 1, CUBE - WALL + 2.4, x, y))

    # --- push-in cable clips (2 mm wires and a 3.8 mm USB-C cable)
    def wall_clip(piece, x, y, z, normal_deg, r_in):
        c, r_out = clip_c(0, 0, 0, "z", r_in)
        c = c.rotate([0, 0, 180]).translate([r_out - 0.6, 0, 0])  # opening faces away from the wall, 0.6 sunk into it
        c = rot_z(c, normal_deg).translate([x, y, z])
        parts[piece]["add"].append(c)

    # A: along the front-left vertical inner corner and under the top plate
    wall_clip("A", -INNER, -INNER + 8, 26, 0, 1.1)
    wall_clip("A", -INNER, -INNER + 8, 50, 0, 1.1)
    wall_clip("A", -INNER + 8, -INNER, 38, 90, 1.1)
    # B: along the back-bottom edge for the USB-C extension and the battery lead
    for x in (-24, 24):
        parts["B"]["add"].append(rot_z(clip_c(0, 0, 0, "z", 2.0)[0], 0).rotate([90, 0, 0])
                                 .translate([x, INNER, WALL + 2.0 + 1.4]))
    wall_clip("B", INNER, INNER - 8, 26, 180, 1.1)

    out = {}
    for p, d in parts.items():
        solid = Manifold.batch_boolean(d["add"], ex.m3.OpType.Add)
        solid = solid - Manifold.batch_boolean(d["cut"], ex.m3.OpType.Add)
        solid = solid + Manifold.batch_boolean(d["after"], ex.m3.OpType.Add)
        clear = Manifold.batch_boolean(d["clear"], ex.m3.OpType.Add) - solid
        out[p] = (solid, clear)
    return out


def render_scene(meshes, size, elev, azim):
    """meshes: list of (trimesh, colour). Shared normalisation so pieces keep their relative position."""
    allv = np.vstack([m.vertices for m, _ in meshes])
    lo, hi = allv.min(0), allv.max(0)
    img = np.ones((size, size, 3)) * 0.97
    zb = np.full((size, size), -np.inf)
    for tm, col in meshes:
        v = (tm.vertices - (lo + hi) / 2) / (hi - lo).max()
        rgb = np.array([int(col[i:i + 2], 16) / 255 for i in (1, 3, 5)])
        az, el = math.radians(azim), math.radians(elev)
        rz = np.array([[math.cos(az), -math.sin(az), 0], [math.sin(az), math.cos(az), 0], [0, 0, 1]])
        rx = np.array([[1, 0, 0], [0, math.cos(el), -math.sin(el)], [0, math.sin(el), math.cos(el)]])
        v = v @ rz.T @ rx.T
        tri = v[tm.faces]
        n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
        n /= np.linalg.norm(n, axis=1)[:, None] + 1e-12
        light = np.array([0.3, 0.5, 0.8]) / np.linalg.norm([0.3, 0.5, 0.8])
        shade = 0.45 + 0.55 * np.clip(n @ light, 0, 1)
        sx = (tri[:, :, 0] * 0.62 + 0.5) * (size - 1)
        sy = (0.5 - tri[:, :, 1] * 0.62) * (size - 1)
        sz = tri[:, :, 2]
        for i in range(len(tri)):
            x, y, z = sx[i], sy[i], sz[i]
            x0, x1 = int(max(0, np.floor(x.min()))), int(min(size - 1, np.ceil(x.max())))
            y0, y1 = int(max(0, np.floor(y.min()))), int(min(size - 1, np.ceil(y.max())))
            if x1 < x0 or y1 < y0:
                continue
            gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
            d = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0])
            if abs(d) < 1e-9:
                continue
            l1 = ((x[1] - gx) * (y[2] - gy) - (x[2] - gx) * (y[1] - gy)) / d
            l2 = ((x[2] - gx) * (y[0] - gy) - (x[0] - gx) * (y[2] - gy)) / d
            l3 = 1 - l1 - l2
            inside = (l1 >= -1e-6) & (l2 >= -1e-6) & (l3 >= -1e-6)
            if not inside.any():
                continue
            depth = l1 * z[0] + l2 * z[1] + l3 * z[2]
            sub = zb[y0:y1 + 1, x0:x1 + 1]
            upd = inside & (depth > sub)
            sub[upd] = depth[upd]
            img[y0:y1 + 1, x0:x1 + 1][upd] = rgb * shade[i]
    return (img * 255).astype(np.uint8)


def main():
    from PIL import Image
    out = build()
    tm = {}
    for p, (s, c) in out.items():
        tm[p] = ex.to_trimesh(s)
        tm[p + "c"] = ex.to_trimesh(c)
        print(p, "vol", round(s.volume()), "logo", round(c.volume()))
        # one object per half in Bambu Studio: load the two files together as parts, same origin
        ex.write_ascii_stl(os.path.join(OUT, f"half-{p}-body.stl"), tm[p], f"half_{p}_body")
        ex.write_ascii_stl(os.path.join(OUT, f"half-{p}-logo-clear.stl"), tm[p + "c"], f"half_{p}_logo")
    navy = "#1f3a8a"
    inter = (out["A"][0] ^ out["B"][0]).volume()
    print("A∩B volume", round(inter, 1), "status", out["A"][0].status(), out["B"][0].status(), "genus", out["A"][0].genus(), out["B"][0].genus())

    def moved(t, dx, dy, dz):
        c = t.copy()
        c.apply_translation([dx, dy, dz])
        return c

    deco = {q: [(tm[q + "c"], "#cfe0ff")] for q in "AB"}     # the clear logo parts, as printed

    board_m = cyl_z(GLASS_D, CUBE - 2.05, CUBE - 0.05) + cyl_z(PCB_D, CUBE - 6.9, CUBE - 2.05)
    board = ex.to_trimesh(board_m.translate([0, 0, -HALF]).rotate([90, 0, 0]).translate([0, 0, HALF]))
    deco["A"].append((board, "#0b0f1a"))
    bat = ex.to_trimesh(box(-BAT_L / 2, BAT_L / 2, -BAT_W / 2, BAT_W / 2, WALL, WALL + BAT_T))
    deco["B"].append((bat, "#9aa3b5"))

    def shift(lst, dx, dy, dz):
        return [(moved(t, dx, dy, dz), c) for t, c in lst]

    S = 520
    # 1) assembled, from the front-left (screen on top, logos on front and left)
    a = render_scene([(tm["A"], navy), (tm["B"], navy)] + deco["A"] + deco["B"], S, -62, -35)
    # 2) exploded: A lifted and pulled to the front-left
    e = render_scene([(moved(tm["A"], -40, -40, 55), "#2547a8"),
                      (tm["B"], navy)] + shift(deco["A"], -40, -40, 55) + deco["B"], S, -60, -35)
    # 3) back view: USB-C socket low in the back wall
    b = render_scene([(tm["A"], navy), (tm["B"], navy)] + deco["A"] + deco["B"], S, -70, 145)
    # 4) inside of A from below (screen pocket, screw holes, clips) and inside of B from above
    flip = np.array([[1, 0, 0, 0], [0, -1, 0, 0], [0, 0, -1, CUBE], [0, 0, 0, 1]])
    ia = render_scene([(tm[k].copy().apply_transform(flip), col) for k, col in
                       (("A", "#2547a8"), ("Ac", "#cfe0ff"))], S, -50, 145)
    ib = render_scene([(tm["B"], navy), (tm["Bc"], "#cfe0ff")], S, -45, -35)
    sheet = Image.new("RGB", (S * 3, S * 2), (247, 247, 247))
    for i, im in enumerate([a, e, b, ia, ib]):
        sheet.paste(Image.fromarray(im), ((i % 3) * S, (i // 3) * S))
    sheet.save(os.path.join(OUT, "split-concept.png"))
    print("saved")


if __name__ == "__main__":
    main()
