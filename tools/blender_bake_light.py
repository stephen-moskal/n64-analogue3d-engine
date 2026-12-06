"""Bake light into vertex colours, and light probes, in Blender (Phase 4 L1;
docs/LIGHTING.md, "Baking light" and "Light probes").

Runs inside Blender, never in the build. For the chosen mesh objects it writes a
face-corner colour attribute (Fast64's "Col" by default) from a light rig: an
ambient colour, a sky term from above and a ground term from below (by the
normal's height), suns, point lights with a range, optional shadows and ambient
occlusion (rays against the scene's own geometry), an exposure; and, with
--probes, a set of light probes over a box or at loose points, written as the
JSON tools/probe_build.py builds into rom:/probes/<name>.lpb. Then:
  - a Tiny3D model: tools/blender_model_export.py exports "Col" as the model's
    vertex colours; draw it in an unlit pass (docs/MODELS.md);
  - a CPU-path mesh (tools/blender_mesh_export.py, MSH1): that format holds no
    colour per vertex or face, only a base colour per material, and the CPU path
    lights every surface when it draws it, so baked light does not reach it;
    the attribute shows the bake in Blender, and the probes light the mesh
    (light_probe_to_light()).

    GUI:    select the objects, then Scripting > Text > Open this file > Run Script;
            to choose arguments, add a first line BAKE_ARGS = {"rig": r"...", ...}.
    MCP:    execute_blender_code with a line BAKE_ARGS = {...} followed by this
            file's text; `result` holds what it did.
    Batch:  blender --background --factory-startup <file>.blend --python tools/blender_bake_light.py -- \\
                [--rig rig.json] [--lights rig|scene|both] [--object NAME ... | --collection NAME | --all]
                [--attribute Col] [--tint ATTR] [--compare ATTR] [--ao RAYS] [--ao-distance D]
                [--no-shadows] [--occluders scene|baked] [--probes spec.json --probes-out out.json]
                [--scale 64] [--save out.blend]
            --factory-startup keeps your preferences and add-ons out of the run, and
            BLENDER_USER_CONFIG set to a folder of its own keeps the run away from your
            Blender configuration (docs/BLENDER_SETUP.md, "Batch runs"). Fast64 is not
            needed to bake.
    Self-test (outside Blender, CI):  python3 tools/blender_bake_light.py --selftest

The rig (--rig, JSON; Blender's axes and units, Z up; every key optional):

    { "ambient": [0.36, 0.35, 0.52],
      "sky":    [0.06, 0.07, 0.12],          added times max(0, n.z): light from above
      "ground": [0.0, 0.0, 0.0],             added times max(0, -n.z): light from below
      "suns":   [{"direction": [-0.70, -0.32, 0.50], "color": [1.0, 0.62, 0.40], "intensity": 0.72,
                  "shadows": true, "soft": 0.0}],          ("sun": one sun)
      "points": [{"position": [2.9, 12, 1.3], "color": [1.0, 0.56, 0.20], "intensity": 1.35,
                  "range": 9.0, "falloff": "inverse_square", "knee": 1.6, "wrap": 0.25, "shadows": false}],
      "ao":     {"rays": 0, "distance": 2.0, "strength": 1.0},
      "exposure": 1.0,
      "emissive": {"<material>": [1.0, 0.93, 0.74]},   faces of that material show the colour as it is
                                                       and cast no shadow (a lamp's glass, its light inside)
      "skip_materials": ["<material>"],                faces of these materials keep their colours
      "shadow_bias": 0.01 }

The light at a surface point with unit normal n (all colours 0..1 per channel, the
value a white surface shows; the engine's lighting space):

    ambient * ao + sky * max(0, n.z) * ao + ground * max(0, -n.z) * ao
    + sum of suns:   color * intensity * max(0, n.d) * shadow
    + sum of points: color * intensity * falloff(dist) * max(wrap, n.l) * shadow
    then times exposure, times the tint attribute (if any), clamped to 0..1

with falloff "smooth" = (1 - (d/range)^2)^2 (the CPU path's point lights) or
"inverse_square" = 1 / (1 + (d/knee)^2) up to the range (knee default range/4).
A probe gathers the same terms at its point, each light as a direction and a
colour, the sky from straight up and the ground from straight down, each
shadowed and occluded as a surface there would be: the occluded ambient comes
from the directions its rays leave open (so it lands in the key, not evenly on
every side), the sky and the ground times the open share of the upper and the
lower hemisphere. It then fits an ambient and one directional term that keep
the light's mean over all directions and the light on the side the key comes
from, the key's direction being that of the light's first moment (light_probe.h).

The colours are written so that Tiny3D's importer, which raises COLOR_0 to the
power 0.4545, puts the baked value into the model: c is stored as (c + 0.5/255)^2.2
in the linear accessor of a byte colour attribute. (A script that stores
srgb_to_linear(c), as the valley's does, gets its dark values lifted: 0.05 reaches
the console as 0.08.)
"""

import json
import math
import os
import sys
import time
import traceback

try:
    import bpy
    from mathutils import Vector
    from mathutils.bvhtree import BVHTree
except ImportError:              # outside Blender the module imports (the self-test, py_compile)
    bpy = None

PREFIX = "blender_bake_light"
ENGINE_UP = (0.0, 1.0, 0.0)     # the engine's up (Y); Blender's is Z
MODEL_SCALE_DEFAULT = 64
IMPORTER_GAMMA = 0.4545          # Tiny3D's gltf_to_t3d: COLOR_0 ** 0.4545, then * 255 truncated
LUMA = (0.30, 0.59, 0.11)        # light_probe.h's LIGHT_PROBE_LUMA_*
RIG_KEYS = {"ambient", "sky", "ground", "sun", "suns", "points", "ao", "exposure", "emissive", "skip_materials",
            "shadow_bias"}
SUN_KEYS = {"direction", "color", "intensity", "shadows", "soft", "samples"}
POINT_KEYS = {"position", "color", "intensity", "range", "falloff", "knee", "wrap", "shadows", "soft", "samples"}
AO_KEYS = {"rays", "distance", "strength"}
SPEC_KEYS = {"name", "grid", "points", "reach"}
GRID_SPEC_KEYS = {"min", "max", "count", "spacing"}


class BakeError(Exception):
    pass


def _log(msg):
    print("%s: %s" % (PREFIX, msg))


# ---- vectors (tuples: the self-test runs without Blender's mathutils) -------

def add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def scale(a, k):
    return (a[0] * k, a[1] * k, a[2] * k)


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def length(a):
    return math.sqrt(dot(a, a))


def normalised(a):
    n = length(a)
    return (a[0] / n, a[1] / n, a[2] / n) if n > 1e-12 else (0.0, 0.0, 1.0)


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def basis(n):
    """Two unit vectors that make a right-handed frame with the unit normal n."""
    t = cross((0.0, 0.0, 1.0) if abs(n[2]) < 0.9 else (1.0, 0.0, 0.0), n)
    t = normalised(t)
    return t, cross(n, t)


# ---- the rig ------------------------------------------------------------------

def _colour(v, what, where, allow_none=False):
    if v is None and allow_none:
        return None
    if not (isinstance(v, (list, tuple)) and len(v) == 3 and all(isinstance(c, (int, float)) and
                                                                 not isinstance(c, bool) and math.isfinite(c) and
                                                                 c >= 0 for c in v)):
        raise BakeError("%s: '%s' must be three numbers of 0 or more (r, g, b)" % (where, what))
    return tuple(float(c) for c in v)


def _vec(v, what, where):
    if not (isinstance(v, (list, tuple)) and len(v) == 3 and all(isinstance(c, (int, float)) and
                                                                 not isinstance(c, bool) and math.isfinite(c)
                                                                 for c in v)):
        raise BakeError("%s: '%s' must be three finite numbers" % (where, what))
    return tuple(float(c) for c in v)


def _number(d, key, default, where, lo=0.0, hi=float("inf")):
    v = d.get(key, default)
    if not (isinstance(v, (int, float)) and not isinstance(v, bool) and math.isfinite(v) and lo <= v <= hi):
        raise BakeError("%s: '%s' must be a number from %g to %g" % (where, key, lo, hi))
    return float(v)


def _keys(d, allowed, where):
    if not isinstance(d, dict):
        raise BakeError("%s: must be an object" % where)
    unknown = sorted(k for k in set(d) - allowed if not str(k).startswith("_"))
    if unknown:
        raise BakeError("%s: unknown key(s) %s (allowed: %s)" % (where, ", ".join(unknown), ", ".join(sorted(allowed))))


def parse_rig(doc, where="rig"):
    """A rig from its JSON object, with every default filled in."""
    _keys(doc, RIG_KEYS, where)
    rig = {
        "ambient": _colour(doc.get("ambient", [0.2, 0.2, 0.2]), "ambient", where),
        "sky": _colour(doc.get("sky", [0.0, 0.0, 0.0]), "sky", where),
        "ground": _colour(doc.get("ground", [0.0, 0.0, 0.0]), "ground", where),
        "exposure": _number(doc, "exposure", 1.0, where, 0.0, 16.0),
        "shadow_bias": _number(doc, "shadow_bias", 0.01, where, 0.0, 1.0),
        "suns": [], "points": [],
        "emissive": {}, "skip_materials": set(),
    }
    suns = list(doc.get("suns", []))
    if "sun" in doc:
        suns.insert(0, doc["sun"])
    for i, s in enumerate(suns):
        w = "%s: suns[%d]" % (where, i)
        _keys(s, SUN_KEYS, w)
        d = _vec(s.get("direction"), "direction", w)
        if length(d) < 1e-6:
            raise BakeError("%s: 'direction' has no length" % w)
        rig["suns"].append({
            "direction": normalised(d),
            "color": _colour(s.get("color", [1.0, 1.0, 1.0]), "color", w),
            "intensity": _number(s, "intensity", 1.0, w, 0.0, 16.0),
            "shadows": bool(s.get("shadows", True)),
            "soft": _number(s, "soft", 0.0, w, 0.0, 0.5),
            "samples": int(_number(s, "samples", 8, w, 1, 256)),
        })
    for i, p in enumerate(doc.get("points", [])):
        w = "%s: points[%d]" % (where, i)
        _keys(p, POINT_KEYS, w)
        rng = _number(p, "range", 10.0, w, 1e-6)
        falloff = p.get("falloff", "smooth")
        if falloff not in ("smooth", "inverse_square"):
            raise BakeError("%s: 'falloff' must be \"smooth\" or \"inverse_square\"" % w)
        rig["points"].append({
            "position": _vec(p.get("position"), "position", w),
            "color": _colour(p.get("color", [1.0, 1.0, 1.0]), "color", w),
            "intensity": _number(p, "intensity", 1.0, w, 0.0, 64.0),
            "range": rng,
            "falloff": falloff,
            "knee": _number(p, "knee", rng / 4.0, w, 1e-6),
            "wrap": _number(p, "wrap", 0.0, w, 0.0, 1.0),
            "shadows": bool(p.get("shadows", True)),
            "soft": _number(p, "soft", 0.0, w, 0.0, 100.0),
            "samples": int(_number(p, "samples", 8, w, 1, 256)),
        })
    ao = doc.get("ao", {})
    _keys(ao, AO_KEYS, where + ": ao")
    rig["ao"] = {"rays": int(_number(ao, "rays", 0, where + ": ao", 0, 1024)),
                 "distance": _number(ao, "distance", 2.0, where + ": ao", 1e-6),
                 "strength": _number(ao, "strength", 1.0, where + ": ao", 0.0, 1.0)}
    em = doc.get("emissive", {})
    if not isinstance(em, dict):
        raise BakeError("%s: 'emissive' must map material names to colours" % where)
    for name, c in em.items():
        rig["emissive"][str(name)] = _colour(c, "emissive: " + str(name), where)
    skip = doc.get("skip_materials", [])
    if not (isinstance(skip, list) and all(isinstance(s, str) for s in skip)):
        raise BakeError("%s: 'skip_materials' must be a list of material names" % where)
    rig["skip_materials"] = set(skip)
    return rig


def falloff(point, dist):
    """How much of a point light reaches `dist` away (0 at and past its range)."""
    r = point["range"]
    if dist >= r:
        return 0.0
    if point["falloff"] == "smooth":
        a = 1.0 - (dist / r) ** 2
        return a * a
    return 1.0 / (1.0 + (dist / point["knee"]) ** 2)


# ---- directions for rays (deterministic: the same bake every time) -----------

def _radical_inverse(i):
    b, f, r = i, 0.5, 0.0
    while b:
        if b & 1:
            r += f
        b >>= 1
        f *= 0.5
    return r


def hemisphere_dirs(n):
    """n cosine-weighted directions around +Z (Hammersley points)."""
    out = []
    for i in range(n):
        u, v = (i + 0.5) / n, _radical_inverse(i)
        r, phi = math.sqrt(u), 2.0 * math.pi * v
        out.append((r * math.cos(phi), r * math.sin(phi), math.sqrt(max(0.0, 1.0 - u))))
    return out


def sphere_dirs(n):
    """n directions spread evenly over the sphere (a Fibonacci spiral)."""
    out = []
    golden = math.pi * (3.0 - math.sqrt(5.0))
    for i in range(n):
        z = 1.0 - 2.0 * (i + 0.5) / n
        r = math.sqrt(max(0.0, 1.0 - z * z))
        out.append((r * math.cos(golden * i), r * math.sin(golden * i), z))
    return out


def disc_offsets(n):
    """n points on the unit disc (for soft shadows)."""
    out = []
    for i in range(n):
        r, phi = math.sqrt((i + 0.5) / n), 2.0 * math.pi * _radical_inverse(i + 1)
        out.append((r * math.cos(phi), r * math.sin(phi)))
    return out


# ---- the light at a surface point, and at a probe ------------------------------

class Scene:
    """What the light terms ask of the geometry: whether a segment is blocked
    (shadows), and how open a point is (ambient occlusion). `occluded(origin,
    direction, distance)` returns (blocked, back_face). Without geometry
    (the self-test) nothing is blocked."""

    def __init__(self, occluded=None):
        self.occluded = occluded or (lambda o, d, dist: (False, False))
        self.rays = 0

    def blocked(self, origin, direction, dist):
        self.rays += 1
        return self.occluded(origin, direction, dist)[0]


def _shadow(scene, origin, light_dir, dist, soft, samples):
    """The fraction of a light that reaches origin: 1 unshadowed, 0 behind something."""
    if soft <= 0.0:
        return 0.0 if scene.blocked(origin, light_dir, dist) else 1.0
    t, b = basis(light_dir)
    seen = 0
    for x, y in disc_offsets(samples):
        d = normalised(add(light_dir, add(scale(t, x * soft), scale(b, y * soft))))
        seen += 0 if scene.blocked(origin, d, dist) else 1
    return seen / samples


def _ao(scene, origin, normal, rig, dirs):
    if not dirs:
        return 1.0
    t, b = basis(normal)
    open_ = 0
    for x, y, z in dirs:
        d = add(add(scale(t, x), scale(b, y)), scale(normal, z))
        open_ += 0 if scene.blocked(origin, d, rig["ao"]["distance"]) else 1
    v = open_ / len(dirs)
    return 1.0 - rig["ao"]["strength"] * (1.0 - v)


def light_at(rig, scene, pos, normal, ao_dirs=None):
    """The colour a white surface at pos with the unit normal shows, before the
    tint, exposure included, not clamped."""
    bias = rig["shadow_bias"]
    origin = add(pos, scale(normal, bias))
    ao = _ao(scene, origin, normal, rig, ao_dirs or [])
    up, down = max(0.0, normal[2]), max(0.0, -normal[2])
    c = [ao * (rig["ambient"][i] + rig["sky"][i] * up + rig["ground"][i] * down) for i in range(3)]
    for s in rig["suns"]:
        f = dot(normal, s["direction"])
        if f <= 0.0:
            continue
        if s["shadows"]:
            f *= _shadow(scene, origin, s["direction"], 1e6, s["soft"], s["samples"])
        for i in range(3):
            c[i] += s["color"][i] * s["intensity"] * f
    for p in rig["points"]:
        to = sub(p["position"], pos)
        dist = length(to)
        a = falloff(p, dist)
        if a <= 0.0:
            continue
        l = scale(to, 1.0 / dist) if dist > 1e-9 else normal
        f = max(p["wrap"], dot(normal, l))
        if f <= 0.0:
            continue
        if p["shadows"]:
            f *= _shadow(scene, origin, l, max(0.0, dist - bias), p["soft"] / max(dist, 1e-6), p["samples"])
        for i in range(3):
            c[i] += p["color"][i] * p["intensity"] * a * f
    return tuple(v * rig["exposure"] for v in c)


def probe_sources(rig, scene, pos, sphere=None):
    """(ambient, [(direction, colour)]) of the light arriving at pos, and whether
    pos looks buried (most rays leave through back faces).

    The occluded ambient as a surface there would get it: a surface takes the
    ambient times its occlusion, the open share of the hemisphere around its
    normal (cosine-weighted). With N rays over the sphere, the occludable part
    of the ambient (strength s of it) is N sources of 4 s ambient / N, one
    along each ray that leaves open: summed as max(0, n.d) they give every
    normal its hemisphere's open share, so a probe on open ground keeps the
    full ambient from above and loses it from below, as the floor beside it
    does; the rest, (1 - s) ambient, reaches every side. The sky and the
    ground are lit from straight up and down, times the cosine-weighted open
    share of the upper and the lower hemisphere: a surface facing up or down
    there gets what a surface of the bake would."""
    hits_back = 0
    open_dirs = []
    sphere = sphere or []
    for d in sphere:
        blocked, back = scene.occluded(pos, d, rig["ao"]["distance"])
        scene.rays += 1
        hits_back += 1 if back else 0
        if not blocked:
            open_dirs.append(d)
    # The rays always look for a buried probe; they darken it only with the rig's occlusion on
    k = rig["ao"]["strength"] if (rig["ao"]["rays"] > 0 and sphere) else 0.0

    def hemi_open(axis):
        """The cosine-weighted open share of the hemisphere around the unit axis."""
        total = sum(max(0.0, dot(axis, d)) for d in sphere)
        seen = sum(max(0.0, dot(axis, d)) for d in open_dirs)
        return seen / total if total > 0 else 1.0

    amb = [rig["ambient"][i] * (1.0 - k) for i in range(3)]
    sources = []
    if k > 0.0:
        share = 4.0 * k / len(sphere)
        c = tuple(rig["ambient"][i] * share for i in range(3))
        if max(c) > 0:
            sources += [(d, c) for d in open_dirs]
    up_vis = 1.0 - k * (1.0 - hemi_open((0.0, 0.0, 1.0)))
    down_vis = 1.0 - k * (1.0 - hemi_open((0.0, 0.0, -1.0)))
    sky = tuple(rig["sky"][i] * up_vis for i in range(3))
    ground = tuple(rig["ground"][i] * down_vis for i in range(3))
    if max(sky) > 0:
        sources.append(((0.0, 0.0, 1.0), sky))
    if max(ground) > 0:
        sources.append(((0.0, 0.0, -1.0), ground))
    for s in rig["suns"]:
        f = s["intensity"]
        if s["shadows"]:
            f *= _shadow(scene, pos, s["direction"], 1e6, s["soft"], s["samples"])
        if f > 0:
            sources.append((s["direction"], tuple(s["color"][i] * f for i in range(3))))
    for p in rig["points"]:
        to = sub(p["position"], pos)
        dist = length(to)
        a = falloff(p, dist)
        if a <= 0.0 or dist < 1e-9:
            continue
        l = scale(to, 1.0 / dist)
        f = p["intensity"] * a
        if p["shadows"]:
            f *= _shadow(scene, pos, l, dist, p["soft"] / max(dist, 1e-6), p["samples"])
        if f <= 0:
            continue
        c = tuple(p["color"][i] * f for i in range(3))
        # max(wrap, n.l): the wrap's share reaches every side, the rest is directional
        for i in range(3):
            amb[i] += c[i] * p["wrap"]
        sources.append((l, tuple(v * (1.0 - p["wrap"]) for v in c)))
    e = rig["exposure"]
    buried = bool(sphere) and hits_back > len(sphere) // 2
    return [a * e for a in amb], [(d, tuple(v * e for v in c)) for d, c in sources], buried


def fit_l1(ambient, sources):
    """An ambient and one directional term (colour, unit direction) for the light
    E(n) = ambient + sum of colour * max(0, n.d): the direction is that of the
    luminance-weighted first moment (light_probe.c's), and colour and ambient
    keep the mean over all normals (ambient + colour/4 per channel) and the
    light a surface facing that direction gets. One light comes back exactly;
    lights from opposite sides cancel into ambient; light from a whole open
    hemisphere (a probe on open ground) gives a surface facing up what the
    ground beside it gets, where keeping the first moment instead (the
    runtime's blend between probes) would give it a quarter more."""
    m = [ambient[i] + sum(c[i] for _, c in sources) / 4.0 for i in range(3)]
    u = [[sum(c[i] * d[a] for d, c in sources) for a in range(3)] for i in range(3)]
    l = [LUMA[0] * u[0][a] + LUMA[1] * u[1][a] + LUMA[2] * u[2][a] for a in range(3)]
    if dot(l, l) <= 1e-10:
        return [max(0.0, v) for v in m], [0.0, 0.0, 0.0], (0.0, 0.0, 1.0)
    d = normalised(l)
    peak = [ambient[i] + sum(c[i] * max(0.0, dot(d, sd)) for sd, c in sources) for i in range(3)]
    colour = [max(0.0, 4.0 / 3.0 * (peak[i] - m[i])) for i in range(3)]
    amb = [max(0.0, m[i] - colour[i] / 4.0) for i in range(3)]
    return amb, colour, d


# ---- colours as the console gets them -------------------------------------------

def srgb_to_linear(c):
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def linear_to_srgb(c):
    return c * 12.92 if c <= 0.0031308 else 1.055 * c ** (1.0 / 2.4) - 0.055


def encode(c):
    """The linear value to store for a corner that should reach the model as c
    (0..1): the importer raises it to 0.4545 and truncates times 255."""
    c = min(1.0, max(0.0, c))
    return min(1.0, c + 0.5 / 255.0) ** (1.0 / IMPORTER_GAMMA)


def console_byte(linear):
    """What a byte colour attribute's linear value becomes in the model: Blender
    stores it as an sRGB byte, the glTF export writes that byte's linear value,
    Tiny3D's importer raises it to 0.4545 and truncates times 255."""
    byte = int(round(min(1.0, max(0.0, linear_to_srgb(min(1.0, max(0.0, linear))))) * 255.0))
    return int(min(1.0, max(0.0, srgb_to_linear(byte / 255.0) ** IMPORTER_GAMMA)) * 255.0)


# ---- probe grids: Blender's axes to the engine's -------------------------------

def to_engine(p, k):
    """A Blender point (Z up) in engine world units (Y up): (x, z, -y) * k."""
    return (p[0] * k, p[2] * k, -p[1] * k)


def to_engine_dir(d):
    return (d[0], d[2], -d[1])


def parse_spec(doc, where="probes"):
    """The probe spec: a name and a grid (Blender's min and max corners, a count or
    a spacing along each axis) or loose points (Blender coordinates)."""
    _keys(doc, SPEC_KEYS, where)
    name = doc.get("name")
    if not (isinstance(name, str) and name and all(ch.isalnum() or ch in "_-" for ch in name)):
        raise BakeError("%s: 'name' must be letters, digits, '_' and '-'" % where)
    if ("grid" in doc) == ("points" in doc):
        raise BakeError("%s: give 'grid' or 'points' (one of them)" % where)
    if "points" in doc:
        pts = doc["points"]
        if not (isinstance(pts, list) and pts):
            raise BakeError("%s: 'points' must be a list of positions" % where)
        spec = {"name": name, "points": [_vec(p, "points[%d]" % i, where) for i, p in enumerate(pts)]}
        if "reach" in doc:
            spec["reach"] = _number(doc, "reach", 0.0, where, 1e-6)     # Blender units, as the points
        return spec
    if "reach" in doc:
        raise BakeError("%s: a grid has no 'reach' (a set of points has)" % where)
    g = doc["grid"]
    _keys(g, GRID_SPEC_KEYS, where + ": grid")
    lo, hi = _vec(g.get("min"), "min", where + ": grid"), _vec(g.get("max"), "max", where + ": grid")
    if "count" in g:
        count = g["count"]
        if not (isinstance(count, list) and len(count) == 3 and all(isinstance(n, int) and n >= 1 for n in count)):
            raise BakeError("%s: grid: 'count' must be three integers of 1 or more" % where)
    else:
        sp = _number(g, "spacing", 1.0, where + ": grid", 1e-6)
        count = [max(1, int(round((hi[a] - lo[a]) / sp)) + 1) for a in range(3)]
    for a in range(3):
        if hi[a] < lo[a] or (count[a] > 1 and hi[a] == lo[a]):
            raise BakeError("%s: grid: min and max along %s" % (where, "xyz"[a]))
    return {"name": name, "min": lo, "max": hi, "count": list(count)}


def engine_grid(spec, k):
    """The engine's grid (origin, cell, count; x fastest, then y, then z) for a
    Blender box, and the Blender point of each engine probe in that order."""
    lo, hi, n = spec["min"], spec["max"], spec["count"]
    step = [(hi[a] - lo[a]) / (n[a] - 1) if n[a] > 1 else 0.0 for a in range(3)]
    count = [n[0], n[2], n[1]]
    origin = (lo[0] * k, lo[2] * k, -hi[1] * k)
    cell = (step[0] * k, step[2] * k, step[1] * k)
    points = []
    for kz in range(count[2]):
        for jy in range(count[1]):
            for ix in range(count[0]):
                points.append((lo[0] + ix * step[0], hi[1] - kz * step[1], lo[2] + jy * step[2]))
    return origin, cell, count, points


def bake_probes(rig, scene, spec, k, sphere_rays):
    """The probes of a spec as tools/probe_build.py's source (engine units and axes)."""
    sphere = sphere_dirs(sphere_rays) if sphere_rays else []
    if "points" in spec:
        blender_points = spec["points"]
    else:
        origin, cell, count, blender_points = engine_grid(spec, k)
    records, buried = [], []
    for p in blender_points:
        amb, sources, is_buried = probe_sources(rig, scene, p, sphere)
        a, c, d = fit_l1(amb, sources)
        records.append([round(v, 4) for v in list(a) + list(c)] + [round(v, 4) for v in to_engine_dir(d)])
        buried.append(is_buried)
    filled, n_buried = 0, sum(buried)
    if "points" not in spec and n_buried:
        filled = _fill_buried(records, buried, count)       # clears the flags it fills
    doc = {"format": "n64probes", "version": 1, "name": spec["name"]}
    if "points" in spec:
        doc["kind"] = "points"
        doc["points"] = [[round(v, 3) for v in to_engine(p, k)] for p in blender_points]
        if "reach" in spec:
            doc["reach"] = round(spec["reach"] * k, 3)
    else:
        doc["kind"] = "grid"
        doc["grid"] = {"origin": [round(v, 3) for v in origin], "cell": [round(v, 3) for v in cell], "count": count}
    doc["probes"] = records
    return doc, n_buried, filled


def blend_records(records):
    """The mean of probe records (engine axes: ambient, colour, direction) in the
    form light_probe.c blends them (the mean irradiance and the first moment
    per channel), fitted back. Where the neighbours' keys cancel (lit from
    opposite sides), their colour goes into the ambient, as a quarter of it
    (its mean over every side), and the key is black, from the engine's up."""
    n = float(len(records))
    m = [sum(r[i] + r[3 + i] / 4.0 for r in records) / n for i in range(3)]
    u = [[sum(r[3 + i] * r[6 + a] for r in records) / n for a in range(3)] for i in range(3)]
    l = [LUMA[0] * u[0][a] + LUMA[1] * u[1][a] + LUMA[2] * u[2][a] for a in range(3)]
    if dot(l, l) <= 1e-10:
        return [max(0.0, v) for v in m] + [0.0, 0.0, 0.0] + list(ENGINE_UP)
    d = normalised(l)
    colour = [max(0.0, dot(u[i], d)) for i in range(3)]
    return [max(0.0, m[i] - colour[i] / 4.0) for i in range(3)] + colour + list(d)


def _fill_buried(records, buried, count):
    """A probe inside geometry sees only back faces and would be black: it takes
    the mean of its open neighbours (repeated until every buried probe has some)."""
    nx, ny, nz = count
    filled, todo = 0, [i for i, b in enumerate(buried) if b]
    for _ in range(max(nx, ny, nz)):
        if not todo:
            break
        left = []
        for i in todo:
            x, y, z = i % nx, (i // nx) % ny, i // (nx * ny)
            near = []
            for dx, dy, dz in ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1)):
                a, b, c = x + dx, y + dy, z + dz
                if 0 <= a < nx and 0 <= b < ny and 0 <= c < nz and not buried[a + nx * (b + ny * c)]:
                    near.append(records[a + nx * (b + ny * c)])
            if not near:
                left.append(i)
                continue
            records[i] = [round(v, 4) for v in blend_records(near)]
            buried[i] = False
            filled += 1
        todo = left
    return filled


# ---- the self-test (no Blender) -------------------------------------------------

def selftest():
    def near(a, b, eps=1e-6):
        assert abs(a - b) <= eps, (a, b)

    # The colour chain: what is set is what the console gets, to one step
    # (below 5/255 the byte attribute's sRGB steps are coarser than the
    # importer's: 0..4 come out 0, less than one step of the 16-bit framebuffer)
    worst, worst_dark = 0, 0
    for b in range(256):
        diff = abs(console_byte(encode(b / 255.0)) - b)
        if b < 5:
            worst_dark = max(worst_dark, diff)
        else:
            worst = max(worst, diff)
    assert worst <= 1 and worst_dark <= 4, (worst, worst_dark)
    # The valley's way (srgb_to_linear) lifts the dark values
    assert console_byte(srgb_to_linear(0.05)) >= 19, console_byte(srgb_to_linear(0.05))

    # Defaults, refusals
    rig = parse_rig({})
    assert rig["ambient"] == (0.2, 0.2, 0.2) and rig["suns"] == [] and rig["ao"]["rays"] == 0
    for bad, text in (({"ambient": [1, 2]}, "ambient"), ({"glow": 1}, "unknown key"),
                      ({"sun": {"direction": [0, 0, 0]}}, "no length"),
                      ({"points": [{"position": [0, 0, 0], "falloff": "cubic"}]}, "falloff"),
                      ({"points": [{"position": [0, 0, 0], "range": 0}]}, "range"),
                      ({"ao": {"rays": -1}}, "rays"), ({"exposure": float("nan")}, "exposure")):
        try:
            parse_rig(bad)
            raise AssertionError("accepted: %r" % bad)
        except BakeError as e:
            assert text in str(e), (text, str(e))

    # Falloffs
    p = parse_rig({"points": [{"position": [0, 0, 0], "range": 4.0}]})["points"][0]
    near(falloff(p, 0.0), 1.0)
    near(falloff(p, 2.0), 0.5625)
    near(falloff(p, 4.0), 0.0)
    q = parse_rig({"points": [{"position": [0, 0, 0], "range": 9.0, "falloff": "inverse_square", "knee": 1.6}]})
    near(falloff(q["points"][0], 1.6), 0.5)

    # The valley's formula, term by term (valley_art.py's baked_colour without its shade)
    valley = parse_rig({"ambient": [0.36, 0.35, 0.52], "sky": [0.06, 0.07, 0.12],
                        "sun": {"direction": [-0.70, -0.32, 0.50], "color": [0.72, 0.4464, 0.288]},
                        "points": [{"position": [2.9, 12.0, 1.3], "color": [1.0, 0.56, 0.2], "intensity": 1.35,
                                    "range": 9.0, "falloff": "inverse_square", "knee": 1.6, "wrap": 0.25}]})
    scene = Scene()
    pos, n = (1.0, 11.0, 0.0), normalised((0.2, -0.1, 1.0))
    sd = normalised((-0.70, -0.32, 0.50))
    to = sub((2.9, 12.0, 1.3), pos)
    dist = length(to)
    expect = [0.36, 0.35, 0.52]
    for i, (sky, sun, lamp) in enumerate(zip((0.06, 0.07, 0.12), (0.72, 0.4464, 0.288), (1.0, 0.56, 0.2))):
        expect[i] += sky * n[2] + sun * max(0.0, dot(n, sd))
        expect[i] += lamp * 1.35 * max(0.25, dot(n, scale(to, 1 / dist))) / (1.0 + (dist / 1.6) ** 2)
    got = light_at(valley, scene, pos, n)
    for i in range(3):
        near(got[i], expect[i], 1e-9)
    # Shadows and occlusion through the scene's ray test
    walled = Scene(lambda o, d, dist: (d[0] < 0.0, False))      # everything toward -x is blocked
    lit = light_at(parse_rig({"ambient": [0, 0, 0], "sun": {"direction": [-1, 0, 1]}}), walled, (0, 0, 0), (0, 0, 1))
    assert lit == (0.0, 0.0, 0.0), lit
    half = light_at(parse_rig({"ambient": [1, 1, 1], "ao": {"rays": 64}}), walled, (0, 0, 0), (0, 0, 1),
                    hemisphere_dirs(64))
    near(half[0], 0.5, 0.05)

    # Directions: cosine-weighted (mean cos 2/3), the sphere's mean at its centre
    hd = hemisphere_dirs(256)
    assert all(d[2] >= 0.0 for d in hd)
    near(sum(d[2] for d in hd) / len(hd), 2.0 / 3.0, 0.01)
    sp = sphere_dirs(256)
    assert all(abs(c) < 0.02 for c in (sum(d[a] for d in sp) / 256 for a in range(3)))

    # The fit: one light comes back as it was; opposite lights become ambient
    a, c, d = fit_l1([0.1, 0.1, 0.1], [((0.0, 0.0, 1.0), (0.8, 0.6, 0.4))])
    assert all(abs(x - y) < 1e-9 for x, y in zip(a + c + list(d), [0.1] * 3 + [0.8, 0.6, 0.4, 0, 0, 1])), (a, c, d)
    a, c, d = fit_l1([0.1, 0.1, 0.1], [((1.0, 0.0, 0.0), (0.8, 0.8, 0.8)), ((-1.0, 0.0, 0.0), (0.8, 0.8, 0.8))])
    near(c[0], 0.0)
    near(a[0], 0.1 + 0.4)
    # A probe with the valley's rig, unoccluded: the sun, the sky and the lamp
    amb, src, buried = probe_sources(valley, scene, pos)
    assert not buried and len(src) == 3, src
    a, c, d = fit_l1(amb, src)
    assert d[2] > 0 and min(c) > 0, (a, c, d)

    # Grids: Blender's box to the engine's axes, x fastest
    spec = parse_spec({"name": "g", "grid": {"min": [-1, -2, 0], "max": [1, 2, 3], "count": [2, 3, 4]}})
    origin, cell, count, pts = engine_grid(spec, 64)
    assert count == [2, 4, 3] and origin == (-64.0, 0.0, -128.0) and cell == (128.0, 64.0, 128.0), (origin, cell, count)
    assert len(pts) == 24 and pts[0] == (-1.0, 2.0, 0.0) and pts[1] == (1.0, 2.0, 0.0) and pts[2] == (-1.0, 2.0, 1.0)
    for i, p in enumerate(pts):
        e = to_engine(p, 64)
        x, y, z = i % 2, (i // 2) % 4, i // 8
        assert e == (origin[0] + x * cell[0], origin[1] + y * cell[1], origin[2] + z * cell[2]), (i, e)
    assert parse_spec({"name": "s", "grid": {"min": [0, 0, 0], "max": [2, 4, 1], "spacing": 1}})["count"] == [3, 5, 2]
    for bad in ({"name": "x"}, {"name": "x y", "points": [[0, 0, 0]]},
                {"name": "x", "grid": {"min": [1, 0, 0], "max": [0, 1, 1], "count": [2, 2, 2]}}):
        try:
            parse_spec(bad)
            raise AssertionError("accepted: %r" % bad)
        except BakeError:
            pass
    doc, n_buried, _ = bake_probes(valley, scene, spec, 64, 0)
    assert doc["kind"] == "grid" and len(doc["probes"]) == 24 and n_buried == 0
    assert all(len(r) == 9 for r in doc["probes"])
    assert json.loads(_probe_json(doc)) == doc
    pdoc, _, _ = bake_probes(valley, scene, parse_spec({"name": "p", "points": [[0, 0, 1], [1, 2, 3]]}), 64, 0)
    assert pdoc["kind"] == "points" and pdoc["points"][1] == [64.0, 192.0, -128.0], pdoc["points"]
    assert json.loads(_probe_json(pdoc)) == pdoc
    # A buried probe takes its open neighbours' light
    recs = [[0.1 * i] * 6 + [0.0, 1.0, 0.0] for i in range(3)]
    assert _fill_buried(recs, [False, True, False], [3, 1, 1]) == 1 and abs(recs[1][0] - 0.1) < 1e-9
    # ... and where its neighbours' keys cancel: their colour into the ambient, a black key from the engine's up
    blend = blend_records([[0.1, 0.1, 0.1, 0.8, 0.8, 0.8, 1, 0, 0], [0.1, 0.1, 0.1, 0.8, 0.8, 0.8, -1, 0, 0]])
    assert all(abs(blend[i] - 0.3) < 1e-9 for i in range(3)) and blend[3:6] == [0.0] * 3 and blend[6:] == [0, 1, 0], blend
    # The occluded ambient lands in the key: a probe on open ground (everything
    # below it blocked) gives a surface facing up the full ambient, as the
    # floor beside it gets, where the whole sphere's open share gave it half
    ground = Scene(lambda o, d, dist: (d[2] < 0.0, False))
    open_rig = parse_rig({"ambient": [0.4, 0.4, 0.4], "ao": {"rays": 32, "strength": 1.0}})
    amb, src, _ = probe_sources(open_rig, ground, (0.0, 0.0, 0.0), sphere_dirs(256))
    a, c, d = fit_l1(amb, src)
    floor = light_at(open_rig, ground, (0.0, 0.0, 0.0), (0.0, 0.0, 1.0), hemisphere_dirs(256))
    assert abs(d[2] - 1.0) < 0.01 and abs((a[0] + c[0]) - floor[0]) < 0.02 * floor[0], (a, c, d, floor)
    assert abs((a[0] + c[0] / 4.0) - 0.2) < 0.01, (a, c)      # the mean: half the sphere open
    try:
        parse_spec({"name": "g", "grid": {"min": [0, 0, 0], "max": [1, 1, 1], "count": [2, 2, 2]}, "reach": 3})
        raise AssertionError("a grid with a reach")
    except BakeError:
        pass
    assert parse_spec({"name": "p", "points": [[0, 0, 0]], "reach": 2})["reach"] == 2.0
    print("blender_bake_light selftest OK")


# ---- inside Blender ----------------------------------------------------------------

def _world_ambient(scene):
    w = scene.world
    if w is None:
        return None
    tree = getattr(w, "node_tree", None)
    if tree:
        for node in tree.nodes:
            if node.type == "BACKGROUND":
                col = node.inputs["Color"].default_value
                k = node.inputs["Strength"].default_value
                return [col[0] * k, col[1] * k, col[2] * k]
    return list(w.color)


def _scene_lights(scene, warnings):
    """The scene's Blender lights as rig entries (custom properties bake_* override)."""
    rig = {"suns": [], "points": []}
    for obj in scene.objects:
        if obj.type != "LIGHT" or obj.hide_render:
            continue
        lt = obj.data
        col = list(lt.color)
        props = {k: lt[k] for k in lt.keys() if k.startswith("bake_")} if hasattr(lt, "keys") else {}
        if lt.type == "SUN":
            d = obj.matrix_world.to_3x3() @ Vector((0.0, 0.0, 1.0))
            rig["suns"].append({"direction": list(d.normalized()), "color": col,
                                "intensity": float(props.get("bake_intensity", lt.energy)),
                                "shadows": bool(props.get("bake_shadows", getattr(lt, "use_shadow", True))),
                                "soft": float(props.get("bake_soft", 0.0))})
        else:
            if lt.type != "POINT":
                warnings.append("%s: a %s light is baked as a point light (its cone or area is ignored)"
                                % (obj.name, lt.type.lower()))
            rng = props.get("bake_range")
            if rng is None:
                rng = lt.cutoff_distance if getattr(lt, "use_custom_distance", False) else 10.0
            entry = {"position": list(obj.matrix_world.translation), "color": col,
                     "intensity": float(props.get("bake_intensity", 1.0)), "range": float(rng),
                     "falloff": str(props.get("bake_falloff", "inverse_square")),
                     "wrap": float(props.get("bake_wrap", 0.0)),
                     "shadows": bool(props.get("bake_shadows", getattr(lt, "use_shadow", True))),
                     "soft": float(props.get("bake_soft", 0.0))}
            if "bake_knee" in props:
                entry["knee"] = float(props["bake_knee"])
            rig["points"].append(entry)
    amb = _world_ambient(scene)
    if amb is not None:
        rig["ambient"] = amb
    return rig


def _objects(scene, names, collection, everything):
    if names:
        missing = [n for n in names if n not in bpy.data.objects]
        if missing:
            raise BakeError("no object named %s" % ", ".join(missing))
        objs = [bpy.data.objects[n] for n in names]
    elif collection:
        coll = bpy.data.collections.get(collection)
        if coll is None:
            raise BakeError("no collection named %s" % collection)
        objs = list(coll.all_objects)
    elif everything:
        objs = [o for o in scene.objects if o.visible_get()]
    else:
        objs = list(bpy.context.selected_objects)
    objs = [o for o in objs if o.type == "MESH"]
    if not objs:
        raise BakeError("no mesh object to bake (select some, or name them: --object, --collection, --all)")
    return objs


def _occluder_tree(objs, glass):
    """One BVH of the objects' evaluated faces in world space, the faces of the
    `glass` materials (the rig's emissive ones: a lamp's panes, which its light
    sits behind) left out."""
    depsgraph = bpy.context.evaluated_depsgraph_get()
    verts, polys = [], []
    for obj in objs:
        ev = obj.evaluated_get(depsgraph)
        me = ev.to_mesh()
        mw = obj.matrix_world
        mats = [s.material.name if s.material else "" for s in obj.material_slots]
        base = len(verts)
        verts.extend(mw @ v.co for v in me.vertices)
        polys.extend(tuple(base + i for i in p.vertices) for p in me.polygons
                     if not (p.material_index < len(mats) and mats[p.material_index] in glass))
        ev.to_mesh_clear()
    return BVHTree.FromPolygons(verts, polys, epsilon=0.0) if polys else None, len(polys)


def _tree_scene(tree):
    def occluded(origin, direction, dist):
        if tree is None:
            return False, False
        d = Vector(direction)
        loc, normal, _, hit = tree.ray_cast(Vector(origin), d, dist)
        if loc is None:
            return False, False
        return True, normal.dot(d) > 0.0
    return Scene(occluded)


def _colour_attribute(me, name):
    attr = me.color_attributes.get(name)
    if attr is not None and (attr.domain != "CORNER" or attr.data_type != "BYTE_COLOR"):
        me.color_attributes.remove(attr)
        attr = None
    if attr is None:
        attr = me.color_attributes.new(name, "BYTE_COLOR", "CORNER")
    return attr


def _attribute_values(me, name):
    """A colour attribute's display values (0..1, sRGB as Blender shows them), per corner."""
    attr = me.color_attributes.get(name)
    if attr is None:
        return None
    out = []
    for i in range(len(me.loops)):
        idx = i if attr.domain == "CORNER" else me.loops[i].vertex_index
        out.append(tuple(attr.data[idx].color_srgb[:3]))
    return out


def bake_objects(objs, rig, scene_rays, attribute, tint, compare, warnings):
    """Bakes each object's corners; returns rows of statistics."""
    ao_dirs = hemisphere_dirs(rig["ao"]["rays"]) if rig["ao"]["rays"] else []
    rows = []
    for obj in objs:
        t0 = time.time()
        me = obj.data
        if obj.modifiers:
            warnings.append("%s: has modifiers: the bake lights the mesh's own corners (apply them first)" % obj.name)
        mw = obj.matrix_world
        nm = mw.to_3x3().inverted_safe().transposed()
        tints = _attribute_values(me, tint) if tint else None
        if tint and tints is None:
            warnings.append("%s: no colour attribute %s to tint with: white" % (obj.name, tint))
        mats = [s.material.name if s.material else "" for s in obj.material_slots]
        cache, out = {}, [None] * len(me.loops)
        normals = me.corner_normals
        keep = set()
        for poly in me.polygons:
            mname = mats[poly.material_index] if poly.material_index < len(mats) else ""
            for li in poly.loop_indices:
                if mname in rig["skip_materials"]:
                    keep.add(li)
                    continue
                if mname in rig["emissive"]:
                    out[li] = rig["emissive"][mname]
                    continue
                vi = me.loops[li].vertex_index
                n_world = (nm @ normals[li].vector).normalized()
                key = (vi, round(n_world.x, 4), round(n_world.y, 4), round(n_world.z, 4))
                c = cache.get(key)
                if c is None:
                    pos = mw @ me.vertices[vi].co
                    c = light_at(rig, scene_rays, tuple(pos), tuple(n_world), ao_dirs)
                    cache[key] = c
                if tints is not None:
                    c = tuple(c[i] * tints[li][i] for i in range(3))
                out[li] = tuple(min(1.0, max(0.0, v)) for v in c)
        stats = ""
        if compare:
            old = _attribute_values(me, compare)
            if old is None:
                warnings.append("%s: no colour attribute %s to compare with" % (obj.name, compare))
            else:
                diffs = []
                for li, c in enumerate(out):
                    if c is None or li in keep:
                        continue
                    for i in range(3):
                        # Both as the console gets them: the old attribute's byte through the
                        # importer, the new value as the tool stores it
                        before = console_byte(srgb_to_linear(old[li][i]))
                        diffs.append(abs(console_byte(encode(c[i])) - before))
                if diffs:
                    within = sum(1 for d in diffs if d <= 2) / len(diffs)
                    stats = ",compare=%s,mean_steps=%.2f,max_steps=%d,within2=%.1f%%" % (
                        compare, sum(diffs) / len(diffs), max(diffs), within * 100.0)
        attr = _colour_attribute(me, attribute)
        for li, c in enumerate(out):
            if c is not None:
                attr.data[li].color = [encode(c[0]), encode(c[1]), encode(c[2]), 1.0]
        me.color_attributes.active_color = attr
        try:
            me.color_attributes.render_color_index = me.color_attributes.find(attribute)
        except (AttributeError, TypeError):
            pass
        ms = (time.time() - t0) * 1000.0
        tris = sum(len(p.vertices) - 2 for p in me.polygons)
        rows.append("BAKE,%s,tris=%d,corners=%d,lit=%d,ms=%.0f%s" % (obj.name, tris, len(me.loops), len(cache), ms, stats))
    return rows


def bake(rig=None, lights=None, objects=None, collection=None, all=False, attribute="Col", tint=None,
         compare=None, ao=None, ao_distance=None, shadows=True, occluders="scene", probes=None, probes_out=None,
         scale=MODEL_SCALE_DEFAULT, probe_rays=None, save=None, **unknown):
    """Bakes; returns a dict with rows, warnings and errors (BAKE_ARGS uses the same names)."""
    if bpy is None:
        raise BakeError("runs inside Blender (the self-test: --selftest)")
    if unknown:
        raise BakeError("unknown argument(s): %s" % ", ".join(sorted(unknown)))
    result = {"rows": [], "warnings": [], "errors": [], "probes_out": None}
    t_all = time.time()
    scene = bpy.context.scene
    doc = {}
    if rig:
        with open(rig, encoding="utf-8") as fh:
            doc = json.load(fh)
    if lights is None:
        lights = "rig" if rig else "scene"          # no rig: the scene's own lights
    if lights in ("scene", "both"):
        from_scene = _scene_lights(scene, result["warnings"])
        if lights == "scene":
            doc = dict(doc, **{k: v for k, v in from_scene.items() if k not in doc or k in ("suns", "points")})
        else:
            doc = dict(doc)
            doc["suns"] = list(doc.get("suns", [])) + from_scene["suns"]
            doc["points"] = list(doc.get("points", [])) + from_scene["points"]
            doc.setdefault("ambient", from_scene.get("ambient", [0.2, 0.2, 0.2]))
    elif lights != "rig":
        raise BakeError("lights must be rig, scene or both")
    parsed = parse_rig(doc, rig or "rig")
    if ao is not None:
        parsed["ao"]["rays"] = int(ao)
    if ao_distance is not None:
        parsed["ao"]["distance"] = float(ao_distance)
    if not shadows:
        for s in parsed["suns"] + parsed["points"]:
            s["shadows"] = False
    objs = _objects(scene, objects, collection, all) if (objects or collection or all or not probes) else []
    occ = objs if occluders == "baked" else [o for o in scene.objects if o.type == "MESH" and o.visible_get()]
    t0 = time.time()
    tree, tris = _occluder_tree(occ, set(parsed["emissive"]))
    rays = _tree_scene(tree)
    result["rows"].append("BAKE,occluders,objects=%d,faces=%d,ms=%.0f" % (len(occ), tris, (time.time() - t0) * 1000))
    if objs:
        result["rows"] += bake_objects(objs, parsed, rays, attribute, tint, compare, result["warnings"])
    if probes:
        if not probes_out:
            raise BakeError("--probes needs --probes-out (<assets>/probes/<name>.json)")
        with open(probes, encoding="utf-8") as fh:
            spec = parse_spec(json.load(fh), probes)
        t0 = time.time()
        sphere = probe_rays if probe_rays is not None else max(parsed["ao"]["rays"], 32)
        out_doc, n_buried, filled = bake_probes(parsed, rays, spec, scale, sphere)
        out_doc["source"] = {"tool": "tools/blender_bake_light.py", "rig": os.path.basename(rig) if rig else None,
                             "spec": os.path.basename(probes), "scale": scale}
        if n_buried:
            result["warnings"].append("%d probe(s) inside geometry: %d took their neighbours' light" % (n_buried, filled))
        os.makedirs(os.path.dirname(os.path.abspath(probes_out)), exist_ok=True)
        with open(probes_out, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(_probe_json(out_doc))
        result["probes_out"] = probes_out
        result["rows"].append("BAKE_PROBES,%s,kind=%s,probes=%d,buried=%d,rays=%d,ms=%.0f" % (
            spec["name"], out_doc["kind"], len(out_doc["probes"]), n_buried, sphere, (time.time() - t0) * 1000))
    result["rows"].append("BAKE,total,rays=%d,ms=%.0f" % (rays.rays, (time.time() - t_all) * 1000))
    if save:
        bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(save))
        result["rows"].append("BAKE,saved,%s" % save)
    return result


def _probe_json(doc):
    """The probe file: a key per line, one probe per line, so that a diff shows which changed."""
    head = ["  %s: %s," % (json.dumps(k), json.dumps(v)) for k, v in doc.items() if k not in ("probes", "points")]
    if "points" in doc:
        head.append('  "points": [\n' + ",\n".join("    " + json.dumps(p) for p in doc["points"]) + "\n  ],")
    probes = ",\n".join("    " + json.dumps(r) for r in doc["probes"])
    return "{\n" + "\n".join(head) + '\n  "probes": [\n' + probes + "\n  ]\n}\n"


def _cli_args(argv):
    import argparse
    parser = argparse.ArgumentParser(prog="blender_bake_light.py")
    parser.add_argument("--rig", help="the light rig (JSON, Blender's axes)")
    parser.add_argument("--lights", choices=("rig", "scene", "both"),
                        help="the rig's lights, the scene's Blender lights, or both (default: rig with --rig, "
                             "else scene)")
    parser.add_argument("--object", dest="objects", action="append", help="an object to bake (repeatable)")
    parser.add_argument("--collection", help="bake every mesh of this collection")
    parser.add_argument("--all", action="store_true", help="bake every visible mesh of the scene")
    parser.add_argument("--attribute", default="Col", help="the colour attribute to write (default Col, Fast64's)")
    parser.add_argument("--tint", help="a colour attribute the light is multiplied by (painted colours)")
    parser.add_argument("--compare", help="report how far the bake is from this colour attribute")
    parser.add_argument("--ao", type=int, help="ambient-occlusion rays per corner (overrides the rig; 0 off)")
    parser.add_argument("--ao-distance", type=float, help="how far an occluder counts (Blender units)")
    parser.add_argument("--no-shadows", dest="shadows", action="store_false", help="no shadow rays")
    parser.add_argument("--occluders", choices=("scene", "baked"), default="scene",
                        help="what casts shadows and occludes: every visible mesh (default) or the baked ones")
    parser.add_argument("--probes", help="a probe spec (JSON: a name and a grid or points, Blender's axes)")
    parser.add_argument("--probes-out", help="the probe set to write (<assets>/probes/<name>.json)")
    parser.add_argument("--probe-rays", type=int, help="occlusion rays per probe (default: the AO rays, at least 32)")
    parser.add_argument("--scale", type=int, default=MODEL_SCALE_DEFAULT, help="engine units per Blender unit (64)")
    parser.add_argument("--save", help="save the .blend here afterwards")
    return vars(parser.parse_args(argv))


def _print(result):
    for line in result.get("rows", []):
        print(line)
    for line in result.get("warnings", []):
        _log("warning: " + line)
    for line in result.get("errors", []):
        _log("error: " + line)


def _main():
    if "--selftest" in sys.argv and bpy is None:
        selftest()
        return 0
    if bpy is None:
        print("%s: runs inside Blender (or --selftest)" % PREFIX)
        return 2
    try:
        if "BAKE_ARGS" in globals():
            result = bake(**BAKE_ARGS)  # noqa: F821 (set by the caller's first line)
        elif "--" in sys.argv:
            result = bake(**_cli_args(sys.argv[sys.argv.index("--") + 1:]))
        else:
            result = bake()
    except BakeError as e:
        _log("error: %s" % e)
        return 1
    _print(result)
    globals()["result"] = result
    return 1 if result["errors"] else 0


# Run as a script (Blender's --python, Run Script, or pasted with BAKE_ARGS),
# never when another script imports it for its functions
if __name__ == "__main__" or "BAKE_ARGS" in globals():
    try:
        status = _main()
    except SystemExit:
        raise
    except Exception:                             # noqa: BLE001 (batch: a non-zero exit, not a hang)
        traceback.print_exc()
        status = 2
    if bpy is None or bpy.app.background:
        if status:
            sys.exit(status)
