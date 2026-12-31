# Renders the fallback pictures of the wizard illustration slots from the 3D model and their 2D
# labels (plan 0074 phase 1, ADR-0498, ADR-0489).
#
#   nice -n 19 ionice -c 3 blender -b -t 5 --python tools/models/render_views.py -- \
#       --model app/gui/assets/models/chester-m.glb --wizard-dir app/gui/assets/wizard \
#       chester-app-cable chester-lte-cable chester-lrw-cable chester-power
#
# For every slot it reads <slot>.view.json and writes <slot>.png, <slot>-dark.png (960 × 540, 2× the
# 480 × 270 frame, background = Theme.surface light / dark, the highlighted nodes in Theme.accent) and
# <slot>.labels.json (the label anchors projected to fractions of the picture).
#
# View file (glTF model space: metres, +Y up; the same frame as CHESTER-M.STEP):
#   {"device": "chester-m",
#    "camera": {"target": [x, y, z], "yaw": deg, "pitch": deg, "distance": m, "fovY": deg},
#    "highlight": ["swd_app"],
#    "labels": [{"id": "app", "point": [x, y, z], "normal": [0, 1, 0], "highlight": true}, ...]}
# The camera sits at target + distance · (cos(pitch)·sin(yaw), sin(pitch), cos(pitch)·cos(yaw)) and
# looks at the target with +Y up: yaw 0 looks from the terminal-block edge (+Z), pitch 90 from above.
import argparse
import json
import math
import os
import sys

import bpy
import numpy as np
from bpy_extras.object_utils import world_to_camera_view
from mathutils import Vector

argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
ap = argparse.ArgumentParser()
ap.add_argument("--model", required=True)
ap.add_argument("--wizard-dir", required=True)
ap.add_argument("--samples", type=int, default=96)
ap.add_argument("--only-light", action="store_true", help="skip the dark pictures (previews)")
ap.add_argument("slots", nargs="+")
args = ap.parse_args(argv)

WIDTH, HEIGHT = 960, 540
# app/gui/qml/Theme.qml
THEME = {
    "light": {"surface": "#F5F6F8", "accent": "#0B5FCC"},
    "dark": {"surface": "#262833", "accent": "#79B8FF"},
}
LABEL_MARGIN = 0.03  # anchors must project inside the picture with this margin


def hex_rgb(h):
    return tuple(int(h[i:i + 2], 16) / 255.0 for i in (1, 3, 5))


def lin(c):
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def g2b(v):
    """glTF (x, y up, z) -> Blender (x, -z, y)."""
    return Vector((v[0], -v[2], v[1]))


bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=args.model)
scene = bpy.context.scene
scene.render.engine = "CYCLES"
scene.cycles.device = "CPU"
scene.cycles.samples = args.samples
scene.cycles.use_denoising = True
scene.render.resolution_x, scene.render.resolution_y = WIDTH, HEIGHT
scene.render.resolution_percentage = 100
scene.render.film_transparent = True
scene.render.image_settings.file_format = "PNG"
scene.render.image_settings.color_mode = "RGBA"
scene.view_settings.view_transform = "Standard"
scene.view_settings.look = "None"

meshes = {o.name: o for o in scene.objects if o.type == "MESH"}
original_mats = {name: [s.material for s in o.material_slots] for name, o in meshes.items()}
board = meshes["board"]
board_top = max(v.co.z for v in board.data.vertices) * board.matrix_world.to_scale().z

# Lights: a soft key from the upper left, a fill, and a dim neutral world.
world = bpy.data.worlds.new("world")
scene.world = world
world.color = (0.20, 0.20, 0.21)
key = bpy.data.objects.new("key", bpy.data.lights.new("key", "AREA"))
key.data.energy, key.data.size = 1.1, 0.15
key.location = (-0.12, 0.10, 0.22)
fill = bpy.data.objects.new("fill", bpy.data.lights.new("fill", "AREA"))
fill.data.energy, fill.data.size = 0.45, 0.25
fill.location = (0.15, -0.12, 0.16)
for light in (key, fill):
    scene.collection.objects.link(light)
    light.rotation_euler = (Vector((0, 0, 0)) - light.location).to_track_quat("-Z", "Y").to_euler()

cam_data = bpy.data.cameras.new("camera")
cam_data.sensor_fit = "VERTICAL"
camera = bpy.data.objects.new("camera", cam_data)
scene.collection.objects.link(camera)
scene.camera = camera


def accent_material(theme):
    name = f"accent_{theme}"
    if name in bpy.data.materials:
        return bpy.data.materials[name]
    m = bpy.data.materials.new(name)
    bsdf = m.node_tree.nodes["Principled BSDF"]
    rgb = tuple(lin(c) for c in hex_rgb(THEME[theme]["accent"]))
    bsdf.inputs["Base Color"].default_value = (*rgb, 1.0)
    bsdf.inputs["Roughness"].default_value = 0.4
    bsdf.inputs["Emission Color"].default_value = (*rgb, 1.0)
    bsdf.inputs["Emission Strength"].default_value = 0.35
    return m


def halo(objs, mat):
    """A flat accent frame on the board around the highlighted parts (render only, not in the model),
    1.5 mm out so that it leaves the silkscreen pin-1 dot next to an SWD header visible. The 3D view
    draws the same frame (app/gui/src/model3d/view_scene.h); keep both in step."""
    pts = [o.matrix_world @ Vector(c) for o in objs for c in o.bound_box]
    x0, x1 = min(p.x for p in pts) - 0.0015, max(p.x for p in pts) + 0.0015
    y0, y1 = min(p.y for p in pts) - 0.0015, max(p.y for p in pts) + 0.0015
    w, z = 0.0005, board_top + 0.00003
    verts, faces = [], []
    for (a0, b0, a1, b1) in ((x0, y0, x1, y0 + w), (x0, y1 - w, x1, y1),
                             (x0, y0, x0 + w, y1), (x1 - w, y0, x1, y1)):
        i = len(verts)
        verts += [(a0, b0, z), (a1, b0, z), (a1, b1, z), (a0, b1, z)]
        faces.append((i, i + 1, i + 2, i + 3))
    mesh = bpy.data.meshes.new("halo")
    mesh.from_pydata(verts, [], faces)
    mesh.materials.append(mat)
    obj = bpy.data.objects.new("halo", mesh)
    scene.collection.objects.link(obj)
    return obj


def place_camera(cam):
    target = g2b(cam["target"])
    yaw, pitch = math.radians(cam["yaw"]), math.radians(cam["pitch"])
    d = cam["distance"]
    offset_g = (d * math.cos(pitch) * math.sin(yaw), d * math.sin(pitch), d * math.cos(pitch) * math.cos(yaw))
    camera.location = target + g2b(offset_g)
    camera.rotation_euler = (target - camera.location).to_track_quat("-Z", "Y").to_euler()
    cam_data.angle_y = math.radians(cam.get("fovY", 30.0))
    cam_data.clip_start, cam_data.clip_end = 0.005, 2.0
    bpy.context.view_layer.update()


def project_labels(view):
    out = []
    origin = camera.matrix_world.translation
    depsgraph = bpy.context.evaluated_depsgraph_get()
    for label in view["labels"]:
        p = g2b(label["point"])
        n = g2b(label.get("normal", [0, 1, 0]))
        u, v, depth = world_to_camera_view(scene, camera, p)
        if depth <= 0 or n.dot(origin - p) <= 0:
            raise SystemExit(f"render_views: label {label['id']} faces away from the camera")
        if not (LABEL_MARGIN <= u <= 1 - LABEL_MARGIN and LABEL_MARGIN <= v <= 1 - LABEL_MARGIN):
            raise SystemExit(f"render_views: label {label['id']} outside the picture ({u:.3f}, {1 - v:.3f})")
        direction = (p - origin).normalized()
        hit, loc, *_ = scene.ray_cast(depsgraph, origin, direction, distance=(p - origin).length - 0.0004)
        if hit:
            print(f"render_views: WARNING {view.get('slot', '')} label {label['id']} anchor is hidden behind {_[2].name}")
        entry = {"id": label["id"], "x": round(u, 4), "y": round(1 - v, 4)}
        if label.get("highlight"):
            entry["highlight"] = True
        out.append(entry)
    return out


def render(path, surface):
    tmp = path + ".tmp.png"
    scene.render.filepath = tmp
    bpy.ops.render.render(write_still=True)
    img = bpy.data.images.load(tmp)
    img.colorspace_settings.name = "Non-Color"  # stored sRGB bytes, no conversion
    px = np.empty(WIDTH * HEIGHT * 4, dtype=np.float32)
    img.pixels.foreach_get(px)
    px = px.reshape(-1, 4)
    a = px[:, 3:4]
    bg = np.array(hex_rgb(surface), dtype=np.float32)
    px[:, :3] = px[:, :3] * a + bg * (1 - a)  # straight alpha (PNG) over Theme.surface
    px[:, 3] = 1.0
    out = bpy.data.images.new("out", WIDTH, HEIGHT, alpha=False)
    out.colorspace_settings.name = "Non-Color"
    out.pixels.foreach_set(px.ravel())
    out.filepath_raw = path
    out.file_format = "PNG"
    out.save()
    bpy.data.images.remove(out)
    bpy.data.images.remove(img)
    os.remove(tmp)
    print("render_views: wrote", path)


for slot in args.slots:
    with open(os.path.join(args.wizard_dir, f"{slot}.view.json"), encoding="utf-8") as f:
        view = json.load(f)
    view["slot"] = slot
    place_camera(view["camera"])
    labels = project_labels(view)
    labels_path = os.path.join(args.wizard_dir, f"{slot}.labels.json")
    if labels:
        with open(labels_path, "w", encoding="utf-8") as f:
            json.dump({"labels": labels}, f, indent=4)
            f.write("\n")
    elif os.path.exists(labels_path):
        os.remove(labels_path)  # a slot without labels has no labels file (ADR-0489)
    # The J-Link cable of a header ("cable_<x>", "cable_<x>_red_wire") is shown only in the view that
    # highlights that header ("swd_<x>", ADR-0501); the 3D view does the same (view_scene.h).
    for name, obj in meshes.items():
        if name.startswith("cable_"):
            header = "swd_" + name[len("cable_"):].removesuffix("_red_wire")
            obj.hide_render = header not in view["highlight"]
    for theme in (("light",) if args.only_light else ("light", "dark")):
        accent = accent_material(theme)
        targets = [meshes[n] for n in view["highlight"]]
        for o in targets:
            for s in o.material_slots:
                s.material = accent
        ring = halo(targets, accent)
        suffix = "" if theme == "light" else "-dark"
        render(os.path.join(args.wizard_dir, f"{slot}{suffix}.png"), THEME[theme]["surface"])
        bpy.data.objects.remove(ring)
        for o in targets:
            for s, m in zip(o.material_slots, original_mats[o.name]):
                s.material = m
