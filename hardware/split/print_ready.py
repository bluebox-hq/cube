"""Print-ready STLs: both halves already laid logo-face down and placed side by side on one A1 plate.
Drag all four files into Bambu Studio at once and answer "Yes" (single object with multiple parts):
nothing to rotate or align, only give the two logo parts filament 2."""
import os

import numpy as np

import concept as c
from make_3mf import place

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "print-ready")


def main():
    os.makedirs(OUT, exist_ok=True)
    out = c.build()
    for half, (body, logo) in out.items():
        f = place(half)
        for kind, solid in (("body", body), ("logo-clear", logo)):
            tm = c.ex.to_trimesh(solid)
            tm.vertices = f(np.asarray(tm.vertices))
            name = f"{half}-{kind}.stl"
            c.ex.write_ascii_stl(os.path.join(OUT, name), tm, name)
            print(name, tm.bounds.round(1).tolist())


if __name__ == "__main__":
    main()
