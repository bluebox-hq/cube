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


def _mesh(oid, tm):
    vs = "".join(f'<vertex x="{x:.4f}" y="{y:.4f}" z="{z:.4f}"/>' for x, y, z in tm.vertices)
    ts = "".join(f'<triangle v1="{a}" v2="{b}" v3="{d}"/>' for a, b, d in tm.faces)
    return f'<object id="{oid}" type="model"><mesh><vertices>{vs}</vertices><triangles>{ts}</triangles></mesh></object>'


def main():
    """Bambu Studio's own project layout (3mfVersion 1, production extension): per half one object whose
    components are the part meshes in 3D/Objects/, every part with its filament in model_settings.config.
    Part meshes are stored around the half's own centre and the half is placed by the build item, the way
    Bambu Studio writes its own files, so nothing gets re-centred on load."""
    import uuid
    out = c.build()
    meshes, top, settings, build = [], [], [], []
    ident = "1 0 0 0 1 0 0 0 1 0 0 0"
    mid = 1
    for n, (half, (body, logo)) in enumerate(out.items()):
        f = place(half)
        parts = []
        placed = []
        for kind, solid in (("body", body), ("logo", logo)):
            tm = c.ex.to_trimesh(solid)
            tm.vertices = f(np.asarray(tm.vertices))
            placed.append((kind, tm))
        b = placed[0][1].bounds
        centre = (b[0] + b[1]) / 2
        for kind, tm in placed:
            tm.vertices = np.asarray(tm.vertices) - centre
            meshes.append(_mesh(mid, tm))
            parts.append((mid, kind))
            mid += 1
        oid = 100 + n
        comps = "".join(f'<component p:path="/3D/Objects/object_1.model" objectid="{p}" p:UUID="{uuid.uuid4()}" transform="{ident}"/>'
                        for p, _ in parts)
        top.append(f'<object id="{oid}" p:UUID="{uuid.uuid4()}" type="model"><components>{comps}</components></object>')
        tx, ty, tz = centre
        build.append(f'<item objectid="{oid}" p:UUID="{uuid.uuid4()}" transform="1 0 0 0 1 0 0 0 1 {tx:.4f} {ty:.4f} {tz:.4f}" printable="1"/>')
        settings.append(f'<object id="{oid}"><metadata key="name" value="half-{half}"/><metadata key="extruder" value="1"/>'
                        + "".join(f'<part id="{p}" subtype="normal_part"><metadata key="name" value="{half}-{k}"/>'
                                  f'<metadata key="matrix" value="1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1"/>'
                                  f'<metadata key="extruder" value="{FILAMENTS[k]}"/></part>' for p, k in parts)
                        + "</object>")
    ns = ('xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02" '
          'xmlns:BambuStudio="http://schemas.bambulab.com/package/2021" '
          'xmlns:p="http://schemas.microsoft.com/3dmanufacturing/production/1909" requiredextensions="p"')
    model = ('<?xml version="1.0" encoding="UTF-8"?>\n'
             f'<model unit="millimeter" xml:lang="en-US" {ns}>'
             '<metadata name="Application">BambuStudio-01.10.00.00</metadata>'
             '<metadata name="BambuStudio:3mfVersion">1</metadata>'
             '<metadata name="Title">Bluebox Cube enclosure</metadata>'
             f'<resources>{"".join(top)}</resources><build p:UUID="{uuid.uuid4()}">{"".join(build)}</build></model>')
    objects = ('<?xml version="1.0" encoding="UTF-8"?>\n'
               f'<model unit="millimeter" xml:lang="en-US" {ns}><resources>{"".join(meshes)}</resources><build/></model>')
    cfg = ('<?xml version="1.0" encoding="UTF-8"?>\n<config>' + "".join(settings)
           + '<plate><metadata key="plater_id" value="1"/><metadata key="plater_name" value=""/>'
           + "".join(f'<model_instance><metadata key="object_id" value="{100 + n}"/><metadata key="instance_id" value="0"/></model_instance>'
                     for n in range(len(out)))
           + '</plate></config>')
    ctypes = ('<?xml version="1.0" encoding="UTF-8"?>\n<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
              '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
              '<Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/>'
              '<Default Extension="config" ContentType="text/xml"/></Types>')
    rel = 'Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"'
    rels = ('<?xml version="1.0" encoding="UTF-8"?>\n<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
            f'<Relationship Target="/3D/3dmodel.model" Id="rel-1" {rel}/></Relationships>')
    mrels = ('<?xml version="1.0" encoding="UTF-8"?>\n<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
             f'<Relationship Target="/3D/Objects/object_1.model" Id="rel-1" {rel}/></Relationships>')
    path = os.path.join(OUT, "bluebox-cube.3mf")
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", ctypes)
        z.writestr("_rels/.rels", rels)
        z.writestr("3D/3dmodel.model", model)
        z.writestr("3D/_rels/3dmodel.model.rels", mrels)
        z.writestr("3D/Objects/object_1.model", objects)
        z.writestr("Metadata/model_settings.config", cfg)
    print(path, os.path.getsize(path) // 1024, "KiB")


if __name__ == "__main__":
    main()
