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


def mesh_xml(oid, name, tm):
    vs = "".join(f'<vertex x="{x:.4f}" y="{y:.4f}" z="{z:.4f}"/>' for x, y, z in tm.vertices)
    ts = "".join(f'<triangle v1="{a}" v2="{b}" v3="{d}"/>' for a, b, d in tm.faces)
    return (f'<object id="{oid}" name="{name}" type="model"><mesh><vertices>{vs}</vertices>'
            f'<triangles>{ts}</triangles></mesh></object>')


def main():
    out = c.build()
    objs, comps, settings, build = [], [], [], []
    oid = 1
    for half, (body, lining, logo) in out.items():
        f = place(half)
        parts = []
        for kind, solid in (("body", body + lining), ("logo", logo)):
            tm = c.ex.to_trimesh(solid)
            tm.vertices = f(np.asarray(tm.vertices))
            objs.append(mesh_xml(oid, f"{half}-{kind}", tm))
            parts.append((oid, kind))
            oid += 1
        top = oid
        oid += 1
        comps.append(f'<object id="{top}" name="half-{half}" type="model"><components>'
                     + "".join(f'<component objectid="{p}"/>' for p, _ in parts) + "</components></object>")
        settings.append(f'<object id="{top}"><metadata key="name" value="half-{half}"/>'
                        f'<metadata key="extruder" value="1"/>'
                        + "".join(f'<part id="{p}" subtype="normal_part"><metadata key="name" value="{half}-{k}"/>'
                                  f'<metadata key="extruder" value="{FILAMENTS[k]}"/></part>' for p, k in parts)
                        + "</object>")
        build.append(f'<item objectid="{top}" printable="1"/>')
    model = ('<?xml version="1.0" encoding="UTF-8"?>\n'
             '<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02">'
             '<metadata name="Application">BambuStudio-01.10.00.00</metadata>'
             '<metadata name="Title">Bluebox Cube enclosure</metadata>'
             f'<resources>{"".join(objs)}{"".join(comps)}</resources><build>{"".join(build)}</build></model>')
    cfg = ('<?xml version="1.0" encoding="UTF-8"?>\n<config>' + "".join(settings)
           + '<plate><metadata key="plater_id" value="1"/><metadata key="plater_name" value="cube"/></plate></config>')
    ctypes = ('<?xml version="1.0" encoding="UTF-8"?>\n<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
              '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
              '<Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/>'
              '<Default Extension="config" ContentType="text/xml"/></Types>')
    rels = ('<?xml version="1.0" encoding="UTF-8"?>\n<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
            '<Relationship Target="/3D/3dmodel.model" Id="rel0" '
            'Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>')
    path = os.path.join(OUT, "bluebox-cube.3mf")
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", ctypes)
        z.writestr("_rels/.rels", rels)
        z.writestr("3D/3dmodel.model", model)
        z.writestr("Metadata/model_settings.config", cfg)
    print(path, os.path.getsize(path) // 1024, "KiB")


if __name__ == "__main__":
    main()
