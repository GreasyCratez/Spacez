"""Optional art bake: blender -b -P tools/render_pedal.py [-- --draft] [-- --desk] [-- --dry] (Blender 5.x), after
python tools/face_paint.py and python tools/desk_wood.py. The pedal plate is RGBA with its own shadow; --desk renders the
butcher-block desk alone under the same lights (desk.png, the page background); --dry only prints where the box lands.

The normal MPC build uses this script's checked-in results in tools/chassis/: pedal.png (the colour plate, 1280 x 628)
and anchors.json (where every live control and the display sit on the screen).
The model: a wide grey cast chassis, a black brushed-aluminium top plate carrying the print, a smoked display lens right
across it, ten ribbed black knobs and the algorithm encoder, three chrome footswitches, two lamps. All geometry,
materials and lighting are original. Positions are in inches (face_geom.py).
Same route as Junkz 0.2.0, Howlz 0.2.0 and Chirpz 0.2.0 (handbook references/pedal-3d-process.md).
"""
import json
import math
import sys
from pathlib import Path

import bmesh
import bpy
from bpy_extras.object_utils import world_to_camera_view
from mathutils import Vector

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
import face_geom as G  # noqa: E402

DRAFT = "--draft" in sys.argv
DESK = "--desk" in sys.argv          # the desk alone (desk.png)
DRY = "--dry" in sys.argv            # print the framing, render nothing
OUT = TOOLS / "chassis"
OUT.mkdir(exist_ok=True)
SW, SH = 1280, 628
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.engine = "CYCLES"
scene.cycles.samples = 24 if DRAFT else 260
scene.cycles.use_denoising = True
prefs = bpy.context.preferences.addons["cycles"].preferences
for backend in ("OPTIX", "CUDA", "HIP", "METAL"):
    try:
        prefs.compute_device_type = backend
        prefs.refresh_devices()
        if any(dev.type == backend for dev in prefs.devices):
            for dev in prefs.devices:
                dev.use = dev.type == backend
            scene.cycles.device = "GPU"
            break
    except (TypeError, RuntimeError):
        continue
scene.render.resolution_x, scene.render.resolution_y = SW, SH
scene.render.resolution_percentage = 100
scene.render.film_transparent = not DESK
scene.render.image_settings.color_mode = "RGB" if DESK else "RGBA"
scene.world = bpy.data.worlds.new("Dim studio")
scene.world.use_nodes = True
scene.world.node_tree.nodes["Background"].inputs[0].default_value = (0.17, 0.18, 0.19, 1)
scene.world.node_tree.nodes["Background"].inputs[1].default_value = 0.32
scene.view_settings.view_transform = "Standard"
scene.view_settings.look = "None"


def material(name, color, metal=0.0, rough=0.4, coat=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes["Principled BSDF"]
    p.inputs["Base Color"].default_value = (*color, 1)
    p.inputs["Metallic"].default_value = metal
    p.inputs["Roughness"].default_value = rough
    if coat:
        p.inputs["Coat Weight"].default_value = coat
        p.inputs["Coat Roughness"].default_value = 0.06
    return m


def srgb(c):
    return tuple(((v / 255.0) / 12.92) if v / 255.0 <= 0.04045 else (((v / 255.0) + 0.055) / 1.055) ** 2.4 for v in c)


chrome = material("Chrome", (0.86, 0.85, 0.82), 1.0, 0.09)
nickel = material("Satin nickel", (0.62, 0.61, 0.58), 1.0, 0.30)
satin = material("Satin chrome cap", (0.80, 0.80, 0.79), 1.0, 0.24)
cast = material("Grey cast chassis", srgb((132, 134, 138)), 0.85, 0.42)
knob_black = material("Soft black knob", (0.011, 0.011, 0.012), 0.0, 0.40, 0.25)
rubber = material("Black plastic", (0.012, 0.012, 0.012), 0.0, 0.5)
lens = material("Lamp lens", (0.02, 0.02, 0.022), 0.0, 0.08, 0.9)
glass = material("Smoked display lens", (0.0030, 0.0014, 0.0014), 0.0, 0.16, 0.8)
screw_black = material("Black oxide screw", (0.02, 0.02, 0.022), 1.0, 0.42)

# the top plate: the painted print on the top (ink matt, bare plate metallic), plain black on its edges
plate = material("Black brushed plate", srgb((15, 15, 17)), 0.9, 0.36)
nt = plate.node_tree
bsdf = nt.nodes["Principled BSDF"]
tc = nt.nodes.new("ShaderNodeTexCoord")
mp = nt.nodes.new("ShaderNodeMapping")
mp.inputs["Location"].default_value = (0.5, 0.5, 0)
mp.inputs["Scale"].default_value = (1.0 / G.PED_W, 1.0 / G.PED_L, 1)
tex = nt.nodes.new("ShaderNodeTexImage")
tex.image = bpy.data.images.load(str(OUT / "face.png"))
tex.extension = "EXTEND"
tex.interpolation = "Cubic"
mtex = nt.nodes.new("ShaderNodeTexImage")
mtex.image = bpy.data.images.load(str(OUT / "face_metal.png"))
mtex.image.colorspace_settings.name = "Non-Color"
mtex.extension = "EXTEND"
mtex.interpolation = "Cubic"
metal_amt = nt.nodes.new("ShaderNodeMath")
metal_amt.operation = "MULTIPLY"
metal_amt.inputs[1].default_value = 0.90
rough_mix = nt.nodes.new("ShaderNodeMapRange")           # ink 0.58, plate 0.34
rough_mix.inputs["To Min"].default_value = 0.58
rough_mix.inputs["To Max"].default_value = 0.34
nt.links.new(tc.outputs["Object"], mp.inputs["Vector"])
nt.links.new(mp.outputs["Vector"], tex.inputs["Vector"])
nt.links.new(mp.outputs["Vector"], mtex.inputs["Vector"])
nt.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
nt.links.new(mtex.outputs["Color"], metal_amt.inputs[0])
nt.links.new(metal_amt.outputs["Value"], bsdf.inputs["Metallic"])
nt.links.new(mtex.outputs["Color"], rough_mix.inputs["Value"])
nt.links.new(rough_mix.outputs["Result"], bsdf.inputs["Roughness"])


def finish(obj, name, mat, bevel=0.0, segments=4):
    obj.name = name
    obj.data.materials.append(mat)
    if bevel:
        mod = obj.modifiers.new("Rolled edge", "BEVEL")
        mod.width = bevel
        mod.segments = segments
        normal = obj.modifiers.new("Machined normals", "WEIGHTED_NORMAL")
        normal.keep_sharp = True
    return obj


def box(name, loc, dims, mat, bevel=0.035, segments=4):
    bpy.ops.mesh.primitive_cube_add(size=1, location=loc)
    o = bpy.context.object
    o.dimensions = dims
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return finish(o, name, mat, bevel, segments)


def cyl(name, loc, r, h, mat, rot=(0, 0, 0), bevel=0.012, n=96):
    bpy.ops.mesh.primitive_cylinder_add(vertices=n, radius=r, depth=h, location=loc, rotation=rot)
    o = bpy.context.object
    for f in o.data.polygons:
        f.use_smooth = len(f.vertices) == 4
    return finish(o, name, mat, bevel)


def knob(name, x, y, z0, R, h, ribs=44, depth=0.022, dish=False, seg=264):
    """A straight-sided soft black knob with fine grip ribs and an eased top edge. dish: the encoder's shallow cup."""
    rings = [(0.00, 0.965, 0.0), (0.025, 1.000, 0.0), (0.06, 1.000, 1.0), (0.74, 0.992, 1.0), (0.84, 0.975, 0.7),
             (0.92, 0.935, 0.3), (0.97, 0.870, 0.0), (0.995, 0.770, 0.0)]
    if dish:
        rings += [(1.000, 0.700, 0.0), (0.985, 0.560, 0.0), (0.962, 0.340, 0.0), (0.952, 0.150, 0.0)]
        top_z = 0.950
    else:
        rings += [(1.004, 0.600, 0.0), (1.008, 0.300, 0.0)]
        top_z = 1.010
    bm = bmesh.new()
    loops = []
    for zf, rf, fl in rings:
        loop = []
        for i in range(seg):
            a = i * math.tau / seg
            rib = 1.0 - depth * fl * (0.5 - 0.5 * math.cos(ribs * a))
            r = R * rf * rib
            loop.append(bm.verts.new((r * math.cos(a), r * math.sin(a), zf * h)))
        loops.append(loop)
    for la, lb in zip(loops, loops[1:]):
        for i in range(seg):
            j = (i + 1) % seg
            bm.faces.new((la[i], la[j], lb[j], lb[i]))
    top = bm.verts.new((0, 0, top_z * h))
    for i in range(seg):
        bm.faces.new((loops[-1][i], loops[-1][(i + 1) % seg], top))
    bm.faces.new(list(reversed(loops[0])))
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    for f in me.polygons:
        f.use_smooth = True
    o = bpy.data.objects.new(name, me)
    o.location = (x, y, z0)
    scene.collection.objects.link(o)
    me.materials.append(knob_black)
    return o


H = G.PED_H
U = G.UNIT
box("Cast chassis", (0, 0, H / 2), (G.PED_W, G.PED_L, H), cast, 0.11, 10)
box("Base plate", (0, 0, 0.012), (G.PED_W - 0.03, G.PED_L - 0.03, 0.05), rubber, 0.01)
PT = H + 0.020                                             # the plate's top surface
box("Top plate", (0, 0, H + 0.004), (G.PED_W - 2 * G.RIM * U, G.PED_L - 2 * G.RIM * U, 0.032), plate, 0.010, 3)

# the display lens: a smoked strip right across the plate, a hair proud of it
d0 = G.DISP
lx, ly = G.model_xy((d0[0] + d0[2]) / 2.0, (d0[1] + d0[3]) / 2.0)
LT = PT + 0.022
box("Display lens", (lx, ly, PT + 0.006), ((d0[2] - d0[0]) * U, (d0[3] - d0[1]) * U, 0.032), glass, 0.010, 4)

anchors = {}
for name, (u, v) in G.KNOBS.items():
    row = 1 if name in G.ROW1 else 2
    KR = G.KNOB_R[row] * U
    KH = 0.50 if row == 1 else 0.47
    x, y = G.model_xy(u, v)
    cyl("Pot nut", (x, y, PT + 0.010), KR * 0.62, 0.020, nickel, bevel=0.004, n=6)
    knob("Knob " + name, x, y, PT + 0.022, KR, KH)
    top = PT + 0.022 + 1.008 * KH
    anchors[name] = dict(c=(x, y, top), ex=(x + KR, y, top), ey=(x, y + KR, top), ez=(x, y, top - KR))
ex_, ey_ = G.model_xy(*G.ENCODER)
ER = G.ENC_R * U
EH = 0.40
cyl("Encoder collar", (ex_, ey_, PT + 0.012), ER * 1.07, 0.024, rubber, bevel=0.006)
knob("Algorithm encoder", ex_, ey_, PT + 0.024, ER, EH, ribs=52, depth=0.03, dish=True)
etop = PT + 0.024 + 0.975 * EH
anchors_enc = dict(c=(ex_, ey_, etop), ex=(ex_ + ER, ey_, etop), ey=(ex_, ey_ + ER, etop), ez=(ex_, ey_, etop - ER))

# footswitches: washer, hex nut, threaded bushing, the plunger
FSX = {}
for name, (u, v) in G.FS.items():
    fx, fy = G.model_xy(u, v)
    FSX[name] = (fx, fy)
    cyl("Switch washer", (fx, fy, PT + 0.010), 0.335, 0.020, nickel, bevel=0.004)
    o = cyl("Switch nut", (fx, fy, PT + 0.056), 0.305, 0.072, chrome, bevel=0.013, n=6)
    o.rotation_euler = (0, 0, math.radians(21))
    cyl("Switch bushing", (fx, fy, PT + 0.135), 0.232, 0.11, chrome, bevel=0.012)
    cyl("Switch plunger", (fx, fy, PT + 0.262), 0.188, 0.20, satin, bevel=0.050)

# the two lamps: dark glass lenses in chrome bezels (the lit state is drawn by the skin)
LAMP = {}
for name, (u, v) in G.LEDS.items():
    px_, py_ = G.model_xy(u, v)
    LAMP[name] = (px_, py_)
    cyl("Lamp bezel", (px_, py_, PT + 0.012), (G.LED_R + 1.5) * U, 0.024, chrome, bevel=0.007, n=48)
    cyl("Lamp lens", (px_, py_, PT + 0.026), G.LED_R * U, 0.030, lens, bevel=0.012, n=48)

# four black screws holding the plate
for u, v in G.SCREWS:
    sx, sy = G.model_xy(u, v)
    cyl("Plate screw", (sx, sy, PT + 0.012), 0.062, 0.026, screw_black, bevel=0.008, n=40)
    cyl("Screw socket", (sx, sy, PT + 0.0262), 0.030, 0.002, rubber, bevel=0, n=6)

# the jacks along the back wall (they peek over the back edge)
for k in range(6):
    jx = (-2.55, -1.75, -0.95, -0.15, 1.45, 2.25)[k]
    rot = (math.pi / 2, 0, 0)
    cyl("Jack nut", (jx, G.PED_L / 2 + 0.03, 0.80), 0.215, 0.05, nickel, rot, bevel=0.012, n=6)
    cyl("Jack sleeve", (jx, G.PED_L / 2 + 0.09, 0.80), 0.155, 0.09, nickel, rot, bevel=0.012)


def area(name, loc, power, color, size, height, aim=(0, 0, 1.0)):
    bpy.ops.object.light_add(type="AREA", location=loc)
    ob = bpy.context.object
    ob.name = name
    ob.rotation_euler = (Vector(aim) - ob.location).to_track_quat("-Z", "Y").to_euler()
    ob.data.energy = power
    ob.data.color = color
    ob.data.shape = "RECTANGLE"
    ob.data.size = size
    ob.data.size_y = height


area("Key softbox", (-8.6, 3.0, 11), 2300, (1.0, 0.96, 0.90), 8, 6)
area("Front fill", (1.5, -10, 6.5), 620, (1.0, 0.96, 0.92), 10, 3)
area("Right edge", (10, 1, 5.5), 620, (0.80, 0.88, 1.0), 4, 7)
area("Back strip", (0, 10, 6.5), 760, (1.0, 0.88, 0.74), 12, 1.4)

# camera: in front of and above the pedal, the pedal framed on the upper left of the screen
TILT = math.radians(21)
DIST = 29.05                        # 95 % of the 0.2.1 size: wood shows all round
target = Vector((0, 0.0, H * 0.60))
bpy.ops.object.camera_add(location=target + Vector((0, -math.sin(TILT) * DIST, math.cos(TILT) * DIST)))
cam = bpy.context.object
cam.rotation_euler = (target - cam.location).to_track_quat("-Z", "Y").to_euler()
cam.data.type = "PERSP"
cam.data.lens = 55.5
cam.data.shift_x = 0.2689
cam.data.shift_y = -0.0940
scene.camera = cam

# the desk: an oiled butcher-block top (tools/desk_wood.py, 192 px per inch). Under the pedal it is the shadow catcher, so
# the plate carries the pedal's real shadow; with --desk it is rendered by itself, as the page background.
TABLE_W, TABLE_H = 19.2, 10.67          # a little over 18 x 10 in: this wide shot sees more than 18 in of desk
wood = bpy.data.materials.new("Butcher block")
wood.use_nodes = True
wn = wood.node_tree
wb = wn.nodes["Principled BSDF"]
wtc = wn.nodes.new("ShaderNodeTexCoord")
wmp = wn.nodes.new("ShaderNodeMapping")
wmp.inputs["Location"].default_value = (0.5, 0.5, 0)      # centred on the view below
wmp.inputs["Scale"].default_value = (1.0 / TABLE_W, 1.0 / TABLE_H, 1)
wn.links.new(wtc.outputs["Object"], wmp.inputs["Vector"])
imgs = []
for fn in ("desk_albedo.png", "desk_height.png"):
    t = wn.nodes.new("ShaderNodeTexImage")
    t.image = bpy.data.images.load(str(OUT / fn))
    t.interpolation = "Cubic"
    wn.links.new(wmp.outputs["Vector"], t.inputs["Vector"])
    imgs.append(t)
imgs[1].image.colorspace_settings.name = "Non-Color"
wbump = wn.nodes.new("ShaderNodeBump")
wbump.inputs["Strength"].default_value = 0.22
wbump.inputs["Distance"].default_value = 0.012
wrough = wn.nodes.new("ShaderNodeMapRange")       # pores and seams stay matt, the sanded wood takes the oil
wrough.inputs["To Min"].default_value = 0.68
wrough.inputs["To Max"].default_value = 0.50
wn.links.new(imgs[0].outputs["Color"], wb.inputs["Base Color"])
wn.links.new(imgs[1].outputs["Color"], wbump.inputs["Height"])
wn.links.new(wbump.outputs["Normal"], wb.inputs["Normal"])
wn.links.new(imgs[1].outputs["Color"], wrough.inputs["Value"])
wn.links.new(wrough.outputs["Result"], wb.inputs["Roughness"])
wb.inputs["Coat Weight"].default_value = 0.10
wb.inputs["Coat Roughness"].default_value = 0.34
bpy.ops.mesh.primitive_plane_add(size=80, location=(0, 0, 0))
desk_ob = bpy.context.object
desk_ob.name = "Desk"
desk_ob.data.materials.append(wood)
desk_ob.is_shadow_catcher = not DESK

bpy.context.view_layer.update()
_ray = cam.matrix_world.to_3x3() @ (sum((Vector(c) for c in cam.data.view_frame(scene=scene)), Vector()) / 4.0)
_hit = cam.location + _ray * (-cam.location.z / _ray.z)            # where the middle of the picture meets the table
wmp.inputs["Location"].default_value = (0.5 - _hit.x / TABLE_W, 0.5 - _hit.y / TABLE_H, 0)


def pixel(pos):
    v = world_to_camera_view(scene, cam, Vector(pos))
    return [round(SW * v.x, 2), round(SH * (1 - v.y), 2)]


def face_px(u, v, z):
    x, y = G.model_xy(u, v)
    return pixel((x, y, z))


layout = {"knobs": {k: {n: pixel(p) for n, p in d.items()} for k, d in anchors.items()}}
layout["encoder"] = {n: pixel(p) for n, p in anchors_enc.items()}
layout["leds"] = {}
for name, (px_, py_) in LAMP.items():
    layout["leds"][name] = dict(c=pixel((px_, py_, PT + 0.04)), ex=pixel((px_ + G.LED_R * U, py_, PT + 0.04)),
                                ey=pixel((px_, py_ + G.LED_R * U, PT + 0.04)))
layout["footswitch"] = {}
for name, (fx, fy) in FSX.items():
    layout["footswitch"][name] = dict(c=pixel((fx, fy, PT + 0.23)), top=pixel((fx, fy + 0.34, PT + 0.37)), bottom=pixel((fx, fy - 0.35, PT)),
                                      left=pixel((fx - 0.38, fy, PT + 0.1)), right=pixel((fx + 0.38, fy, PT + 0.1)))
t0 = G.DISP_TEXT
layout["display"] = {"lens": [face_px(d0[0], d0[1], LT), face_px(d0[2], d0[1], LT), face_px(d0[2], d0[3], LT), face_px(d0[0], d0[3], LT)],
                     "text": [face_px(t0[0], t0[1], LT), face_px(t0[2], t0[1], LT), face_px(t0[2], t0[3], LT), face_px(t0[0], t0[3], LT)]}
corners = [pixel((sx * G.PED_W / 2, sy * G.PED_L / 2, z)) for sx in (-1, 1) for sy in (-1, 1) for z in (0, H)]
layout["box"] = [min(c[0] for c in corners), min(c[1] for c in corners), max(c[0] for c in corners), max(c[1] for c in corners)]
if not (DRY or DESK):
    (OUT / "anchors.json").write_text(json.dumps(layout, indent=1) + "\n")
print("box on screen:", layout["box"])
if DRY:
    print("BOX", layout["box"])
    sys.exit(0)
if DESK:
    for o in scene.objects:
        if o.type == "MESH" and o is not desk_ob:
            o.hide_render = True
    scene.render.filepath = str(OUT / ("desk_draft.png" if DRAFT else "desk.png"))
    bpy.ops.render.render(write_still=True)
    sys.exit(0)
scene.render.filepath = str(OUT / ("pedal_draft.png" if DRAFT else "pedal.png"))
bpy.ops.render.render(write_still=True)
