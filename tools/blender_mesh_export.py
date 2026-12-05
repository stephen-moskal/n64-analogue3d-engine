"""Export a Blender mesh object for the engine's Mesh (docs/BLENDER_MCP.md): as C builder
code (mode "c", the default) or as a runtime mesh source, assets/meshes/<name>.json
(mode "json"), which `make` builds into rom:/meshes/<name>.mesh for mesh_load().

Runs inside Blender, not in the container. Two ways to run it:

    Blender MCP: execute_blender_code with this file's text, preceded by a line such as
        EXPORT_ARGS = {"object_name": "Crate", "c_name": "crate"}
        EXPORT_ARGS = {"object_name": "Crate", "mode": "json", "name": "crate",
                       "out_path": r"C:\\path\\to\\repo\\assets\\meshes\\crate.json"}
    Command line (no running Blender needed):
        blender --background --factory-startup assets/blender/crate.blend --python tools/blender_mesh_export.py \
            -- --object Crate --c-name crate --out build/crate_mesh.c
        blender --background --factory-startup assets/blender/crate.blend --python tools/blender_mesh_export.py \
            -- --object Crate --json --name crate --out assets/meshes/crate.json

Outside Blender the module imports (bpy is optional) so `python3 -m py_compile` checks it;
n64_export() then only returns an error.

C mode
------
The C follows docs/EXTENDING.md "Add a mesh": vertex, index and group tables plus
`<c_name>_build(Mesh *)`, which calls mesh_init, mesh_add_material, one
mesh_begin_group/mesh_end_group per face group, and mesh_finalize.

Conversions:
- Axes: Blender is Z-up, the engine Y-up (both right-handed): (x, y, z) -> (x, z, -y).
  A rotation, so Blender's counter-clockwise front faces stay counter-clockwise.
- Coordinates are the object's local (mesh) space times `scale`, modifiers applied;
  the SceneObject transform places and sizes the mesh in the engine.
- Normals are face normals (the engine shades flat). Faces are grouped per material
  and plane, so each group is planar (culled and lit once); if that needs more than
  16 groups, one curved group per material instead (culled and lit per triangle).
- UVs become texels of a `tex_size` sprite (default 32), V flipped: (u*S, (1-v)*S).
- Material colour: the Principled BSDF Base Color (sRGB bytes), else the viewport
  display colour. A Base Color fed by an Image Texture makes the material
  MATERIAL_TEXTURED with slot `<C_NAME>_SLOT_<IMAGE>`, which the caller #defines.

`result` (the dict the MCP returns) holds "c" (the source), "stats" and "warnings";
"errors" lists limit violations (512 vertices, 1024 indices, 8 materials, 16 groups).

JSON mode
---------
Writes the source format of docs/MESH_SYSTEM.md "Runtime meshes"; tools/mesh_build.py,
not this exporter, enforces the engine's rules when `make` builds it. Arguments:
`object_name`, `name` (the mesh name, default the object's name as an identifier),
`scale`, `out_path` (write the file there; nothing is written when there are errors).
- Axes, local space and scale as in C mode.
- Normals: smooth-shaded faces use Blender's corner normals (`mesh.corner_normals`, so
  sharp edges and custom normals are kept); flat faces keep their face normal. A material
  with any smooth face gets "shading": "smooth" (a warning if it mixes both).
- Groups: flat faces per material and plane, so each group is planar; smooth faces one
  group per material. Over 16 groups: one group per material, as in C mode. A group of
  more than 32 vertices is reported as a warning with the number of groups
  mesh_build.py will split it into (the tool splits, not the exporter).
- Texture coordinates in texels of the material's own image, width and height apiece
  (non-square allowed), V flipped: (u*W, (1-v)*H). An image over 4 KB of TMEM as RGBA16
  (rows padded to 8 bytes: ceil(W*2/8)*8*H > 4096) or with a side over 256 is an error.
  The texture name is the image file's base name, which must be a sprite in
  assets/<name>.png. Denormal numbers are written as 0 (the VR4300 traps on them).
- alpha_cutout, textured materials only: an Image Texture's Alpha wired into the BSDF's
  Alpha; before Blender 4.2 also the blend mode Alpha Clip or Alpha Hashed (4.2+ keeps
  blend_method only as a deprecated property that reads HASHED for every Dithered
  material, so it is ignored when surface_render_method exists). backface_cull: the
  material's Backface Culling setting (off by default in Blender: a warning, since the
  engine then draws both sides). Custom properties on the material override both:
  n64_alpha_cutout, n64_backface_cull (0 or 1); n64_alpha_cutout on a material without
  a texture is a warning and exports false.
- alpha (Phase 3 S8): a Blended material (surface_render_method Blended, or blend_method
  Blend before 4.2) exports the Principled BSDF's Alpha value as "alpha" 0..255; the custom
  property n64_alpha (0..255) overrides it on any material. An Alpha driven by a texture
  is a warning and exports opaque (the engine blends one opacity per material). The key
  is written only below 255.
- decal (Phase 3 S8): the custom property n64_decal = 1 on a material exports "decal": true
  (a group drawn in the decal Z mode on the surface before it, in the same plane).
- "source" records the .blend (from assets/ when it is inside the repo), the object and
  this exporter.
`result` holds "json" (the text, or "(written to <path>)"), "stats", "warnings", "errors".
"""
import json
import math
import os
import re
import struct
import sys

try:
    import bpy
except ImportError:                 # outside Blender: importable for a syntax check
    bpy = None

MESH_MAX_VERTICES = 512
MESH_MAX_INDICES = 1024
MESH_MAX_MATERIALS = 8
MESH_MAX_GROUPS = 16


def _to_engine(v):
    return (v[0], v[2], -v[1])


def _linear_to_srgb_byte(c):
    c = max(0.0, min(1.0, c))
    s = 12.92 * c if c <= 0.0031308 else 1.055 * c ** (1.0 / 2.4) - 0.055
    return int(round(s * 255.0))


def _ident(name):
    s = re.sub(r"[^0-9A-Za-z]+", "_", name).strip("_").lower()
    return s if s and not s[0].isdigit() else "m_" + s


def _material_info(mat):
    """(name, (r, g, b) bytes, image name or None)."""
    if mat is None:
        return ("(no material)", (200, 200, 200), None)
    color = mat.diffuse_color[:3]
    image = None
    tree = getattr(mat, "node_tree", None)
    if tree is not None:
        bsdf = next((n for n in tree.nodes if n.type == "BSDF_PRINCIPLED"), None)
        if bsdf is not None:
            base = bsdf.inputs.get("Base Color")
            if base is not None:
                if base.is_linked and base.links[0].from_node.type == "TEX_IMAGE":
                    img = base.links[0].from_node.image
                    image = img.name if img else None
                else:
                    color = base.default_value[:3]
    return (mat.name, tuple(_linear_to_srgb_byte(c) for c in color), image)


def _f(x):
    s = "{:.6f}".format(x + 0.0).rstrip("0")
    return (s + "0" if s.endswith(".") else s) + "f"


def n64_export(object_name=None, c_name=None, scale=1.0, tex_size=32, out_path=None,
               mode="c", name=None):
    if bpy is None:
        return {"errors": ["blender_mesh_export runs inside Blender (no bpy module here)"]}
    if mode == "json":
        return _export_json(object_name, name or c_name, scale, out_path)
    if mode != "c":
        return {"errors": ["mode {!r}: use \"c\" or \"json\"".format(mode)]}
    obj = bpy.data.objects.get(object_name) if object_name else bpy.context.active_object
    if obj is None or obj.type != "MESH":
        return {"errors": ["no mesh object named {!r} (or no active mesh object)".format(object_name)]}
    c_name = _ident(c_name or obj.name)
    warnings, errors = [], []

    depsgraph = bpy.context.evaluated_depsgraph_get()
    eval_obj = obj.evaluated_get(depsgraph)
    mesh = eval_obj.to_mesh()
    try:
        mesh.calc_loop_triangles()
        uv_layer = mesh.uv_layers.active
        slots = [s.material for s in obj.material_slots] or [None]
        tris = []   # (material slot, normal, plane d, [(pos, uv)] * 3)
        uv_out_of_range = False
        for lt in mesh.loop_triangles:
            if lt.area <= 1e-12:
                continue
            n = _to_engine(mesh.polygons[lt.polygon_index].normal)
            corners = []
            for li in lt.loops:
                p = _to_engine(mesh.vertices[mesh.loops[li].vertex_index].co * scale)
                u, v = uv_layer.data[li].uv if uv_layer else (0.0, 0.0)
                uv_out_of_range |= not (-1e-4 <= u <= 1.0001 and -1e-4 <= v <= 1.0001)
                corners.append((p, (u * tex_size, (1.0 - v) * tex_size)))
            d = sum(n[i] * corners[0][0][i] for i in range(3))
            tris.append((min(lt.material_index, len(slots) - 1), n, d, corners))
    finally:
        eval_obj.to_mesh_clear()
    if not tris:
        return {"errors": ["{!r} has no faces".format(obj.name)]}

    # Materials actually used, in slot order
    used = sorted({t[0] for t in tris})
    mat_index = {slot: i for i, slot in enumerate(used)}
    materials = [_material_info(slots[s]) for s in used]
    if len(materials) > MESH_MAX_MATERIALS:
        errors.append("{} materials (max {})".format(len(materials), MESH_MAX_MATERIALS))

    # Group per material and plane; fall back to one curved group per material
    extent = max(abs(c) for t in tris for p, _ in t[3] for c in p) or 1.0
    groups = {}
    for t in tris:
        key = (mat_index[t[0]],) + tuple(round(c, 3) for c in t[1]) + (round(t[2] / extent, 3),)
        groups.setdefault(key, []).append(t)
    planar = len(groups) <= MESH_MAX_GROUPS
    if not planar:
        warnings.append("{} planes need more than {} groups: one curved group per material "
                        "(culled and lit per triangle)".format(len(groups), MESH_MAX_GROUPS))
        groups = {}
        for t in tris:
            groups.setdefault((mat_index[t[0]],), []).append(t)
        if len(groups) > MESH_MAX_GROUPS:
            errors.append("{} groups (max {})".format(len(groups), MESH_MAX_GROUPS))

    vertices, indices, group_rows = [], [], []
    for key in sorted(groups, key=lambda k: k[0]):
        gtris = groups[key]
        if planar:   # one normal for the whole group, so mesh_analyze_group() finds it planar
            nx, ny, nz = (sum(t[1][i] for t in gtris) for i in range(3))
            ln = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
            gn = (nx / ln, ny / ln, nz / ln)
        first_v, first_i, lookup = len(vertices), len(indices), {}
        for t in gtris:
            n = gn if planar else t[1]
            for p, uv in t[3]:
                vk = tuple(round(c, 5) for c in p + n + uv)
                if vk not in lookup:
                    lookup[vk] = len(vertices)
                    vertices.append((p, n, uv))
                indices.append(lookup[vk])
        group_rows.append((key[0], first_v, len(vertices) - first_v, first_i, len(indices) - first_i))

    if len(vertices) > MESH_MAX_VERTICES:
        errors.append("{} vertices (max {})".format(len(vertices), MESH_MAX_VERTICES))
    if len(indices) > MESH_MAX_INDICES:
        errors.append("{} indices = {} triangles (max {} = {} triangles)".format(
            len(indices), len(indices) // 3, MESH_MAX_INDICES, MESH_MAX_INDICES // 3))
    if uv_out_of_range:
        warnings.append("UVs outside 0..1: the engine's sprites clamp, they do not tile")
    images = sorted({m[2] for m in materials if m[2]})
    if images and not uv_layer:
        warnings.append("textured material but no UV map")

    lo = [min(v[0][i] for v in vertices) for i in range(3)]
    hi = [max(v[0][i] for v in vertices) for i in range(3)]
    radius = max(math.sqrt(sum(c * c for c in v[0])) for v in vertices)
    upper = c_name.upper()
    slot_macro = {img: "{}_SLOT_{}".format(upper, _ident(img.rsplit(".", 1)[0]).upper()) for img in images}

    out = []
    out.append("// Generated by tools/blender_mesh_export.py from Blender object \"{}\" (mesh \"{}\")."
               .format(obj.name, obj.data.name))
    out.append("// Engine axes (Y up), counter-clockwise front faces, UVs in texels of a {0}x{0} sprite."
               .format(tex_size))
    out.append("// {} vertices, {} triangles, {} {} groups, {} material(s); local bounds "
               "({}, {}, {}) .. ({}, {}, {}), radius {:.3f}.".format(
                   len(vertices), len(indices) // 3, len(group_rows),
                   "planar" if planar else "curved", len(materials),
                   *("{:.3f}".format(c) for c in lo + hi), radius))
    for img in images:
        out.append("// {}: the slot holding rom:/{}.sprite (assets/{}.png), #define it before this code."
                   .format(slot_macro[img], _ident(img.rsplit(".", 1)[0]), _ident(img.rsplit(".", 1)[0])))
    out.append("")
    out.append("static const MeshVertex {}_vertices[{}] = {{".format(c_name, len(vertices)))
    for p, n, uv in vertices:
        out.append("    {{{{{}, {}, {}}}, {{{}, {}, {}}}, {{{}, {}}}}},".format(
            *(_f(c) for c in p + n + uv)))
    out.append("};")
    out.append("")
    out.append("static const uint16_t {}_indices[{}] = {{".format(c_name, len(indices)))
    for i in range(0, len(indices), 12):
        out.append("    " + " ".join("{},".format(x) for x in indices[i:i + 12]))
    out.append("};")
    out.append("")
    out.append("// Face groups: material, first vertex, vertex count, first index, index count")
    out.append("static const uint16_t {}_groups[{}][5] = {{".format(c_name, len(group_rows)))
    for row in group_rows:
        out.append("    {{{}, {}, {}, {}, {}}},".format(*row))
    out.append("};")
    out.append("")
    out.append("void {}_build(Mesh *mesh) {{".format(c_name))
    out.append("    mesh_init(mesh);")
    for name, rgb, img in materials:
        out.append("    mesh_add_material(mesh, (Material){{   // \"{}\"".format(name))
        if img:
            out.append("        .type = MATERIAL_TEXTURED,")
            out.append("        .texture_slot = {},".format(slot_macro[img]))
        else:
            out.append("        .type = MATERIAL_FLAT_COLOR,")
            out.append("        .texture_slot = -1,")
        out.append("        .base_color = {{{}, {}, {}}}".format(*rgb))
        out.append("    });")
    out.append("    for (int g = 0; g < {}; g++) {{".format(len(group_rows)))
    out.append("        const uint16_t *grp = {}_groups[g];".format(c_name))
    out.append("        mesh_begin_group(mesh, grp[0]);")
    out.append("        for (int v = grp[1]; v < grp[1] + grp[2]; v++)")
    out.append("            mesh_add_vertex(mesh, {}_vertices[v]);".format(c_name))
    out.append("        for (int i = grp[3]; i < grp[3] + grp[4]; i += 3)")
    out.append("            mesh_add_triangle(mesh, {0}_indices[i], {0}_indices[i + 1], {0}_indices[i + 2]);"
               .format(c_name))
    out.append("        mesh_end_group(mesh);")
    out.append("    }")
    out.append("    mesh_finalize(mesh);")
    out.append("}")
    source = "\n".join(out) + "\n"

    if out_path:
        with open(out_path, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(source)
    return {
        "c": source if not out_path else "(written to {})".format(out_path),
        "stats": {"object": obj.name, "c_name": c_name, "vertices": len(vertices),
                  "triangles": len(indices) // 3, "groups": len(group_rows), "planar": planar,
                  "materials": [{"name": m[0], "base_color": m[1], "image": m[2]} for m in materials],
                  "bounds_min": lo, "bounds_max": hi, "radius": radius},
        "warnings": warnings,
        "errors": errors,
    }


# --- JSON mode (runtime meshes, docs/MESH_SYSTEM.md "Runtime meshes") ---

MESH_GROUP_MAX_VERTS = 32


def _build_tool():
    """tools/mesh_build.py beside this file, loaded by its path: its group split and the
    engine's limits (src/render/mesh.h). None when this text runs without its file (pasted
    into Blender's text editor) or the tool is missing: then the values above are used."""
    here = globals().get("__file__")
    path = os.path.join(os.path.dirname(os.path.abspath(here)), "mesh_build.py") if here else None
    if not path or not os.path.isfile(path):
        return None
    try:
        import importlib.util
        spec = importlib.util.spec_from_file_location("n64_mesh_build", path)
        tool = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(tool)
        return tool
    except Exception:                       # an older or broken copy: estimate without it
        return None


_BUILD_TOOL = _build_tool()
if _BUILD_TOOL is not None:
    try:
        (MESH_MAX_VERTICES, MESH_MAX_INDICES, MESH_MAX_MATERIALS, MESH_MAX_GROUPS,
         MESH_GROUP_MAX_VERTS) = (_BUILD_TOOL.read_limits(_BUILD_TOOL.DEFAULT_MESH_H)[n]
                                  for n in _BUILD_TOOL.LIMIT_NAMES)
    except _BUILD_TOOL.MeshError:
        pass
TMEM_BYTES = 4096
MAX_TEXTURE_SIDE = 256
FLT_MIN = 1.1754943508222875e-38                            # the smallest normal float32
NAME_RE = re.compile(r"[A-Za-z0-9_][A-Za-z0-9_-]{0,30}")    # mesh and texture names, fullmatch (mesh_build.py)


def _tmem_bytes(w, h):
    """TMEM a w x h RGBA16 texture takes: rows padded to 8 bytes (libdragon rdpq_tex.c)."""
    return (w * 2 + 7) // 8 * 8 * h


def _material_image(mat):
    """The image of an Image Texture feeding the Principled BSDF's Base Color, or None."""
    tree = getattr(mat, "node_tree", None) if mat is not None else None
    if tree is None:
        return None
    bsdf = next((n for n in tree.nodes if n.type == "BSDF_PRINCIPLED"), None)
    base = bsdf.inputs.get("Base Color") if bsdf is not None else None
    if base is not None and base.is_linked and base.links[0].from_node.type == "TEX_IMAGE":
        return base.links[0].from_node.image
    return None


def _texture_name(img):
    """The sprite's base name: the image file's name without extension (assets/<name>.png)."""
    path = bpy.path.abspath(img.filepath) if img.filepath else ""
    base = os.path.basename(path) if path else img.name
    return re.sub(r"\.(png|PNG)(\.\d+)?$", "", base)


def _custom_flag(mat, key, default):
    """A material custom property (n64_alpha_cutout, n64_backface_cull) overrides Blender's setting."""
    if mat is not None and mat.get(key) is not None:
        return bool(mat.get(key))
    return default


def _blender_cutout(mat):
    """Whether the material is authored as a cut-out. Blender 4.2+ (EEVEE Next, which has
    surface_render_method) has no clip mode and keeps blend_method only as a deprecated
    property that reads HASHED for the default Dithered method, so there only an image's
    alpha wired into the BSDF's Alpha counts; before 4.2 Alpha Clip or Alpha Hashed too."""
    if mat is None:
        return False
    if not hasattr(mat, "surface_render_method") and getattr(mat, "blend_method", "OPAQUE") in ("CLIP", "HASHED"):
        return True
    tree = getattr(mat, "node_tree", None)
    bsdf = next((n for n in tree.nodes if n.type == "BSDF_PRINCIPLED"), None) if tree else None
    alpha = bsdf.inputs.get("Alpha") if bsdf is not None else None
    return bool(alpha is not None and alpha.is_linked and alpha.links[0].from_node.type == "TEX_IMAGE")


def _blender_blended(mat):
    """Whether the material uses alpha blending."""
    if mat is None:
        return False
    if hasattr(mat, "surface_render_method"):                   # Blender 4.2+
        return mat.surface_render_method == "BLENDED"
    return getattr(mat, "blend_method", "OPAQUE") == "BLEND"


def _blender_alpha(mat):
    """(opacity 0..255, from_texture) for the JSON's "alpha" (Phase 3 S8): the custom property
    n64_alpha (0..255) when set, else for a Blended material the Principled BSDF's Alpha value,
    else 255. The engine blends a material's constant opacity: an Alpha driven by a texture
    gives (255, True), exported opaque with a warning."""
    if mat is None:
        return 255, False
    if mat.get("n64_alpha") is not None:
        return max(0, min(255, int(round(float(mat.get("n64_alpha")))))), False
    if not _blender_blended(mat):
        return 255, False
    tree = getattr(mat, "node_tree", None)
    bsdf = next((n for n in tree.nodes if n.type == "BSDF_PRINCIPLED"), None) if tree else None
    alpha = bsdf.inputs.get("Alpha") if bsdf is not None else None
    if alpha is None:
        return 255, False
    if alpha.is_linked:
        return 255, True
    return max(0, min(255, int(round(float(alpha.default_value) * 255.0)))), False


def _json_num(x):
    """The shortest text that reads back as the same 32-bit float (the .mesh stores float32);
    a denormal is written as 0, as mesh_build.py would store it."""
    f = struct.unpack("<f", struct.pack("<f", float(x) + 0.0))[0]     # + 0.0: no negative zero
    if abs(f) < FLT_MIN:
        return "0"
    for digits in range(6, 10):
        s = "%.*g" % (digits, f)
        if struct.unpack("<f", struct.pack("<f", float(s)))[0] == f:
            return s
    return "%.9g" % f


def _json_text(name, source, materials, groups):
    """The source format, laid out like the committed assets/meshes/*.json: one vertex per line."""
    out = ["{", '  "format": "n64mesh",', '  "version": 1,', '  "name": {},'.format(json.dumps(name)),
           '  "source": {},'.format(json.dumps(source)), '  "materials": [']
    for i, m in enumerate(materials):
        out.append("    " + json.dumps(m) + ("," if i + 1 < len(materials) else ""))
    out += ["  ],", '  "groups": [']
    for gi, (mat, verts, tris) in enumerate(groups):
        out += ['    {{"material": {},'.format(mat), '     "vertices": [']
        for k, v in enumerate(verts):
            out.append("      [" + ", ".join(_json_num(c) for c in v) + "]" + ("," if k + 1 < len(verts) else ""))
        out.append("     ],")
        out.append('     "triangles": [' + ", ".join("[{}, {}, {}]".format(*t) for t in tris) + "]}" +
                   ("," if gi + 1 < len(groups) else ""))
    out += ["  ]", "}"]
    return "\n".join(out) + "\n"


def _split_parts(triangles, max_verts):
    """The cut in triangle order of one group (parts, vertices): what mesh_build.py made
    before Phase 3 S12c, and never fewer groups or vertices than its split now. Used only
    when mesh_build.py is not beside this file."""
    parts, held, total = 0, set(), 0
    for tri in triangles:
        new = set(tri) - held
        if parts == 0 or len(held) + len(new) > max_verts:
            total += len(held)
            parts, held = parts + 1, set()
            new = set(tri)
        held |= new
    return parts, total + len(held)


def _split_counts(groups):
    """Per group (parts, vertices) as tools/mesh_build.py will split the groups of the JSON
    written here, and whether that is exact: its own split (split_plan) when it is beside
    this file, else the cut in triangle order, an upper bound."""
    if _BUILD_TOOL is not None:
        plan = _BUILD_TOOL.split_plan([[i for t in g[2] for i in t] for g in groups],
                                      MESH_GROUP_MAX_VERTS, MESH_MAX_GROUPS, MESH_MAX_VERTICES)
        return [(max(p[1], 1), p[2]) for p in plan], True
    return [_split_parts(g[2], MESH_GROUP_MAX_VERTS) for g in groups], False


def _blend_source():
    path = bpy.data.filepath.replace("\\", "/")
    if not path:
        return "(unsaved)"
    i = path.rfind("/assets/")
    return path[i + 1:] if i >= 0 else os.path.basename(path)


def _export_json(object_name, name, scale, out_path):
    obj = bpy.data.objects.get(object_name) if object_name else bpy.context.active_object
    if obj is None or obj.type != "MESH":
        return {"errors": ["no mesh object named {!r} (or no active mesh object)".format(object_name)]}
    name = _ident(name or obj.name)
    warnings, errors = [], []
    if not NAME_RE.fullmatch(name):
        errors.append("mesh name {!r}: letters, digits, _ and -, at most 31 characters".format(name))

    depsgraph = bpy.context.evaluated_depsgraph_get()
    eval_obj = obj.evaluated_get(depsgraph)
    mesh = eval_obj.to_mesh()
    try:
        mesh.calc_loop_triangles()
        if hasattr(mesh, "corner_normals"):         # Blender 4.1+
            corner = mesh.corner_normals

            def corner_normal(li):
                return corner[li].vector
        else:                                       # older: split normals
            mesh.calc_normals_split()

            def corner_normal(li):
                return mesh.loops[li].normal
        uv_layer = mesh.uv_layers.active
        slots = [s.material for s in obj.material_slots] or [None]
        tris = []   # (material slot, smooth, face normal, plane d, [(pos, normal, (u, v))] * 3)
        uv_out_of_range = False
        for lt in mesh.loop_triangles:
            if lt.area <= 1e-12:
                continue
            poly = mesh.polygons[lt.polygon_index]
            smooth = bool(poly.use_smooth)
            fn = _to_engine(poly.normal)
            corners = []
            for li in lt.loops:
                p = _to_engine(mesh.vertices[mesh.loops[li].vertex_index].co * scale)
                if smooth:
                    n = _to_engine(corner_normal(li))
                    ln = math.sqrt(sum(c * c for c in n)) or 1.0
                    n = (n[0] / ln, n[1] / ln, n[2] / ln)
                else:
                    n = fn
                u, v = uv_layer.data[li].uv if uv_layer else (0.0, 0.0)
                uv_out_of_range |= not (-1e-4 <= u <= 1.0001 and -1e-4 <= v <= 1.0001)
                corners.append((p, n, (u, v)))
            d = sum(fn[i] * corners[0][0][i] for i in range(3))
            tris.append((min(lt.material_index, len(slots) - 1), smooth, fn, d, corners))
    finally:
        eval_obj.to_mesh_clear()
    if not tris:
        return {"errors": ["{!r} has no faces".format(obj.name)]}

    # Materials actually used, in slot order
    used = sorted({t[0] for t in tris})
    mat_index = {slot: i for i, slot in enumerate(used)}
    if len(used) > MESH_MAX_MATERIALS:
        errors.append("{} materials (max {})".format(len(used), MESH_MAX_MATERIALS))
    materials, tex_sizes = [], []
    for slot in used:
        mat = slots[slot]
        mname, rgb, _ = _material_info(mat)
        smooth = [t[1] for t in tris if t[0] == slot]
        if any(smooth) and not all(smooth):
            warnings.append("material {!r} has smooth and flat faces: exported as smooth, the flat faces "
                            "with their face normals".format(mname))
        entry = {"name": mname, "type": "flat"}
        img = _material_image(mat)
        size = (1, 1)
        if img is not None:
            tex = _texture_name(img)
            w, h = int(img.size[0]), int(img.size[1])
            if w <= 0 or h <= 0:
                errors.append("material {!r}: image {!r} has no pixels (missing file?)".format(mname, img.name))
            elif _tmem_bytes(w, h) > TMEM_BYTES or max(w, h) > MAX_TEXTURE_SIDE:
                errors.append("material {!r}: image {!r} is {}x{}: {} bytes of TMEM as RGBA16 (rows padded to 8 "
                              "bytes), over the {} bytes of TMEM (or a side over {})"
                              .format(mname, img.name, w, h, _tmem_bytes(w, h), TMEM_BYTES, MAX_TEXTURE_SIDE))
            if not NAME_RE.fullmatch(tex):
                errors.append("material {!r}: texture name {!r} (from the image file) must be letters, digits, "
                              "_ and -: it names assets/<name>.png".format(mname, tex))
            if not img.filepath:
                warnings.append("image {!r} has no file: save it as assets/{}.png".format(img.name, tex))
            entry = {"name": mname, "type": "textured", "texture": tex, "texture_size": [w, h]}
            size = (max(w, 1), max(h, 1))
        cull = _custom_flag(mat, "n64_backface_cull", bool(getattr(mat, "use_backface_culling", False))
                            if mat is not None else True)
        if not cull:
            warnings.append("material {!r}: Backface Culling is off, so the engine draws both sides of every face "
                            "(slower); turn it on in the material's settings, or set the custom property "
                            "n64_backface_cull = 1".format(mname))
        opacity, from_texture = _blender_alpha(mat)
        if from_texture:
            warnings.append("material {!r} blends by a texture's alpha: the engine blends a constant opacity "
                            "per material, so it is exported opaque; set the custom property n64_alpha "
                            "(0..255) for a translucent material".format(mname))
        cutout = _custom_flag(mat, "n64_alpha_cutout", _blender_cutout(mat))
        if cutout and entry["type"] != "textured":
            # A cut-out needs a texture; mesh_build.py would drop it anyway
            if mat is not None and mat.get("n64_alpha_cutout") is not None:
                warnings.append("material {!r}: n64_alpha_cutout is set, but the material has no texture: "
                                "exported without a cut-out".format(mname))
            cutout = False
        entry["base_color"] = list(rgb)
        if opacity < 255:
            entry["alpha"] = opacity                # only when translucent: opaque exports stay as they were
        entry.update({"shading": "smooth" if any(smooth) else "flat",
                      "alpha_cutout": cutout, "backface_cull": cull})
        if _custom_flag(mat, "n64_decal", False):
            entry["decal"] = True                   # only when set: other exports stay as they were
        materials.append(entry)
        tex_sizes.append(size)
    if len({m["backface_cull"] for m in materials}) > 1:
        errors.append("the materials disagree on backface culling: the engine has one flag per mesh")

    # Flat faces per material and plane (planar groups); smooth faces one group per material
    extent = max(abs(c) for t in tris for p, _, _ in t[4] for c in p) or 1.0
    groups = {}
    for t in tris:
        mi = mat_index[t[0]]
        if t[1]:
            key = (mi, "smooth")
        else:
            key = (mi, "flat") + tuple(round(c, 3) for c in t[2]) + (round(t[3] / extent, 3),)
        groups.setdefault(key, []).append(t)
    planar = len(groups) <= MESH_MAX_GROUPS
    if not planar:
        warnings.append("{} groups (flat faces per plane) is more than {}: one group per material "
                        "(culled and lit per triangle)".format(len(groups), MESH_MAX_GROUPS))
        groups = {}
        for t in tris:
            groups.setdefault((mat_index[t[0]],), []).append(t)

    out_groups, n_vertices, n_indices = [], 0, 0
    for key in sorted(groups, key=lambda k: k[0]):
        gtris = groups[key]
        mi = key[0]
        flat_group = planar and key[1] == "flat"
        if flat_group:   # one normal for the whole group, so mesh_analyze_group() finds it planar
            nx, ny, nz = (sum(t[2][i] for t in gtris) for i in range(3))
            ln = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
            gn = (nx / ln, ny / ln, nz / ln)
        w, h = tex_sizes[mi]
        verts, local_tris, lookup = [], [], {}
        for t in gtris:
            tri = []
            for p, n, (u, v) in t[4]:
                n = gn if flat_group else n
                st = (u * w, (1.0 - v) * h) if materials[mi]["type"] == "textured" else (0.0, 0.0)
                vk = tuple(round(c, 5) for c in p + n + st)
                if vk not in lookup:
                    lookup[vk] = len(verts)
                    verts.append(p + n + st)
                tri.append(lookup[vk])
            local_tris.append(tuple(tri))
        n_vertices += len(verts)
        n_indices += 3 * len(local_tris)
        out_groups.append((mi, verts, local_tris))

    # Groups over MESH_GROUP_MAX_VERTS are split by mesh_build.py, which decides whether the
    # mesh fits: these are warnings, and the JSON is written for it to say
    counts, exact = _split_counts(out_groups)
    bound = "" if exact else "at most "
    for gi, ((mi, verts, _), (parts, pverts)) in enumerate(zip(out_groups, counts)):
        if parts > 1:
            warnings.append("group {} (material {!r}) uses {} vertices, more than {}: mesh_build.py splits it "
                            "into {}{} groups ({}{} vertices)".format(gi, materials[mi]["name"], len(verts),
                                                                    MESH_GROUP_MAX_VERTS, bound, parts, bound, pverts))
    after_split = sum(c[0] for c in counts)
    split_vertices = sum(c[1] for c in counts)
    verdict = ("mesh_build.py will stop the build with this error" if exact else
               "mesh_build.py decides (its split may need fewer) and stops the build if it is so")
    if after_split > MESH_MAX_GROUPS:
        warnings.append("{}{} groups once mesh_build.py splits groups to {} vertices (max {}): {}; use fewer "
                        "materials or planes, fewer vertices in the large groups, or split the object into two "
                        "meshes".format(bound, after_split, MESH_GROUP_MAX_VERTS, MESH_MAX_GROUPS, verdict))
    if split_vertices > MESH_MAX_VERTICES:
        warnings.append("{}{} vertices{} (max {}): {}; use fewer faces or split the object into two meshes".format(
            bound, split_vertices, " once groups are split" if split_vertices != n_vertices else "",
            MESH_MAX_VERTICES, verdict))
    if n_indices > MESH_MAX_INDICES:
        errors.append("{} indices = {} triangles (max {} = {} triangles)".format(
            n_indices, n_indices // 3, MESH_MAX_INDICES, MESH_MAX_INDICES // 3))
    if uv_out_of_range and any(m["type"] == "textured" for m in materials):
        warnings.append("UVs outside 0..1: the engine's sprites clamp, they do not tile")
    if any(m["type"] == "textured" for m in materials) and not uv_layer:
        warnings.append("textured material but no UV map")

    source = {"blend": _blend_source(), "object": obj.name, "exporter": "tools/blender_mesh_export.py"}
    text = _json_text(name, source, materials, out_groups)
    written = False
    if out_path and not errors:
        with open(out_path, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(text)
        written = True
    all_pos = [v[0:3] for _, verts, _ in out_groups for v in verts]
    lo = [min(p[i] for p in all_pos) for i in range(3)]
    hi = [max(p[i] for p in all_pos) for i in range(3)]
    return {
        "json": "(written to {})".format(out_path) if written else
                ("(not written: errors)\n" if out_path else "") + text,
        "stats": {"object": obj.name, "name": name, "vertices": n_vertices, "triangles": n_indices // 3,
                  "groups": len(out_groups), "groups_after_split": after_split, "planar": planar,
                  "materials": materials, "bounds_min": lo, "bounds_max": hi},
        "warnings": warnings,
        "errors": errors,
    }


def _cli_args(argv):
    import argparse
    parser = argparse.ArgumentParser(prog="blender_mesh_export.py")
    parser.add_argument("--object", dest="object_name")
    parser.add_argument("--c-name", dest="c_name")
    parser.add_argument("--scale", type=float, default=1.0)
    parser.add_argument("--tex-size", dest="tex_size", type=int, default=32)
    parser.add_argument("--out", dest="out_path")
    parser.add_argument("--json", dest="mode", action="store_const", const="json", default="c",
                        help="write the runtime mesh source (assets/meshes/<name>.json) instead of C")
    parser.add_argument("--name", help="JSON mode: the mesh name (default: the object's name)")
    return vars(parser.parse_args(argv))


if "EXPORT_ARGS" in globals():
    result = n64_export(**EXPORT_ARGS)  # noqa: F821 (set by the MCP call)
elif "--" in sys.argv:
    result = n64_export(**_cli_args(sys.argv[sys.argv.index("--") + 1:]))
    for line in result.get("warnings", []) + result.get("errors", []):
        print("blender_mesh_export: " + line, file=sys.stderr)
    for key in ("c", "json"):
        if key in result and not result[key].startswith("(written"):
            print(result[key])
    if result.get("errors"):
        sys.exit(1)
