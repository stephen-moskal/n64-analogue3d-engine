# Showcase 2, the shrine valley: the grey-box of stage E0 (docs/SHOWCASE2.md).
#
# Builds the valley from blocks, renders three views and prints the triangle
# counts the concept's budget sheet quotes. It is a sketch for a decision, not
# an asset: nothing here is exported to the ROM.
#
#   blender --background --factory-startup --python assets/blender/showcase2_greybox.py -- --out docs/images
#
# (with BLENDER_USER_SCRIPTS and BLENDER_USER_CONFIG set to folders of the
# run's own, as for every batch run: docs/BLENDER_SETUP.md)
#
# Units: 1 Blender unit = 64 engine units (MODEL_SCALE), Z up, the valley
# runs up +Y from its mouth (y = 0) to the shrine platform (y = 60..84).
# Output: showcase2-greybox-{approach,overlook,map}.png, 640 x 480, and
# rows "GREYBOX,<kind>,<objects>,<triangles>" / "GREYBOX_CHUNK,..." on stdout.

import bpy, bmesh, math, random, sys, os
from mathutils import Vector

argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
# Absolute: Blender resolves a relative render path against the drive's root,
# not the working directory
out_dir = os.path.abspath(argv[argv.index("--out") + 1] if "--out" in argv else ".")
save_path = argv[argv.index("--save") + 1] if "--save" in argv else None

CHUNK = 8.0          # a chunk is a grid cell of 8 units (512 engine units)

# ---------------------------------------------------------------- scene
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
kinds = {}           # kind -> list of objects

def material(name, rgb, emit=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes.get("Principled BSDF")
    b.inputs["Base Color"].default_value = (*rgb, 1.0)
    b.inputs["Roughness"].default_value = 0.9
    if emit > 0.0:
        b.inputs["Emission Color"].default_value = (*rgb, 1.0)
        b.inputs["Emission Strength"].default_value = emit
    return m

M_GROUND = material("ground", (0.20, 0.26, 0.16))
M_PATH   = material("path",   (0.42, 0.38, 0.30))
M_STONE  = material("stone",  (0.46, 0.46, 0.48))
M_WOOD   = material("wood",   (0.55, 0.16, 0.10))
M_ROOF   = material("roof",   (0.16, 0.18, 0.22))
M_PINE   = material("pine",   (0.08, 0.20, 0.12))
M_BARK   = material("bark",   (0.22, 0.15, 0.10))
M_GLOW   = material("glow",   (1.00, 0.62, 0.25), emit=6.0)
M_RELIC  = material("relic",  (0.25, 0.75, 0.85), emit=2.0)
M_RIDGE  = material("ridge",  (0.30, 0.32, 0.42))

def add(kind, name, verts, faces, mat):
    me = bpy.data.meshes.new(name)
    me.from_pydata([tuple(v) for v in verts], [], faces)
    me.materials.append(mat)
    me.update()
    ob = bpy.data.objects.new(name, me)
    scene.collection.objects.link(ob)
    kinds.setdefault(kind, []).append(ob)
    return ob

def box(kind, name, lo, hi, mat):
    x0, y0, z0 = lo; x1, y1, z1 = hi
    v = [(x0,y0,z0),(x1,y0,z0),(x1,y1,z0),(x0,y1,z0),(x0,y0,z1),(x1,y0,z1),(x1,y1,z1),(x0,y1,z1)]
    f = [(0,3,2,1),(4,5,6,7),(0,1,5,4),(1,2,6,5),(2,3,7,6),(3,0,4,7)]
    return add(kind, name, v, f, mat)

def quad(kind, name, a, b, c, d, mat):
    return add(kind, name, [a, b, c, d], [(0, 1, 2, 3)], mat)

def cone(kind, name, base, radius, height, sides, mat):
    bx, by, bz = base
    v = [(bx + radius * math.cos(2 * math.pi * i / sides), by + radius * math.sin(2 * math.pi * i / sides), bz) for i in range(sides)]
    v.append((bx, by, bz + height))
    f = [(i, (i + 1) % sides, sides) for i in range(sides)]
    return add(kind, name, v, f, mat)

# ---------------------------------------------------------------- the valley
HALF_W = 24.0                      # the valley floor's half width
LEVEL = [(0.0, 28.0, 0.0), (34.0, 54.0, 3.0), (60.0, 84.0, 6.0)]   # y from, y to, height

# Terraces: the ground of each level in 8-unit strips (so chunks are honest),
# a path down the middle, a retaining wall where a level ends
for n, (y0, y1, z) in enumerate(LEVEL):
    y = y0
    while y < y1 - 0.01:
        ye = min(y + CHUNK, y1)
        for x0 in (-HALF_W, -16.0, -8.0, 2.0, 8.0, 16.0):
            x1 = {-HALF_W: -16.0, -16.0: -8.0, -8.0: -2.0, 2.0: 8.0, 8.0: 16.0, 16.0: HALF_W}[x0]
            quad("ground", f"ground{n}", (x0, y, z), (x1, y, z), (x1, ye, z), (x0, ye, z), M_GROUND)
        quad("path", f"path{n}", (-2.0, y, z + 0.02), (2.0, y, z + 0.02), (2.0, ye, z + 0.02), (-2.0, ye, z + 0.02), M_PATH)
        y = ye
    if n > 0:                      # the wall below this level, left and right of the stairs
        zb = LEVEL[n - 1][2]
        for x0, x1 in ((-HALF_W, -2.0), (2.0, HALF_W)):
            box("wall", f"wall{n}", (x0, y0 - 0.6, zb), (x1, y0, z), M_STONE)

# Stairs: two flights of twelve steps (a tread and a riser each, and cheeks)
for n in (1, 2):
    y_top, z_top = LEVEL[n][0], LEVEL[n][2]
    z_bot = LEVEL[n - 1][2]
    steps = 12
    run = (y_top - LEVEL[n - 1][1]) / steps
    rise = (z_top - z_bot) / steps
    for s in range(steps):
        ya = LEVEL[n - 1][1] + s * run
        za = z_bot + s * rise
        quad("stairs", f"riser{n}", (-2, ya, za), (2, ya, za), (2, ya, za + rise), (-2, ya, za + rise), M_STONE)
        quad("stairs", f"tread{n}", (-2, ya, za + rise), (2, ya, za + rise), (2, ya + run, za + rise), (-2, ya + run, za + rise), M_STONE)
    for x0, x1 in ((-2.6, -2.0), (2.0, 2.6)):
        box("stairs", f"cheek{n}", (x0, LEVEL[n - 1][1], z_bot), (x1, y_top, z_top + 0.4), M_STONE)

# The gate at the valley's mouth: two posts, a lintel and a tie beam
for x in (-2.6, 2.6):
    box("gate", "gate_post", (x - 0.3, 7.7, 0.0), (x + 0.3, 8.3, 5.2), M_WOOD)
box("gate", "gate_lintel", (-3.8, 7.6, 5.2), (3.8, 8.4, 5.8), M_WOOD)
box("gate", "gate_tie", (-3.0, 7.8, 4.1), (3.0, 8.2, 4.5), M_WOOD)

# Lanterns in pairs along the path: a base, a lit box, a cap (16 lanterns)
for y, z in ((12, 0), (18, 0), (24, 0), (38, 3), (44, 3), (50, 3), (63, 6), (67, 6)):
    for x in (-2.9, 2.9):
        box("lantern", "lantern_base", (x - 0.22, y - 0.22, z), (x + 0.22, y + 0.22, z + 1.0), M_STONE)
        box("lantern", "lantern_glow", (x - 0.28, y - 0.28, z + 1.0), (x + 0.28, y + 0.28, z + 1.45), M_GLOW)
        cone("lantern", "lantern_cap", (x, y, z + 1.45), 0.5, 0.4, 4, M_STONE)

# The shrine: a plinth, four posts, a roof in two tiers, the relic on a pedestal
SY = 73.0
box("shrine", "plinth", (-5.0, SY - 5.0, 6.0), (5.0, SY + 5.0, 6.5), M_STONE)
for x in (-3.6, 3.6):
    for y in (SY - 3.6, SY + 3.6):
        box("shrine", "post", (x - 0.3, y - 0.3, 6.5), (x + 0.3, y + 0.3, 10.0), M_WOOD)
cone("shrine", "roof_low", (0.0, SY, 10.0), 7.2, 1.6, 4, M_ROOF).rotation_euler[2] = math.radians(45)
cone("shrine", "roof_high", (0.0, SY, 11.2), 4.4, 2.2, 4, M_ROOF).rotation_euler[2] = math.radians(45)
for ob in kinds["shrine"][-2:]:    # the cones were built at the origin's offset: rotate about the shrine
    ob.data.transform(__import__("mathutils").Matrix.Translation((0.0, -SY, 0.0)))
    ob.location = (0.0, SY, 0.0)
box("shrine", "pedestal", (-0.6, SY - 0.6, 6.5), (0.6, SY + 0.6, 7.4), M_STONE)
box("relic", "relic", (-0.5, SY - 0.5, 7.7), (0.5, SY + 0.5, 8.7), M_RELIC)

# The slopes left and right: three strips each, rising to the valley's rim
for side in (-1, 1):
    y = 0.0
    while y < 84.0:
        ye = y + CHUNK
        lift = 0.0 if y < 31 else (3.0 if y < 57 else 6.0)
        for (xa, za), (xb, zb) in (((HALF_W, 0.0), (30.0, 4.0)), ((30.0, 4.0), (38.0, 11.0)), ((38.0, 11.0), (48.0, 15.0))):
            a = (side * xa, y, za + lift); b = (side * xb, y, zb + lift)
            c = (side * xb, ye, zb + lift); d = (side * xa, ye, za + lift)
            quad("slope", "slope", *((a, b, c, d) if side > 0 else (b, a, d, c)), M_GROUND)
        y = ye

# Pines on the slopes and the terraces' edges: a trunk and two cones each
random.seed(7)
pines = 0
for side in (-1, 1):
    for i in range(18):
        y = 4.0 + i * 4.6 + random.uniform(-1.2, 1.2)
        x = side * random.uniform(10.0, 34.0)
        lift = 0.0 if y < 31 else (3.0 if y < 57 else 6.0)
        ax = abs(x)
        z = lift + (0.0 if ax < HALF_W else (ax - HALF_W) * 4.0 / 6.0 if ax < 30 else 4.0 + (ax - 30.0) * 7.0 / 8.0)
        h = random.uniform(4.5, 7.5)
        box("pine", "trunk", (x - 0.2, y - 0.2, z), (x + 0.2, y + 0.2, z + 1.2), M_BARK)
        cone("pine", "pine_low", (x, y, z + 1.0), h * 0.32, h * 0.6, 6, M_PINE)
        cone("pine", "pine_top", (x, y, z + 1.0 + h * 0.4), h * 0.22, h * 0.6, 6, M_PINE)
        pines += 1

# Two ridges behind the shrine (the far one is the sky panorama's job in the
# engine; here it shows the silhouette)
for n, (y, zmax, w) in enumerate(((104.0, 26.0, 70.0), (124.0, 38.0, 96.0))):
    random.seed(11 + n)
    xs = [-w + i * (2 * w / 10) for i in range(11)]
    tops = [zmax * (0.55 + 0.45 * random.random()) for _ in xs]
    v = [(x, y, 0.0) for x in xs] + [(x, y, t) for x, t in zip(xs, tops)]
    f = [(i, i + 1, 11 + i + 1, 11 + i) for i in range(10)]
    add("ridge", f"ridge{n}", v, f, M_RIDGE)

# ---------------------------------------------------------------- counts
def tris(ob):
    return sum(len(p.vertices) - 2 for p in ob.data.polygons)

total = 0
for kind in sorted(kinds):
    t = sum(tris(o) for o in kinds[kind])
    total += t
    print(f"GREYBOX,{kind},{len(kinds[kind])},{t}")
print(f"GREYBOX,total,{sum(len(v) for v in kinds.values())},{total}")
print(f"GREYBOX_PINES,{pines}")

cells = {}
for kind, obs in kinds.items():
    if kind == "ridge":
        continue
    for o in obs:
        c = sum((o.matrix_world @ Vector(co) for co in o.bound_box), Vector()) / 8.0
        key = (math.floor(c.x / CHUNK), math.floor(c.y / CHUNK))
        cells[key] = cells.get(key, 0) + tris(o)
sizes = sorted(cells.values())
print(f"GREYBOX_CHUNK,cells={len(sizes)},min={sizes[0]},median={sizes[len(sizes) // 2]},max={sizes[-1]},over150={sum(1 for s in sizes if s > 150)}")

# ---------------------------------------------------------------- light and views
world = bpy.data.worlds.new("dusk")
world.use_nodes = True
world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.30, 0.24, 0.42, 1.0)
world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.55
scene.world = world

sun = bpy.data.objects.new("sun", bpy.data.lights.new("sun", "SUN"))
sun.data.energy = 3.0
sun.data.color = (1.0, 0.62, 0.38)
sun.rotation_euler = (math.radians(68), 0.0, math.radians(-118))     # low, from the valley's left
scene.collection.objects.link(sun)

cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
scene.collection.objects.link(cam)
scene.camera = cam

def look(pos, target, ortho=None):
    cam.location = pos
    d = Vector(target) - Vector(pos)
    cam.rotation_euler = d.to_track_quat("-Z", "Y").to_euler()
    if ortho:
        cam.data.type = "ORTHO"
        cam.data.ortho_scale = ortho
    else:
        cam.data.type = "PERSP"
        cam.data.sensor_fit = "VERTICAL"
        cam.data.angle_y = math.radians(60)        # the engine's vertical field of view
    cam.data.clip_start = 0.3
    cam.data.clip_end = 400.0

scene.render.engine = "CYCLES"
scene.cycles.device = "CPU"
scene.cycles.samples = 48
scene.cycles.use_denoising = False
scene.render.resolution_x = 640
scene.render.resolution_y = 480
scene.render.resolution_percentage = 100
scene.render.image_settings.file_format = "PNG"
scene.view_settings.view_transform = "Standard"

views = (
    ("approach", (0.0, -7.0, 2.4), (0.0, 34.0, 5.0), None),
    ("overlook", (9.0, 92.0, 15.0), (-1.0, 34.0, 1.0), None),
    ("map",      (0.0, 46.0, 200.0), (0.0, 46.0, 0.0), 124.0),
)
os.makedirs(out_dir, exist_ok=True)
for name, pos, target, ortho in views:
    look(pos, target, ortho)
    if ortho:
        cam.rotation_euler = (0.0, 0.0, 0.0)       # straight down, +Y up the picture
    scene.render.filepath = os.path.join(out_dir, f"showcase2-greybox-{name}.png")
    bpy.ops.render.render(write_still=True)
    print(f"GREYBOX_VIEW,{name},{scene.render.filepath}")

if save_path:
    bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(save_path), compress=True)
