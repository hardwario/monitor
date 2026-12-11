# STEP -> part sizes and positions (JSON), optionally a raw binary glTF (.glb) for inspection
# (plan 0074, ADR-0498, ADR-0500).
#
# Runs inside FreeCAD 1.1 (headless). The FreeCAD snap only sees files under $HOME, and freecad.cmd
# treats extra arguments as files to open, so the parameters are environment variables:
#
#   HWIO_STEP_IN=$PWD/build/models-work/CHESTER-M.STEP \
#   HWIO_PARTS_JSON=$PWD/tools/models/chester-m-step-parts.json \
#   nice -n 19 ionice -c 3 freecad.cmd tools/models/step_to_glb.py
#
# - HWIO_STEP_IN    absolute path of the STEP file (never committed)
# - HWIO_PARTS_JSON absolute path of the JSON to write: every assembly component with its product name
#                   and the bounding box of each of its solids, in STEP coordinates (millimetres, +Y up
#                   from the board's bottom face). build_chester_m.py builds its own geometry from it.
# - HWIO_GLB_OUT    optional: also write the meshed assembly as .glb (part labels as node names), for a
#                   look in Blender only. It contains supplier CAD geometry: never commit it (ADR-0500).
# - HWIO_TESS_MM    tessellation deflection for HWIO_GLB_OUT in mm (default 0.05)
#
# Headless FreeCAD has no view providers, so shapes are meshed here before a glTF export; without that
# OpenCASCADE's RWGltf_CafWriter skips every node ("without triangulation data").
import json
import os
import sys

import FreeCAD
import Import

step_in = os.environ.get("HWIO_STEP_IN", "")
parts_json = os.environ.get("HWIO_PARTS_JSON", "")
glb_out = os.environ.get("HWIO_GLB_OUT", "")
deflection = float(os.environ.get("HWIO_TESS_MM", "0.05"))
if not step_in or not (parts_json or glb_out):
    print("step_to_glb: set HWIO_STEP_IN and HWIO_PARTS_JSON and/or HWIO_GLB_OUT", file=sys.stderr)
    sys.exit(2)

doc = FreeCAD.newDocument("hwio_model")
Import.insert(step_in, doc.Name)

roots = [o for o in doc.Objects if not o.InList and o.TypeId in ("App::Part", "Part::Feature")]
if len(roots) != 1:
    print(f"step_to_glb: expected one root assembly, found {[o.Label for o in roots]}", file=sys.stderr)
    sys.exit(1)
root = roots[0]


def box(shape):
    bb = shape.BoundBox
    return [round(v, 3) for v in (bb.XMin, bb.YMin, bb.ZMin, bb.XMax, bb.YMax, bb.ZMax)]


def product_name(label):
    # FreeCAD makes labels unique with a numeric suffix ("PTSA-1.5-8-3.5-Z017").
    return label.rstrip("0123456789") if label[-1:].isdigit() and not label.endswith("-1") else label


if parts_json:
    components = []
    for child in root.Group:
        if child.TypeId == "Part::Feature":
            solids = [box(child.Shape)]
        elif child.TypeId == "App::Part":
            solids = [box(o.Shape) for o in child.Group if o.TypeId == "Part::Feature"]
        else:
            continue
        components.append({"label": child.Label, "product": product_name(child.Label), "solids": solids})
    with open(parts_json, "w", encoding="utf-8") as out:
        json.dump({"source": os.path.basename(step_in), "root": root.Label, "units": "mm",
                   "axes": "STEP: x right, y up (board bottom face y = 0), z towards the terminal blocks",
                   "components": components}, out, indent=1)
        out.write("\n")
    print(f"step_to_glb: wrote {parts_json} ({len(components)} components)")

if glb_out:
    for obj in doc.Objects:
        if obj.TypeId == "Part::Feature" and not obj.Shape.isNull():
            obj.Shape.tessellate(deflection)  # meshes the shared TShape in place
    Import.export([root], glb_out)
    print(f"step_to_glb: wrote {glb_out}")
