"""One Bambu Studio project file: both halves on one A1 plate, each half one object with two parts
(navy body, clear logo printed in place by the AMS). The light chambers are body colour: a third
filament on every chamber layer doubled the colour changes.

Orientation keeps the logos flat on the bed where possible: every layer that holds a logo costs a
filament change, so a logo lying flat costs about 12 layers, a standing one about 280."""
import os
import zipfile

import numpy as np

import concept as c

OUT = os.path.dirname(os.path.abspath(__file__))
PLATE = 256.0
FILAMENTS = {"body": 1, "logo": 2}


def place(half):
    """A on its left face (left logo flat), B on its right face (right logo flat; the back logo stands)."""
    sign = -1.0 if half == "A" else 1.0          # rotate about Y so that x = -45 (A) / +45 (B) lands on z = 0
    t = np.radians(-90.0 if half == "A" else 90.0)
    ry = np.array([[np.cos(t), 0, np.sin(t)], [0, 1, 0], [-np.sin(t), 0, np.cos(t)]])
    dx = PLATE / 2 + sign * 50
    return lambda v: (v - [0, 0, c.HALF]) @ ry.T + [dx, PLATE / 2, c.HALF]


def main():
    """PrusaSlicer-style project (Bambu Studio reads it): ONE mesh per half, the parts are triangle
    ranges of that mesh (volumes). Nothing can be re-centred per part, so the logo cannot drift out of
    its window the way separate component objects did."""
    out = c.build()
    objs, settings, build = [], [], []
    for oid, (half, (body, logo)) in enumerate(out.items(), start=1):
        f = place(half)
        verts, tris, vols = [], [], []
        for kind, solid in (("body", body), ("logo", logo)):
            tm = c.ex.to_trimesh(solid)
            base, first = len(verts), len(tris)
            verts += [tuple(v) for v in f(np.asarray(tm.vertices))]
            tris += [tuple(int(i) + base for i in t) for t in tm.faces]
            vols.append((kind, first, len(tris) - 1))
        vs = "".join(f'<vertex x="{x:.4f}" y="{y:.4f}" z="{z:.4f}"/>' for x, y, z in verts)
        ts = "".join(f'<triangle v1="{a}" v2="{b}" v3="{d}"/>' for a, b, d in tris)
        objs.append(f'<object id="{oid}" type="model"><mesh><vertices>{vs}</vertices><triangles>{ts}</triangles></mesh></object>')
        settings.append(f'<object id="{oid}" instances_count="1"><metadata type="object" key="name" value="half-{half}"/>'
                        + "".join(f'<volume firstid="{a}" lastid="{b}"><metadata type="volume" key="name" value="{half}-{k}"/>'
                                  f'<metadata type="volume" key="volume_type" value="ModelPart"/>'
                                  f'<metadata type="volume" key="extruder" value="{FILAMENTS[k]}"/></volume>' for k, a, b in vols)
                        + "</object>")
        build.append(f'<item objectid="{oid}" printable="1"/>')
    model = ('<?xml version="1.0" encoding="UTF-8"?>\n'
             '<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02" '
             'xmlns:slic3rpe="http://schemas.slic3r.org/3mf/2017/06">'
             '<metadata name="slic3rpe:Version3mf">1</metadata>'
             '<metadata name="Title">Bluebox Cube enclosure</metadata>'
             f'<resources>{"".join(objs)}</resources><build>{"".join(build)}</build></model>')
    cfg = '<?xml version="1.0" encoding="utf-8"?>\n<config>' + "".join(settings) + "</config>"
    ctypes = ('<?xml version="1.0" encoding="UTF-8"?>\n<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
              '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
              '<Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>')
    rels = ('<?xml version="1.0" encoding="UTF-8"?>\n<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
            '<Relationship Target="/3D/3dmodel.model" Id="rel0" '
            'Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>')
    path = os.path.join(OUT, "bluebox-cube.3mf")
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", ctypes)
        z.writestr("_rels/.rels", rels)
        z.writestr("3D/3dmodel.model", model)
        z.writestr("Metadata/Slic3r_PE_model.config", cfg)
    print(path, os.path.getsize(path) // 1024, "KiB")


if __name__ == "__main__":
    main()
