# Builds the coloured CHESTER-M R3.4 model (plan 0074, ADR-0498, ADR-0500) as binary glTF.
#
#   nice -n 19 ionice -c 3 blender -b -t 5 --python tools/models/build_chester_m.py -- \
#       --parts tools/models/chester-m-step-parts.json \
#       --out app/gui/assets/models/chester-m.glb
#
# Every part is our own simple geometry (ADR-0500): no supplier CAD geometry is copied.
# - Board outline, mounting holes and the sizes / positions of the JST XH connectors, Phoenix PTSA
#   terminal blocks, supercapacitors and the TE 2118310-1 edge part: bounding boxes from
#   CHESTER-M.STEP (chester-m-step-parts.json, written by step_to_glb.py).
# - Everything else (SWD headers, modules, SIM holder, battery holder and cell, button, LED, U.FL,
#   QWIIC): measured on the R3.4 top layout from docs.hardwario.com (to scale, 19.675 px/mm, the
#   4 mounting holes at x ±40 / y ±60 mm), which is also the silkscreen texture of the top face.
#
# Model space in Blender: millimetres while building, x right, y towards the top edge of the layout
# (the GNSS / LTE side), z up from the board's bottom face. The exported glTF (metres, +Y up) is then
# exactly the STEP frame: glTF (x, y, z) = STEP (x, y, z) / 1000.
import argparse
import json
import math
import sys

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector

argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
ap = argparse.ArgumentParser()
ap.add_argument("--parts", required=True)
ap.add_argument("--layout", default="tools/models/sources/chester-m-r3.4-top.png")
ap.add_argument("--out", required=True)
ap.add_argument("--texture-height", type=int, default=0, help="silkscreen texture height in px (0: as the layout)")
args = ap.parse_args(argv)

BOARD_W, BOARD_H, BOARD_T = 93.0, 133.0, 1.5
TOP = BOARD_T
PX_PER_MM = 19.675
HOLE_PX = (131.6, 130.6)  # top-left mounting hole centre in the layout image = (-40, +60) mm


def lay(px, py):
    """Layout image pixel -> board mm (Blender frame)."""
    return (px - HOLE_PX[0]) / PX_PER_MM - 40.0, 60.0 - (py - HOLE_PX[1]) / PX_PER_MM


def step_box(b):
    """STEP bbox [x0,y0,z0,x1,y1,z1] (mm) -> Blender (min, max) in mm."""
    x0, y0, z0, x1, y1, z1 = b
    return Vector((x0, -z1, y0)), Vector((x1, -z0, y1))


def srgb(r, g, b):
    def lin(c):
        c /= 255.0
        return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4
    return (lin(r), lin(g), lin(b), 1.0)


bpy.ops.wm.read_factory_settings(use_empty=True)

# ---------------------------------------------------------------- materials (≤ 64, ADR-0498)
MATS = {}


def material(name, rgb, metallic=0.0, roughness=0.5):
    m = bpy.data.materials.new(name)
    bsdf = m.node_tree.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = srgb(*rgb)
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    MATS[name] = m
    return m


ORANGE = (236, 160, 44)  # board (photo on docs.hardwario.com)
material("board_edge", ORANGE, roughness=0.55)
material("plastic_white", (238, 238, 232), roughness=0.45)
material("plastic_beige", (226, 214, 188), roughness=0.5)
material("plastic_green", (64, 170, 88), roughness=0.5)
material("plastic_green_light", (120, 200, 130), roughness=0.5)
material("hole_dark", (28, 36, 30), roughness=0.9)
material("plastic_black", (30, 30, 32), roughness=0.55)
material("metal", (168, 171, 176), metallic=0.7, roughness=0.45)
material("gold", (222, 180, 90), metallic=0.8, roughness=0.35)
material("cap_blue", (18, 40, 160), roughness=0.35)
material("cap_top", (190, 192, 196), metallic=0.7, roughness=0.45)
material("cell_green", (52, 140, 92), roughness=0.45)
material("cell_white", (236, 240, 236), roughness=0.4)
material("ceramic", (214, 196, 160), roughness=0.6)
material("pcb_dark", (40, 70, 50), roughness=0.6)
material("led_clear", (245, 245, 235), roughness=0.15)
material("wire_red", (205, 32, 40), roughness=0.5)  # wire 1 of the flat cable (ADR-0501)
material("wire_grey", (168, 172, 178), roughness=0.55)


# ---------------------------------------------------------------- mesh builder
class Node:
    """One glTF node: a mesh with several materials, built from boxes and cylinders (mm)."""

    def __init__(self, name):
        self.name = name
        self.bm = bmesh.new()
        self.mats = []

    def _mat_index(self, mat):
        if mat not in self.mats:
            self.mats.append(mat)
        return self.mats.index(mat)

    def _tag(self, before, mat, smooth_sides=False):
        idx = self._mat_index(mat)
        for f in self.bm.faces:
            if f not in before:
                f.material_index = idx
                f.smooth = smooth_sides and len(f.verts) == 4

    def box(self, lo, hi, mat):
        lo, hi = Vector(lo), Vector(hi)
        before = set(self.bm.faces)
        size = hi - lo
        m = Matrix.Translation((lo + hi) / 2) @ Matrix.Diagonal((size.x, size.y, size.z, 1.0))
        bmesh.ops.create_cube(self.bm, size=1.0, matrix=m)
        self._tag(before, mat)

    def cyl(self, center, radius, depth, mat, axis="z", segments=32, radius2=None):
        before = set(self.bm.faces)
        rot = {"z": Matrix.Identity(4), "x": Matrix.Rotation(math.pi / 2, 4, "Y"),
               "y": Matrix.Rotation(math.pi / 2, 4, "X")}[axis]
        bmesh.ops.create_cone(self.bm, cap_ends=True, segments=segments, radius1=radius,
                              radius2=radius if radius2 is None else radius2, depth=depth,
                              matrix=Matrix.Translation(Vector(center)) @ rot)
        self._tag(before, mat, smooth_sides=True)

    def finish(self, parent):
        mesh = bpy.data.meshes.new(self.name)
        bmesh.ops.scale(self.bm, vec=(0.001, 0.001, 0.001), verts=self.bm.verts)  # mm -> m
        self.bm.to_mesh(mesh)
        self.bm.free()
        for m in self.mats:
            mesh.materials.append(MATS[m])
        obj = bpy.data.objects.new(self.name, mesh)
        bpy.context.scene.collection.objects.link(obj)
        obj.parent = parent
        return obj


root = bpy.data.objects.new("chester-m", None)
bpy.context.scene.collection.objects.link(root)

parts = json.load(open(args.parts, encoding="utf-8"))["components"]


def above_board(solids):
    """Bounding box (Blender mm) of the solids above the board (bodies, not the pins)."""
    boxes = [step_box(s) for s in solids if s[1] >= TOP - 0.31] or [step_box(s) for s in solids]
    lo = Vector((min(b[0].x for b in boxes), min(b[0].y for b in boxes), min(b[0].z for b in boxes)))
    hi = Vector((max(b[1].x for b in boxes), max(b[1].y for b in boxes), max(b[1].z for b in boxes)))
    return lo, hi, boxes


def pins(solids):
    """Centres (Blender mm, x/y) of the through-hole pins (solids reaching below the board)."""
    out = []
    for s in solids:
        if s[1] < 0:
            lo, hi = step_box(s)
            out.append(((lo.x + hi.x) / 2, (lo.y + hi.y) / 2))
    return out


# ---------------------------------------------------------------- board with silkscreen texture
board_part = next(c for c in parts if c["product"] == "CHESTER-M-board")
blo, bhi = step_box(board_part["solids"][0])
assert abs((bhi.x - blo.x) - BOARD_W) < 0.01 and abs((bhi.y - blo.y) - BOARD_H) < 0.01

layout = bpy.data.images.load(args.layout)
w, h = layout.size
px = np.empty(w * h * 4, dtype=np.float32)
layout.pixels.foreach_get(px)
grey = px.reshape(h, w, 4)[:, :, 0]  # black-on-white drawing: 0, 68/255, 238/255, 1
ink = grey < 0.5
# One pixel of dilation: the 2 px lines of the drawing stay visible at the wizard's zoom.
ink = ink | np.roll(ink, 1, 0) | np.roll(ink, -1, 0) | np.roll(ink, 1, 1) | np.roll(ink, -1, 1)
pad = (grey > 0.85) & (grey < 0.97) & ~ink
rgb = np.empty((h, w, 3), dtype=np.float32)
rgb[:] = np.array(ORANGE) / 255.0
rgb[pad] = np.array((226, 206, 150)) / 255.0  # tinned pads / plated holes (grey fill in the layout)
rgb[ink] = np.array((246, 246, 240)) / 255.0  # white silkscreen
tex_h = args.texture_height or h
tex_w = round(tex_h * w / h)
tex = bpy.data.images.new("chester-m-silkscreen", w, h, alpha=False)
tex.pixels.foreach_set(np.dstack([rgb, np.ones((h, w), np.float32)]).ravel())
if (tex_w, tex_h) != (w, h):
    tex.scale(tex_w, tex_h)
tex.file_format = "PNG"
tex.pack()

top_mat = bpy.data.materials.new("board_top")
nt = top_mat.node_tree
tex_node = nt.nodes.new("ShaderNodeTexImage")
tex_node.image = tex
tex_node.interpolation = "Linear"
bsdf = nt.nodes["Principled BSDF"]
bsdf.inputs["Roughness"].default_value = 0.5
nt.links.new(tex_node.outputs["Color"], bsdf.inputs["Base Color"])
MATS["board_top"] = top_mat

board = Node("board")
board.box(blo, bhi, "board_edge")
board_obj = board.finish(root)
holes = [(-40.0, 60.0), (40.0, 60.0), (-40.0, -60.0), (40.0, -60.0)]  # STEP: 4 × Ø 2.5 mm
for i, (hx, hy) in enumerate(holes):
    cutter = Node(f"_hole{i}")
    cutter.cyl((hx, hy, BOARD_T / 2), 1.25, BOARD_T + 2, "board_edge", segments=24)
    cobj = cutter.finish(None)
    mod = board_obj.modifiers.new(f"hole{i}", "BOOLEAN")
    mod.operation = "DIFFERENCE"
    mod.object = cobj
    cobj.hide_render = True
dg = bpy.context.evaluated_depsgraph_get()
new_mesh = bpy.data.meshes.new_from_object(board_obj.evaluated_get(dg))
board_obj.modifiers.clear()
old = board_obj.data
board_obj.data = new_mesh
bpy.data.meshes.remove(old)
for o in [o for o in bpy.data.objects if o.name.startswith("_hole")]:
    bpy.data.objects.remove(o)
new_mesh.name = "board"
new_mesh.materials.clear()
new_mesh.materials.append(top_mat)
new_mesh.materials.append(MATS["board_edge"])
uv = new_mesh.uv_layers.new(name="UVMap")
for poly in new_mesh.polygons:
    on_top = poly.normal.z > 0.9 and poly.center.z > (TOP - 0.01) * 0.001
    poly.material_index = 0 if on_top else 1
    for li in poly.loop_indices:
        co = new_mesh.vertices[new_mesh.loops[li].vertex_index].co * 1000.0
        uv.data[li].uv = ((co.x + BOARD_W / 2) / BOARD_W, (co.y + BOARD_H / 2) / BOARD_H)

# ---------------------------------------------------------------- parts from the STEP sizes


def xh(name, comp):
    """JST XH top-entry header (2.5 mm pitch): white shroud with an open top and its pins."""
    lo, hi, _ = above_board(comp["solids"])
    n = Node(name)
    wall, floor = 0.8, 2.2
    n.box((lo.x, lo.y, TOP), (hi.x, hi.y, TOP + floor), "plastic_white")
    n.box((lo.x, lo.y, TOP), (lo.x + wall, hi.y, hi.z), "plastic_white")
    n.box((hi.x - wall, lo.y, TOP), (hi.x, hi.y, hi.z), "plastic_white")
    n.box((lo.x, lo.y, TOP), (hi.x, lo.y + wall, hi.z), "plastic_white")
    n.box((lo.x, hi.y - wall, TOP), (hi.x, hi.y, hi.z), "plastic_white")
    for cx, cy in pins(comp["solids"]):
        n.box((cx - 0.32, cy - 0.32, TOP + floor), (cx + 0.32, cy + 0.32, hi.z - 1.6), "metal")
    n.finish(root)


def ptsa(name, comp):
    """Phoenix PTSA push-in terminal block (3.5 mm pitch): one green body per position with the
    release button (square) and the wire entry (round) on top, as drawn on the layout."""
    _, _, boxes = above_board(comp["solids"])
    n = Node(name)
    for lo, hi in boxes:
        width = hi.x - lo.x
        if width < 2.0:  # end plate
            n.box((lo.x, lo.y, TOP), (hi.x, hi.y, hi.z - 1.6), "plastic_green")
            continue
        cx = (lo.x + hi.x) / 2
        x0, x1 = cx - 1.65, cx + 1.65  # 3.5 mm pitch, 0.2 mm gap between positions
        n.box((x0, lo.y, TOP), (x1, hi.y, hi.z), "plastic_green")
        n.box((cx - 1.2, hi.y - 4.3, hi.z), (cx + 1.2, hi.y - 1.6, hi.z + 0.35), "plastic_green_light")
        n.cyl((cx, hi.y - 7.4, hi.z + 0.02), 1.3, 0.1, "hole_dark", segments=20)
    n.finish(root)


def supercap(name, comp):
    lo, hi, _ = above_board(comp["solids"])
    c = (lo + hi) / 2
    r = (hi.x - lo.x) / 2
    n = Node(name)
    n.cyl((c.x, c.y, (TOP + hi.z - 0.6) / 2), r, hi.z - 0.6 - TOP, "cap_blue", segments=40)
    n.cyl((c.x, c.y, hi.z - 0.3), r - 0.5, 0.6, "cap_top", segments=40)
    n.finish(root)


def classify():
    """Our node ids for the STEP components, by product and position (layout names)."""
    named = []
    for comp in parts:
        p = comp["product"]
        lo, hi, _ = above_board(comp["solids"]) if p != "CHESTER-M-board" else (blo, bhi, None)
        cx, cy = (lo.x + hi.x) / 2, (lo.y + hi.y) / 2
        if p.startswith("B2B-XH"):
            named.append(("conn_battery" if cx < 0 else "conn_tamper", xh, comp))
        elif p.startswith("B3B-XH"):
            named.append(("conn_1wire_1" if cx < 0 else "conn_1wire_2", xh, comp))
        elif p.startswith("B4B-XH"):
            named.append(("conn_btn_led", xh, comp))
        elif p.startswith("B5B-XH"):
            named.append(("conn_i2c", xh, comp))
        elif p.startswith("B7B-XH"):
            named.append(("conn_system", xh, comp))
        elif p.startswith("B8B-XH"):
            named.append(("conn_block_a" if cx < 0 else "conn_block_b", xh, comp))
        elif p.startswith("PTSA-1.5-8"):
            tb = ("tb1" if cy > -40 else "tb2") if cx < 0 else ("tb5" if cy > -40 else "tb6")
            named.append((tb, ptsa, comp))
        elif p.startswith("PTSA-1.5-6"):
            named.append(("tb3", ptsa, comp))
        elif p.startswith("PTSA-1.5-5"):
            named.append(("tb4", ptsa, comp))
        elif p.startswith("SCCS"):
            idx = (1 if cy > 30 else 2) + (0 if cx < 0 else 2)
            named.append((f"supercap_{idx}", supercap, comp))
        elif p == "2118310-1":
            named.append(("edge_part", None, comp))
        elif p == "CHESTER-M-board":
            continue
        else:
            raise SystemExit(f"build_chester_m: unknown STEP component {p}")
    return named


for node_id, builder, comp in classify():
    if builder is not None:
        builder(node_id, comp)
    else:  # TE 2118310-1 along the top edge: a plain plate of its outer size
        lo, hi, _ = above_board(comp["solids"])
        n = Node(node_id)
        n.box((lo.x, lo.y, lo.z), (hi.x, hi.y, hi.z), "pcb_dark")
        n.finish(root)

# ---------------------------------------------------------------- parts measured on the layout


def lay_box(px0, py0, px1, py1):
    (x0, y1), (x1, y0) = lay(px0, py0), lay(px1, py1)
    return x0, y0, x1, y1


# SWD headers: 2 × 5, 1.27 mm, SMD; pin squares measured on the layout (px). Pin 7 is the key
# (missing) pin; pin 1 is where the layout has its dot (LTE, LRW: top left; APP: bottom right).
PITCH = 1.27


def swd(name, col_px, row0_py, key_row, key_col, pin1_row, pin1_col):
    cols = [lay(p, 0)[0] for p in col_px]
    rows = [lay(0, row0_py + i * 25.0)[1] for i in range(5)]
    n = Node(name)
    x0, x1 = min(cols) - 0.95, max(cols) + 0.95
    y0, y1 = min(rows) - 0.635, max(rows) + 0.635
    n.box((x0, y0, TOP), (x1, y1, TOP + 1.0), "plastic_black")
    for r, y in enumerate(rows):
        for c, x in enumerate(cols):
            leg = -1 if c == 0 else 1
            n.box((min(x, x + leg * 2.2) if leg < 0 else x, y - 0.2, TOP),
                  (x if leg < 0 else x + 2.2, y + 0.2, TOP + 0.25), "gold")  # SMD leg
            if (r, c) == (key_row, key_col):
                continue
            n.box((x - 0.2, y - 0.2, TOP + 1.0), (x + 0.2, y + 0.2, TOP + 4.0), "gold")
    n.finish(root)
    # Pin 7 (the key) is the odd pin three rows away from pin 1, in pin 1's column (Cortex-M 10-pin).
    assert key_col == pin1_col and abs(key_row - pin1_row) == 3, name
    p1 = (cols[pin1_col], rows[pin1_row], TOP + 4.0)
    cable(name.replace("swd_", "cable_"), cols, rows, pin1_row, key_row)
    return p1


# J-Link 9-pin Cortex-M adapter cable (ADR-0501): 2 × 5 1.27 mm IDC plug seated on the header, a short
# 10-wire 0.635 mm flat ribbon leaving its top towards the nearer board edge, wire 1 (red) over pin 1:
# wires 2k-1 / 2k belong to row k counted from pin 1, so the red wire is at the pin-1 end of the plug.
# The plug's blocked hole is over pin 7 (the missing key pin), three rows from pin 1 in pin 1's column.
# Two nodes, "cable_<header>" and "cable_<header>_red_wire": render_views.py shows them only in the
# view that highlights "swd_<header>".
def cable(name, cols, rows, pin1_row, key_row):
    cx = (cols[0] + cols[1]) / 2
    cy = (min(rows) + max(rows)) / 2
    plug = Node(name)
    px0, px1 = cx - 2.0, cx + 2.0
    py0, py1 = min(rows) - 0.95, max(rows) + 0.95
    z0, z1 = TOP + 1.05, TOP + 6.0
    plug.box((px0, py0, z0), (px1, py1, z1), "plastic_black")
    outward = -1.0 if cx < 0 else 1.0  # towards the nearer board edge (APP left, LTE / LRW right)
    edge = BOARD_W / 2 * outward
    x_far = edge + 7.0 * outward  # short: the ribbon ends 7 mm past the board edge
    xa, xb = (x_far, cx) if outward < 0 else (cx, x_far)
    toward = -1.0 if rows[pin1_row] > cy else 1.0  # from the pin-1 end along the plug
    y_start = cy - toward * 5 * 0.635
    red = Node(name + "_red_wire")
    for k in range(1, 11):
        yc = y_start + toward * (k - 0.5) * 0.635
        target = red if k == 1 else plug
        target.box((xa, yc - 0.3, z1), (xb, yc + 0.3, z1 + 0.6),
                   "wire_red" if k == 1 else "wire_grey")
    plug.finish(root)
    red.finish(root)


SWD_PIN1 = {
    "swd_app": swd("swd_app", (90.0, 115.0), 883.0, key_row=1, key_col=1, pin1_row=4, pin1_col=1),
    "swd_lte": swd("swd_lte", (1722.0, 1747.0), 771.0, key_row=3, key_col=0, pin1_row=0, pin1_col=0),
    "swd_lrw": swd("swd_lrw", (1722.0, 1747.0), 997.0, key_row=3, key_col=0, pin1_row=0, pin1_col=0),
}


def shielded(name, box_px, height, mat="metal", lid=None):
    x0, y0, x1, y1 = lay_box(*box_px)
    n = Node(name)
    n.box((x0, y0, TOP), (x1, y1, TOP + height), mat)
    if lid:
        lx0, ly0, lx1, ly1 = lid
        n.box((lx0, ly0, TOP + height), (lx1, ly1, TOP + height + 0.3), "metal")
    n.finish(root)


shielded("module_gnss", (775, 224, 1022, 511), 2.2, mat="ceramic")
shielded("module_lte", (1411, 264, 1725, 470), 1.8)
shielded("module_lrw", (1411, 549, 1656, 776), 1.6)
shielded("module_app_ble", (41, 481, 345, 687), 1.9)
shielded("sim_holder", (801, 608, 1036, 931), 1.4)
shielded("chip_black", (188, 976, 295, 1076), 0.9, mat="plastic_black")

# Battery holder (C cell, Saft LS 26500 on the real board, no logo here) and the cell.
hx0, hy0, hx1, hy1 = lay_box(337, 978, 1501, 1609)
hc = Vector(((hx0 + hx1) / 2, (hy0 + hy1) / 2))
holder = Node("battery_holder")
holder.box((hx0, hy0, TOP), (hx1, hy1, TOP + 1.2), "plastic_black")
holder.box((hx0, hy0, TOP), (hx0 + 2.5, hy1, TOP + 20.0), "plastic_black")
holder.box((hx1 - 2.5, hy0, TOP), (hx1, hy1, TOP + 20.0), "plastic_black")
holder.box((hx0, hy0, TOP), (hx1, hy0 + 2.0, TOP + 9.0), "plastic_black")
holder.box((hx0, hy1 - 2.0, TOP), (hx1, hy1, TOP + 9.0), "plastic_black")
holder.finish(root)
cell = Node("battery_cell")
CELL_R, CELL_L = 13.1, 50.0
cz = TOP + 1.2 + CELL_R
cell.cyl((hc.x - 6.0, hc.y, cz), CELL_R, CELL_L - 14.0, "cell_green", axis="x", segments=48)
cell.cyl((hc.x + 15.5, hc.y, cz), CELL_R, 12.0, "cell_white", axis="x", segments=48)
cell.cyl((hc.x + CELL_L / 2 - 0.5, hc.y, cz), CELL_R - 1.0, 1.0, "metal", axis="x", segments=48)
cell.cyl((hc.x + CELL_L / 2 + 0.6, hc.y, cz), 3.0, 1.2, "metal", axis="x", segments=24)  # + nub
cell.cyl((hc.x - CELL_L / 2 + 0.5, hc.y, cz), CELL_R - 1.0, 1.0, "metal", axis="x", segments=48)
cell.finish(root)

bx0, by0, bx1, by1 = lay_box(263, 763, 383, 883)  # 6 mm tactile switch
btn = Node("button")
btn.box((bx0, by0, TOP), (bx1, by1, TOP + 2.0), "metal")
btn.cyl(((bx0 + bx1) / 2, (by0 + by1) / 2, TOP + 2.6), 1.8, 1.2, "plastic_black", segments=24)
btn.finish(root)

lx0, ly0, lx1, ly1 = lay_box(895, 2471, 942, 2518)
led = Node("led")
led.box((lx0, ly0, TOP), (lx1, ly1, TOP + 0.6), "plastic_white")
led.cyl(((lx0 + lx1) / 2, (ly0 + ly1) / 2, TOP + 0.75), 0.8, 0.3, "led_clear", segments=16)
led.finish(root)

for name, box_px in (("qwiic_1", (1314, 2466, 1431, 2522)), ("qwiic_2", (1520, 2466, 1638, 2522))):
    x0, y0, x1, y1 = lay_box(*box_px)
    q = Node(name)
    q.box((x0, y0 - 1.4, TOP), (x1, y1, TOP + 2.9), "plastic_beige")
    q.finish(root)

ux, uy = lay(1368, 205)
ufl = Node("ant_ext_ufl")
ufl.box((ux - 1.5, uy - 1.5, TOP), (ux + 1.5, uy + 1.5, TOP + 0.4), "plastic_white")
ufl.cyl((ux, uy, TOP + 0.85), 1.0, 0.9, "gold", segments=20)
ufl.finish(root)

# ---------------------------------------------------------------- export
bpy.ops.object.select_all(action="DESELECT")
bpy.ops.export_scene.gltf(filepath=args.out, export_format="GLB", export_yup=True,
                          export_texcoords=True, export_normals=True, export_materials="EXPORT",
                          export_image_format="AUTO", export_extras=False, export_cameras=False,
                          export_lights=False, export_animations=False)
for k, v in SWD_PIN1.items():  # pin-1 tips in the glTF frame (metres), for the view files
    print(f"build_chester_m: {k} pin 1 at [{v[0] / 1000:.5f}, {v[2] / 1000:.5f}, {-v[1] / 1000:.5f}]")
print("build_chester_m: wrote", args.out)
