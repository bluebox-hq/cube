#!/usr/bin/env python3
"""Bluebox Cube enclosure — STL exporter.

Builds the same solids as `cube.scad` with manifold3d (CSG) and shapely (2D
offsets), writes STL files to `hardware/stl/` and PNG previews to
`hardware/preview/`. Every dimension lives in the PARAMETERS block below and
mirrors the variables at the top of `cube.scad`; keep the two in sync.

    pip install --break-system-packages manifold3d trimesh shapely numpy pillow
    python3 hardware/export.py            # STLs + stats (+ previews if Pillow is present)
    python3 hardware/export.py --no-preview

Coordinate frame (cube): origin at the centre of the bottom face, Z up, the
cube spans X,Y in [-45, 45] and Z in [0, 90]. Face angles: right = 0 deg (+X),
back = 90 deg (+Y), left = 180 deg (-X), front = 270 deg (-Y).
"""
from __future__ import annotations

import argparse
import math
import os
import sys
from dataclasses import dataclass

import numpy as np
import shapely
import shapely.affinity
from shapely.geometry import MultiPolygon, Polygon
from shapely.geometry.polygon import orient

import manifold3d as m3
from manifold3d import CrossSection, Manifold

HERE = os.path.dirname(os.path.abspath(__file__))
STL_DIR = os.path.join(HERE, "stl")
PREVIEW_DIR = os.path.join(HERE, "preview")

# ---------------------------------------------------------------------------
# PARAMETERS (mm) — mirror of the variable block in cube.scad
# ---------------------------------------------------------------------------
CUBE = 90.0            # outer edge of the cube
WALL = 2.4             # side wall thickness (6 perimeters at 0.42 mm)
TOP_T = 2.4            # top plate thickness
EPS = 0.01             # overlap used to avoid coincident faces in booleans

# -- Waveshare ESP32-S3-Touch-AMOLED-1.75 (VERIFY on the real board, see README)
BOARD_D = 49.0         # PCB diameter
BOARD_CLEAR = 0.3      # radial clearance of the board pocket
BOARD_T = 10.4         # glass top to the lowest component on the back (incl. header socket)
GLASS_D = 47.0         # cover glass diameter (the part that passes through the top plate)
GLASS_CLEAR = 0.2      # radial clearance of the screen opening
GLASS_LIP = 2.4        # glass top above the PCB shoulder that is caught under the top plate
USB_ANGLE = 45.0       # where the USB-C points (deg, cube frame) — a corner column
BOOT_ANGLE = 17.0      # where the BOOT button sits (deg) — next to USB-C on the Waveshare board
USB_AXIS_BELOW_TOP = 4.5   # USB-C receptacle axis below the glass top
USB_PLUG_H = 6.5       # overmould height of the USB-C cable plug used for flashing
USB_PLUG_W = 12.0      # overmould width of that plug
TOP_MIN_T = 1.0        # minimum top plate thickness left above the USB plug pocket
BOOT_BELOW_TOP = 4.5   # BOOT button centre below the glass top
BOOT_PIN_D = 2.2       # pin guide bore

# -- board retention: snap fingers hanging from the top plate
FINGER_ANGLES = (135.0, 225.0, 315.0)
FINGER_W = 6.0
FINGER_T = 1.2
FINGER_HOOK = 0.7
FINGER_HOOK_H = 2.0
FINGER_CLEAR = 0.2     # between hook top and board underside

# -- logo windows
LOGO_H = 56.0          # logo height on the face (viewBox 840 units)
LOGO_Z = 47.0          # logo centre height on the face
INLAY_T = 1.6          # inlay thickness (translucent, thinner = brighter)
INLAY_CLEAR = 0.2      # clearance of the inlay plate in the window (0 for a one-pass AMS print)
INLAY_LIP = 0.6        # inner lip the inlay rests on (width)

# -- light chambers
CH_DEPTH = 13.5        # inner wall surface to LED face
CH_W = 50.0            # chamber width (logo is 49.3 wide)
CH_MARGIN_Z = 1.5      # chamber above/below the logo
CH_SKIN = 0.8          # white lining (second AMS slot in the body print)
CH_WALL = 1.2          # navy wall around the lining
RING_OD = 32.0
RING_ID = 20.0
RING_T = 2.0
RING_POCKET_CLEAR = 0.6
RING_POCKET_D = 2.2
RING_BACK_T = 1.2      # navy behind the ring pocket
WIRE_HOLE_D = 16.0

# -- lid
LID_T = 4.0
LID_CLEAR = 0.15       # per side
LID_CORNER_R = 1.0
LEDGE_W = 2.0
LEDGE_H = 2.0
LEDGE_CHAMFER = 2.0
MAG_D = 6.0
MAG_T = 3.0
MAG_CLEAR = 0.3
MAG_PITCH = 68.0       # magnets at (+-34, +-34)
BOSS_D = 9.0
SCREW_HOLE = 3.3       # M3 clearance
CSK_D = 6.6            # countersunk M3 head (DIN 7991: 6.0) + clearance
WASHER_ID = 10.5       # DIN 125 M10
WASHER_OD = 20.0
WASHER_T = 2.0
WASHER_GROOVE = 1.2    # groove depth; the washer stands WASHER_T - WASHER_GROOVE proud
GROOVE_CLEAR = 0.3
GND_WIRE_HOLE = 1.6
GND_WIRE_R = 7.7       # radius of the GND wire hole (inside the washer annulus)
FOOT_D = 8.0           # self-adhesive bumper
FOOT_RECESS = 0.4
FOOT_R = 36.0          # feet on a diamond at (+-36,0),(0,+-36)
GRIP_W = 20.0          # fingernail recess on the lid underside
GRIP_D = 5.0
GRIP_DEPTH = 1.5

# -- battery deck on the lid (Akyga pouch cell, VERIFY)
BAT_L = 68.0
BAT_W = 55.0
BAT_T = 6.0
BAT_CLEAR = 0.5        # per side
NUT_SPACE = 3.4        # under the deck: M3 nut 2.4 + ring terminal 0.8 + play
DECK_T = 1.0
DECK_WALL = 1.2
RAIL_H = 4.0
RIB_Y = 11.0           # bridging ribs under the deck at y = +-RIB_Y

# -- dock
DOCK_W = 105.0
DOCK_H = 18.0
DOCK_R = 8.0
DOCK_RECESS = 1.5
DOCK_RECESS_CLEAR = 0.3
DOCK_FLOOR_T = 2.5
DOCK_SIDE_WALL = 3.0
DOCK_BASE_T = 1.6
DOCK_BASE_CLEAR = 0.2
POGO_D = 1.1           # press-fit hole for a P75 pogo pin (1.02 mm barrel)
GND_POGO_CIRCLE_D = 15.0   # three GND needles on this circle (centre of the washer annulus)
VENT_D = 5.0
VENT_PITCH = 25.0
USBC_PCB_W = 13.0      # 2-pin USB-C breakout (VERIFY)
USBC_PCB_L = 18.0
USBC_PCB_T = 1.6
USBC_PORT_W = 9.5
USBC_PORT_H = 4.0

# -- logo geometry: the SVG paths from docs/design (gen/logo.py), viewBox "170 120 740 840"
LOGO_VB = (170.0, 120.0, 740.0, 840.0)
QB_SEGMENTS = 8

FACES = {"right": 0.0, "back": 90.0, "left": 180.0, "front": 270.0}
FACET_COLOURS = {"stem": "#0052FF", "bottom": "#0033C8", "top": "#73A8FF", "right": "#2E7BFF"}

# ---------------------------------------------------------------------------
# derived values
# ---------------------------------------------------------------------------
HALF = CUBE / 2
INNER = HALF - WALL                 # inner wall surface, 42.6
TOP_UNDER = CUBE - TOP_T            # top plate underside, 87.6
BOARD_BOTTOM = CUBE - BOARD_T       # 79.6
HOOK_TOP = BOARD_BOTTOM - FINGER_CLEAR
LOGO_S = LOGO_H / LOGO_VB[3]        # mm per viewBox unit
X_LIP = INNER + (WALL - INLAY_T)    # 41.0, inlay inner face
X_LED = INNER - CH_DEPTH            # 26.7, LED face
CH_HALF = CH_W / 2
CH_Z0 = LOGO_Z - LOGO_H / 2 - CH_MARGIN_Z
CH_Z1 = LOGO_Z + LOGO_H / 2 + CH_MARGIN_Z
X_PLATE_IN = X_LED - RING_POCKET_D - RING_BACK_T     # 23.3
LID_W = CUBE - 2 * WALL - 2 * LID_CLEAR
MAG_P = MAG_PITCH / 2
DECK_Z0 = LID_T + NUT_SPACE          # 7.4 deck underside
BAY_L = BAT_L + 2 * BAT_CLEAR
BAY_W = BAT_W + 2 * BAT_CLEAR
DECK_L = BAY_L + 2 * DECK_WALL
DECK_W = BAY_W + 2 * DECK_WALL
BOOT_Z = CUBE - BOOT_BELOW_TOP
USB_POCKET_TOP = min(CUBE - TOP_MIN_T, CUBE - (USB_AXIS_BELOW_TOP - USB_PLUG_H / 2) + 0.2)
DOCK_RECESS_W = CUBE + 2 * DOCK_RECESS_CLEAR
DOCK_FLOOR_Z = DOCK_H - DOCK_RECESS                  # 16.5
DOCK_CAV_TOP = DOCK_FLOOR_Z - DOCK_FLOOR_T           # 14.0
DOCK_CAV_W = DOCK_W - 2 * DOCK_SIDE_WALL             # 99


# ---------------------------------------------------------------------------
# small helpers
# ---------------------------------------------------------------------------
def box(x0, x1, y0, y1, z0, z1) -> Manifold:
    return Manifold.cube([x1 - x0, y1 - y0, z1 - z0]).translate([x0, y0, z0])


def cyl_z(d, z0, z1, x=0.0, y=0.0, seg=96) -> Manifold:
    return Manifold.cylinder(z1 - z0, d / 2, d / 2, seg).translate([x, y, z0])


def cyl_x(d, x0, x1, y=0.0, z=0.0, seg=96) -> Manifold:
    """Cylinder along +X from x0 to x1."""
    return Manifold.cylinder(x1 - x0, d / 2, d / 2, seg).rotate([0, 90, 0]).translate([x0, y, z])


def rounded_square(w, r, seg=32) -> CrossSection:
    if r <= 0:
        return CrossSection.square([w, w], True)
    core = CrossSection.square([w - 2 * r, w - 2 * r], True)
    return core.offset(r, m3.JoinType.Round, 2.0, seg)


def to_cs(geom) -> CrossSection:
    """shapely (Multi)Polygon -> manifold CrossSection, CCW shells / CW holes."""
    polys = []
    if geom.is_empty:
        return CrossSection()
    parts = list(geom.geoms) if isinstance(geom, MultiPolygon) else [geom]
    for p in parts:
        p = orient(p, 1.0)
        polys.append(np.asarray(p.exterior.coords[:-1], dtype=float))
        for ring in p.interiors:
            polys.append(np.asarray(ring.coords[:-1], dtype=float))
    return CrossSection(polys, m3.FillRule.Positive)


def extrude_pq_to_x(geom, x0, x1) -> Manifold:
    """Extrude a (p, q) = (y, z) polygon along X from x0 to x1."""
    solid = to_cs(geom).extrude(x1 - x0)
    # (p, q, w) -> (w, p, q): cyclic permutation, a proper rotation
    solid = solid.transform(np.array([[0, 0, 1, x0], [1, 0, 0, 0], [0, 1, 0, 0]], dtype=float))
    return solid


def extrude_rz(points, width) -> Manifold:
    """Extrude an (r, z) profile across +-width/2 in Y (rotate about X)."""
    return CrossSection([np.asarray(points, dtype=float)]).extrude(width).translate([0, 0, -width / 2]).rotate([90, 0, 0])


def rot_z(solid: Manifold, deg: float) -> Manifold:
    return solid.rotate([0, 0, deg])


def polar(r, deg):
    a = math.radians(deg)
    return r * math.cos(a), r * math.sin(a)


# ---------------------------------------------------------------------------
# logo (2D, in face coordinates: p = horizontal on the face, q = cube Z)
# ---------------------------------------------------------------------------
def qb(p0, p1, p2, n=QB_SEGMENTS):
    """Quadratic Bezier flattened to n segments, returns the n points after p0."""
    out = []
    for i in range(1, n + 1):
        t = i / n
        out.append(((1 - t) ** 2 * p0[0] + 2 * (1 - t) * t * p1[0] + t * t * p2[0],
                    (1 - t) ** 2 * p0[1] + 2 * (1 - t) * t * p1[1] + t * t * p2[1]))
    return out


# the four facets, exactly the SVG path commands of docs/design (gen/logo.py)
STEM = [(262, 272), (439, 162), (439, 652), (266, 755)] + qb((266, 755), (262, 748), (262, 735))
BOTTOM = ([(439, 652), (640, 737), (640, 860)] + qb((640, 860), (640, 905), (605, 912))
    + [(287, 778)] + qb((287, 778), (271, 770), (266, 755)))
TOP = ([(440, 453), (615, 341), (790, 410)] + qb((790, 410), (808, 418), (815, 435))
    + [(640, 542)] + qb((640, 542), (636, 530), (610, 520)))
RIGHT = ([(640, 542), (815, 435)] + qb((815, 435), (818, 442), (818, 452))
    + [(818, 745)] + qb((818, 745), (816, 782), (795, 797))
    + [(630, 907)] + qb((630, 907), (640, 890), (640, 860)))
# the counter of the "b": enclosed by the four facets, stays body colour
COUNTER = [(439, 453), (440, 453), (610, 520), (640, 542), (640, 737), (439, 652)]
FACETS = {"stem": STEM, "bottom": BOTTOM, "top": TOP, "right": RIGHT}


def logo_poly(points) -> Polygon:
    cx = LOGO_VB[0] + LOGO_VB[2] / 2
    cy = LOGO_VB[1] + LOGO_VB[3] / 2
    pts = [((u - cx) * LOGO_S, LOGO_Z - (v - cy) * LOGO_S) for u, v in points]
    return orient(Polygon(pts), 1.0)


def offset2d(geom, d):
    if d == 0:
        return geom
    return geom.buffer(d, join_style="mitre", mitre_limit=5.0)


LOGO_FACETS = {k: logo_poly(v) for k, v in FACETS.items()}
LOGO_COUNTER = logo_poly(COUNTER)
LOGO_FILLED = shapely.unary_union(list(LOGO_FACETS.values()) + [LOGO_COUNTER]).buffer(0)


# ---------------------------------------------------------------------------
# body
# ---------------------------------------------------------------------------
def chamber_parts():
    """Returns (navy_block, navy_cut, white_skin, air) for the +X face."""
    x_skin_in = X_LED - CH_SKIN
    z0, z1 = CH_Z0, CH_Z1
    block = box(X_PLATE_IN, INNER + EPS, -(CH_HALF + CH_SKIN + CH_WALL), CH_HALF + CH_SKIN + CH_WALL,
                z0 - CH_SKIN - CH_WALL, z1 + CH_SKIN + CH_WALL)
    skin_outer = box(x_skin_in, INNER + EPS, -(CH_HALF + CH_SKIN), CH_HALF + CH_SKIN, z0 - CH_SKIN, z1 + CH_SKIN)
    air = box(X_LED, INNER + EPS, -CH_HALF, CH_HALF, z0, z1)
    pocket = cyl_x(RING_OD + RING_POCKET_CLEAR, X_LED - RING_POCKET_D, X_LED + EPS, 0, LOGO_Z)
    wire = cyl_x(WIRE_HOLE_D, X_PLATE_IN - 1, X_LED, 0, LOGO_Z)
    # keep each skin inside its own 45-degree wedge so adjacent linings never overlap
    wedge = CrossSection([np.array([[0, 0], [200, -200], [200, 200]], dtype=float)]).extrude(CUBE + 2).translate([0, 0, -1])
    skin = ((skin_outer - air - pocket - wire) ^ wedge)
    return block, skin_outer + pocket + wire, skin, air


def window_cuts():
    """Lip cut and window cut through the +X wall."""
    lip = extrude_pq_to_x(offset2d(LOGO_FILLED, -INLAY_LIP), INNER - EPS, X_LIP + EPS)
    win = extrude_pq_to_x(offset2d(LOGO_FILLED, INLAY_CLEAR), X_LIP, HALF + 1)
    return lip + win


def finger(angle) -> Manifold:
    r_in = BOARD_D / 2 + BOARD_CLEAR + 0.1      # 0.1 outside the pocket cylinder: no coincident faces
    r_out = r_in + FINGER_T
    hook_r = r_in - FINGER_HOOK
    z_bot = HOOK_TOP - FINGER_HOOK_H
    prof = [(r_out, TOP_UNDER + EPS), (r_in, TOP_UNDER + EPS), (r_in, HOOK_TOP), (hook_r, HOOK_TOP),
            (hook_r, z_bot + FINGER_HOOK), (r_in, z_bot), (r_out, z_bot)]
    return rot_z(extrude_rz(prof, FINGER_W), angle)


def boot_guide() -> tuple[Manifold, Manifold]:
    r0 = BOARD_D / 2 + BOARD_CLEAR + 1.5
    r1 = r0 + 6.0
    block = box(r0, r1, -3.0, 3.0, BOOT_Z - 3.0, TOP_UNDER + EPS)
    bore = cyl_x(BOOT_PIN_D, r0 - 1, r1 + 1, 0, BOOT_Z)
    return rot_z(block, BOOT_ANGLE), rot_z(bore, BOOT_ANGLE)


def usb_pocket() -> Manifold:
    p = box(BOARD_D / 2, CUBE, -(USB_PLUG_W / 2 + 0.5), USB_PLUG_W / 2 + 0.5, TOP_UNDER - EPS, USB_POCKET_TOP)
    inside = box(-INNER, INNER, -INNER, INNER, 0, CUBE)
    return rot_z(p, USB_ANGLE) ^ inside


def ledge() -> Manifold:
    """Frame the lid sits against, with a 45-degree chamfer above it (printable upside down)."""
    outer = CUBE - 2 * WALL + 2 * EPS
    inner = outer - 2 * LEDGE_W
    frame = CrossSection.square([outer, outer], True) - CrossSection.square([inner, inner], True)
    flat = frame.extrude(LEDGE_H).translate([0, 0, LID_T])
    cham_block = CrossSection.square([outer, outer], True).extrude(LEDGE_CHAMFER)
    cham_hole = CrossSection.square([inner, inner], True).extrude(LEDGE_CHAMFER, 0, 0.0, (outer / inner, outer / inner))
    return flat + (cham_block - cham_hole).translate([0, 0, LID_T + LEDGE_H])


def corner_boss(sx, sy) -> tuple[Manifold, Manifold]:
    cx, cy = sx * MAG_P, sy * MAG_P
    z0, z1 = LID_T, LID_T + MAG_T + 1.0
    cyl = cyl_z(BOSS_D, z0, z1, cx, cy)
    cone = Manifold.cylinder(BOSS_D / 2, BOSS_D / 2, 0.0, 96).translate([cx, cy, z1])
    rib = box(min(cx, sx * (INNER + EPS)), max(cx, sx * (INNER + EPS)),
              min(cy, sy * (INNER + EPS)), max(cy, sy * (INNER + EPS)), z0, z1)
    pocket = cyl_z(MAG_D + MAG_CLEAR, z0 - 1, z0 + MAG_T + 0.1, cx, cy)
    return cyl + cone + rib, pocket


def build_body():
    shell = box(-HALF, HALF, -HALF, HALF, 0, CUBE)
    interior = box(-INNER, INNER, -INNER, INNER, -1, TOP_UNDER)
    body = shell - interior

    adds, cuts, whites = [], [], []
    # chambers and windows, one per face
    blk, cut, skin, air = chamber_parts()
    wc = window_cuts()
    for name, ang in FACES.items():
        adds.append(rot_z(blk, ang))
        cuts.append(rot_z(cut, ang))
        cuts.append(rot_z(wc, ang))
        whites.append(rot_z(skin, ang))
    # lid ledge and magnet bosses
    adds.append(ledge())
    for sx in (-1, 1):
        for sy in (-1, 1):
            b, p = corner_boss(sx, sy)
            adds.append(b)
            cuts.append(p)
    # board cradle: bezel skirt, pocket, screen opening, fingers, boot guide, usb pocket
    skirt_z = min(CUBE - GLASS_LIP, TOP_UNDER)
    adds.append(cyl_z(BOARD_D + 2 * BOARD_CLEAR + 2.4, skirt_z, TOP_UNDER + EPS))
    cuts.append(cyl_z(BOARD_D + 2 * BOARD_CLEAR, BOARD_BOTTOM, CUBE - GLASS_LIP))
    cuts.append(cyl_z(GLASS_D + 2 * GLASS_CLEAR, TOP_UNDER - 1, CUBE + 1))
    for a in FINGER_ANGLES:
        adds.append(finger(a))
    g_block, g_bore = boot_guide()
    adds.append(g_block)
    cuts.append(g_bore)
    cuts.append(usb_pocket())

    body = Manifold.batch_boolean([body] + adds, m3.OpType.Add)
    body = body - Manifold.batch_boolean(cuts, m3.OpType.Add)
    white = Manifold.batch_boolean(whites, m3.OpType.Add)
    return body, white


def build_inlays_in_place():
    """{(face, facet): Manifold} in cube coordinates, plus counters per face."""
    inner_clear = offset2d(LOGO_FILLED, -INLAY_CLEAR)
    parts, counters = {}, {}
    for face, ang in FACES.items():
        for facet, poly in LOGO_FACETS.items():
            geom = poly.intersection(inner_clear)
            parts[(face, facet)] = rot_z(extrude_pq_to_x(geom, X_LIP, HALF), ang)
        counters[face] = rot_z(extrude_pq_to_x(offset2d(LOGO_COUNTER, -INLAY_CLEAR), X_LIP, HALF), ang)
    return parts, counters


def lay_flat(solid_on_right_face: Manifold) -> Manifold:
    """+X-face part -> flat on the bed, outer face down at z=0, logo upright in the top view."""
    s = solid_on_right_face.rotate([0, 90, 0]).translate([-LOGO_Z, 0, HALF])
    return s.rotate([0, 0, 90])


# ---------------------------------------------------------------------------
# lid
# ---------------------------------------------------------------------------
def build_lid():
    plate = rounded_square(LID_W, LID_CORNER_R).extrude(LID_T)
    cuts = []
    cuts.append(cyl_z(SCREW_HOLE, -1, LID_T + 1))
    csk_h = (CSK_D - SCREW_HOLE) / 2
    cuts.append(Manifold.cylinder(csk_h + EPS, CSK_D / 2, SCREW_HOLE / 2, 96).translate([0, 0, -EPS]))
    groove = (CrossSection.circle((WASHER_OD + GROOVE_CLEAR) / 2, 128)
              - CrossSection.circle((WASHER_ID - GROOVE_CLEAR) / 2, 128)).extrude(WASHER_GROOVE + 1).translate([0, 0, -1])
    cuts.append(groove)
    cuts.append(cyl_z(GND_WIRE_HOLE, -1, LID_T + 1, 0, GND_WIRE_R))
    for sx in (-1, 1):
        for sy in (-1, 1):
            cuts.append(cyl_z(MAG_D + MAG_CLEAR, LID_T - MAG_T - 0.1, LID_T + 1, sx * MAG_P, sy * MAG_P))
    for (fx, fy) in ((FOOT_R, 0), (-FOOT_R, 0), (0, FOOT_R), (0, -FOOT_R)):
        cuts.append(cyl_z(FOOT_D + 0.4, -1, FOOT_RECESS, fx, fy))
    cuts.append(box(-32, -32 + GRIP_W, -LID_W / 2 - 1, -LID_W / 2 + GRIP_D, -1, GRIP_DEPTH))

    adds = []
    hl, hw = DECK_L / 2, DECK_W / 2
    bl, bw = BAY_L / 2, BAY_W / 2
    # deck plate
    adds.append(box(-hl, hl, -hw, hw, DECK_Z0, DECK_Z0 + DECK_T))
    # legs: long sides full length, short sides only outside the central channel, ribs at +-RIB_Y
    for s in (-1, 1):
        adds.append(box(-hl, hl, s * bw if s > 0 else -hw, hw if s > 0 else -bw, LID_T - EPS, DECK_Z0 + EPS))
        adds.append(box(-hl, hl, s * RIB_Y - DECK_WALL / 2, s * RIB_Y + DECK_WALL / 2, LID_T - EPS, DECK_Z0 + EPS))
        for t in (-1, 1):
            y0, y1 = (RIB_Y, hw) if t > 0 else (-hw, -RIB_Y)
            adds.append(box(s * bl if s > 0 else -hl, hl if s > 0 else -bl, y0, y1, LID_T - EPS, DECK_Z0 + EPS))
    # rails on the deck: long sides full, short sides with a 20 mm lead gap in the middle
    zr0, zr1 = DECK_Z0 + DECK_T - EPS, DECK_Z0 + DECK_T + RAIL_H
    for s in (-1, 1):
        adds.append(box(-hl, hl, bw if s > 0 else -hw, hw if s > 0 else -bw, zr0, zr1))
        for t in (-1, 1):
            y0, y1 = (10.0, hw) if t > 0 else (-hw, -10.0)
            adds.append(box(bl if s > 0 else -hl, hl if s > 0 else -bl, y0, y1, zr0, zr1))
    lid = Manifold.batch_boolean([plate] + adds, m3.OpType.Add) - Manifold.batch_boolean(cuts, m3.OpType.Add)
    return lid


# ---------------------------------------------------------------------------
# dock
# ---------------------------------------------------------------------------
def build_dock():
    puck = rounded_square(DOCK_W, DOCK_R).extrude(DOCK_H)
    cuts, adds = [], []
    cuts.append(rounded_square(DOCK_RECESS_W, 2.0).extrude(DOCK_RECESS + 1).translate([0, 0, DOCK_FLOOR_Z]))
    cuts.append(rounded_square(DOCK_CAV_W, 5.0).extrude(DOCK_CAV_TOP + 1).translate([0, 0, -1]))
    # magnet bosses hanging from the floor into the cavity
    for sx in (-1, 1):
        for sy in (-1, 1):
            adds.append(cyl_z(BOSS_D, DOCK_FLOOR_Z - MAG_T - 1.0, DOCK_FLOOR_Z + EPS, sx * MAG_P, sy * MAG_P))
            cuts.append(cyl_z(MAG_D + MAG_CLEAR, DOCK_FLOOR_Z - MAG_T, DOCK_FLOOR_Z + 1, sx * MAG_P, sy * MAG_P))
    # pogo pins: centre (5 V) and three GND on a circle (any of the four cube orientations)
    cuts.append(cyl_z(POGO_D, DOCK_CAV_TOP - 1, DOCK_FLOOR_Z + 1, 0, 0, 32))
    for a in (90.0, 210.0, 330.0):
        px, py = polar(GND_POGO_CIRCLE_D / 2, a)
        cuts.append(cyl_z(POGO_D, DOCK_CAV_TOP - 1, DOCK_FLOOR_Z + 1, px, py, 32))
    # vent holes under the cube
    for (vx, vy) in ((1, 1), (1, -1), (-1, 1), (-1, -1), (1, 0), (-1, 0), (0, 1), (0, -1)):
        cuts.append(cyl_z(VENT_D, DOCK_CAV_TOP - 1, DOCK_FLOOR_Z + 1, vx * VENT_PITCH, vy * VENT_PITCH, 48))
    # USB-C breakout at the back wall (+Y): rails with grooves, slot for the receptacle
    y_in = DOCK_CAV_W / 2
    pcb_z0 = DOCK_BASE_T + 2.3
    rail_z1 = pcb_z0 + USBC_PCB_T + 0.2 + 2.0
    for s in (-1, 1):
        x0 = s * (USBC_PCB_W / 2 - 1.5)
        x1 = s * (USBC_PCB_W / 2 + 2.5)
        adds.append(box(min(x0, x1), max(x0, x1), y_in - USBC_PCB_L - 1.0, y_in + EPS, DOCK_BASE_T, rail_z1))
    cuts.append(box(-(USBC_PCB_W / 2 + 0.2), USBC_PCB_W / 2 + 0.2, y_in - USBC_PCB_L - 2.0, y_in + EPS,
                    pcb_z0, pcb_z0 + USBC_PCB_T + 0.2))
    port_zc = pcb_z0 + USBC_PCB_T + 0.2 + 1.6
    cuts.append(box(-USBC_PORT_W / 2, USBC_PORT_W / 2, y_in - 1, DOCK_W / 2 + 1,
                    port_zc - USBC_PORT_H / 2, port_zc + USBC_PORT_H / 2))
    dock = Manifold.batch_boolean([puck] + adds, m3.OpType.Add) - Manifold.batch_boolean(cuts, m3.OpType.Add)
    base = rounded_square(DOCK_CAV_W - 2 * DOCK_BASE_CLEAR, 5.0 - DOCK_BASE_CLEAR).extrude(DOCK_BASE_T)
    return dock, base


# ---------------------------------------------------------------------------
# export
# ---------------------------------------------------------------------------
@dataclass
class Stat:
    name: str
    watertight: bool
    volume: float
    bbox: tuple
    tris: int


def to_trimesh(solid: Manifold):
    """Manifold -> trimesh, with sub-micron duplicate vertices merged and the
    zero-area triangles that leaves removed, so the written STL re-loads watertight."""
    import trimesh
    mesh = solid.to_mesh()
    tm = trimesh.Trimesh(vertices=np.asarray(mesh.vert_properties)[:, :3], faces=np.asarray(mesh.tri_verts), process=False)
    tm.merge_vertices(digits_vertex=4)
    tm.update_faces(tm.area_faces > 1e-12)
    tm.remove_unreferenced_vertices()
    return tm


def write_ascii_stl(path: str, tm, solid_name: str):
    """ASCII STL (LF, 2-space indentation, final newline) so the repository's
    EditorConfig check accepts the files; slicers read it like any STL."""
    v = tm.vertices[tm.faces]
    n = tm.face_normals
    with open(path, "w", newline="\n") as f:
        f.write(f"solid {solid_name}\n")
        for tri, nn in zip(v, n):
            f.write(f"  facet normal {nn[0]:.6f} {nn[1]:.6f} {nn[2]:.6f}\n    outer loop\n")
            for p in tri:
                f.write(f"      vertex {p[0]:.4f} {p[1]:.4f} {p[2]:.4f}\n")
            f.write("    endloop\n  endfacet\n")
        f.write(f"endsolid {solid_name}\n")


def write_stl(name: str, solid: Manifold, stats: list[Stat]):
    if solid.status() != m3.Error.NoError:
        raise RuntimeError(f"{name}: manifold error {solid.status()}")
    tm = to_trimesh(solid)
    path = os.path.join(STL_DIR, name)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    write_ascii_stl(path, tm, os.path.splitext(os.path.basename(name))[0])
    import trimesh
    tm = trimesh.load(path)                     # judge the file on disk, not the in-memory mesh
    bb = tm.bounds
    stats.append(Stat(name, bool(tm.is_watertight), float(tm.volume),
                      (tuple(float(v) for v in np.round(bb[0], 2)), tuple(float(v) for v in np.round(bb[1], 2))), len(tm.faces)))
    return tm


def _rasterize(tm, colour, size, elev, azim, flip=False):
    """Tiny orthographic z-buffer renderer (numpy only) — matplotlib's 3D painter
    cannot depth-sort a closed shell correctly, so previews are drawn here."""
    rgb = np.array([int(colour[i:i + 2], 16) / 255 for i in (1, 3, 5)])
    v = tm.vertices.astype(float)
    if flip:
        v = v * np.array([1, -1, -1])      # 180 deg about X: look at the underside
    lo, hi = v.min(0), v.max(0)
    v = (v - (lo + hi) / 2) / (hi - lo).max()
    az, el = math.radians(azim), math.radians(elev)
    rz = np.array([[math.cos(az), -math.sin(az), 0], [math.sin(az), math.cos(az), 0], [0, 0, 1]])
    rx = np.array([[1, 0, 0], [0, math.cos(el), -math.sin(el)], [0, math.sin(el), math.cos(el)]])
    v = v @ rz.T @ rx.T                       # screen: x right, y up, z towards the viewer (+)
    tri = v[tm.faces]
    n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    n /= np.linalg.norm(n, axis=1)[:, None] + 1e-12
    light = np.array([0.3, 0.5, 0.8])
    light /= np.linalg.norm(light)
    shade = 0.45 + 0.55 * np.clip(n @ light, 0, 1)
    img = np.ones((size, size, 3)) * 0.97
    zbuf = np.full((size, size), -np.inf)
    sx = (tri[:, :, 0] * 0.9 + 0.5) * (size - 1)
    sy = (0.5 - tri[:, :, 1] * 0.9) * (size - 1)
    sz = tri[:, :, 2]
    order = np.argsort(sz.mean(1))
    for i in order:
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
        sub = zbuf[y0:y1 + 1, x0:x1 + 1]
        upd = inside & (depth > sub)
        sub[upd] = depth[upd]
        img[y0:y1 + 1, x0:x1 + 1][upd] = rgb * shade[i]
    return (img * 255).astype(np.uint8)


def preview(name: str, tm, colour="#1f3a8a"):
    try:
        from PIL import Image
    except Exception as exc:  # pragma: no cover
        print(f"  preview skipped ({exc})")
        return False
    os.makedirs(PREVIEW_DIR, exist_ok=True)
    size = 420
    views = [(28, -35, False), (28, -35, True)]      # outside view and the same part upside down
    tiles = [Image.fromarray(_rasterize(tm, colour, size, e, a, f)) for e, a, f in views]
    sheet = Image.new("RGB", (size * len(tiles), size), (247, 247, 247))
    for i, t in enumerate(tiles):
        sheet.paste(t, (i * size, 0))
    sheet.save(os.path.join(PREVIEW_DIR, os.path.splitext(name)[0] + ".png"))
    return True


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--no-preview", action="store_true")
    args = ap.parse_args(argv)
    os.makedirs(STL_DIR, exist_ok=True)
    stats: list[Stat] = []
    previews = {}

    print("body ...")
    body, white = build_body()
    previews["body.stl"] = (write_stl("body.stl", body, stats), "#3457c4")
    previews["body-chamber-white.stl"] = (write_stl("body-chamber-white.stl", white, stats), "#dddddd")
    write_stl("body-merged.stl", body + white, stats)

    print("inlays ...")
    parts, counters = build_inlays_in_place()
    for (face, facet), solid in parts.items():
        write_stl(os.path.join("in-place", f"inlay-{face}-{facet}.stl"), solid, stats)
    for face, solid in counters.items():
        write_stl(os.path.join("in-place", f"counter-{face}.stl"), solid, stats)
    for facet in FACETS:
        tm = write_stl(f"inlay-{facet}.stl", lay_flat(parts[("right", facet)]), stats)
        previews[f"inlay-{facet}.stl"] = (tm, FACET_COLOURS[facet])
    previews["counter.stl"] = (write_stl("counter.stl", lay_flat(counters["right"]), stats), "#3457c4")

    print("lid ...")
    previews["lid.stl"] = (write_stl("lid.stl", build_lid(), stats), "#3457c4")

    print("dock ...")
    dock, base = build_dock()
    previews["dock.stl"] = (write_stl("dock.stl", dock, stats), "#6b7280")
    previews["dock-base.stl"] = (write_stl("dock-base.stl", base, stats), "#6b7280")

    print()
    print(f"{'file':38} {'tight':5} {'volume mm3':>12}  {'triangles':>9}  bbox min -> max")
    for s in stats:
        print(f"{s.name:38} {str(s.watertight):5} {s.volume:12.1f}  {s.tris:9d}  {s.bbox[0]} -> {s.bbox[1]}")
    bad = [s.name for s in stats if not s.watertight]
    if bad:
        print("NOT watertight:", bad)

    if not args.no_preview:
        print("\npreviews ...")
        for name, (tm, col) in previews.items():
            ok = preview(name, tm, col)
            if not ok:
                break
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
