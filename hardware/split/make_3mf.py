"""One Bambu Studio project file: both halves on one A1 plate, each half one object with three parts
(body / clear logo / white lining) and the AMS filament already assigned (1 navy, 2 clear, 3 white)."""
import os
import zipfile

import numpy as np

import concept as c

OUT = os.path.dirname(os.path.abspath(__file__))
PLATE = 256.0
FILAMENTS = {"body": 1, "logo": 2, "lining": 3}


def place(half):
    """Print orientation: A lies on its front (screen side down, smooth), B on its bottom."""
    if half == "A":
        rx = np.array([[1, 0, 0], [0, 0, -1], [0, 1, 0]], float)   # +90 deg about X: front (y=-45) -> z
        return lambda v: (v - [0, 0, c.HALF]) @ rx.T + [PLATE / 2 - 50, PLATE / 2, c.HALF]
    return lambda v: v + [PLATE / 2 + 50, PLATE / 2, 0]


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
        for kind, solid in (("body", body), ("logo", logo), ("lining", lining)):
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
