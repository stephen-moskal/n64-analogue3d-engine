"""Export Blender objects with Fast64 materials as a .glb for the engine's Tiny3D path
(docs/ASSET_PIPELINE.md, docs/BLENDER_SETUP.md): <game>/assets/models/<name>.glb, which
`make` turns into rom:/models/<name>.t3dm (tools/model_check.py, then Tiny3D's gltf_to_t3d).

Runs inside Blender with Fast64 installed, never in the build. Three ways to run it:

    GUI:    Scripting workspace > Text > Open this file > Run Script: exports the
            selected objects to <the .blend's folder>/../models/<blend name>.glb
            (a .blend saved as <game>/assets/blender/<name>.blend), or set the
            arguments in a first line EXPORT_ARGS = {...} above the file's text.
    MCP:    execute_blender_code with a line EXPORT_ARGS = {"out": r"...", "objects": ["Lantern"]}
            followed by this file's text; `result` holds what it did.
    Batch:  blender --background --factory-startup <file>.blend --python tools/blender_model_export.py \\
                -- --out <game>/assets/models/<name>.glb [--object NAME ... | --collection NAME]
                   [--assets <game>/assets] [--game <game dir>] [--scale N] [--origin world|object]
                   [--no-fix] [--no-check]
            --factory-startup keeps your preferences and add-ons out of the run; Blender then finds
            Fast64 through BLENDER_USER_SCRIPTS (<folder>/addons/<fast64>), and BLENDER_USER_CONFIG
            set to a folder of its own keeps the run away from your Blender configuration
            (docs/BLENDER_SETUP.md, "Batch runs").

Before exporting it fixes what Fast64 leaves unset and Tiny3D's importer needs, and
reports in Blender's terms what it cannot fix:
  - every field the importer reads without a default is stored (Blender saves a
    property only once it is set): the texture tile fields (Low, High, Mask, Shift
    per axis; with Autoprop on, the values Fast64 shows), the combiner, the RDP
    settings it reads, the colours;
  - an image is renamed to its file's name (the importer finds the texture by it);
  - Fast64's texture Format is set to the sprite's (the .mksprite sidecar's
    --format, else the Makefile's default RGBA16), which is what the console loads;
  - refused: a material that is not Fast64's, a texture that is not a PNG at the top
    of the game's assets folder, wrapping or mirroring along a side that is not a
    power of two, Copy or Fill cycle types, render modes the engine does not
    support, armatures, shape keys and animations (Phase 5).
Then it exports with the settings the pipeline needs (glTF binary, the selection
only, custom properties on, +Y up, modifiers applied, no images: the build converts
the PNGs as sprites, no animation), removes from the file what the build does not
read (scene and object custom properties, which hold paths of the machine that
exported), and runs tools/model_check.py on the result, with the game's budget
(<assets>/models/budget.json) when there is one.

Fast64 reports an error in one of its glTF hooks with a popup, which crashes Blender in
background mode: the hooks' errors are caught, printed and fail the export instead.
"""

import json
import os
import re
import struct
import sys
import traceback

try:
    import bpy
except ImportError:              # outside Blender the module imports (py_compile); export_model() refuses
    bpy = None

PREFIX = "blender_model_export"
# The Makefile's MKSPRITE_FLAGS: the format of a texture without a sidecar
MKSPRITE_DEFAULT_FORMAT = "RGBA16"
# What the importer reads of a Fast64 material (tools/model_check.py holds the same lists)
RDP_FIELDS = ("g_mdsft_cycletype", "g_cull_back", "g_cull_front", "g_fog", "g_mdsft_text_filt",
              "g_tex_gen", "set_rendermode", "rendermode_preset_cycle_1", "rendermode_preset_cycle_2")
COMBINER_FIELDS = ("A", "B", "C", "D", "A_alpha", "B_alpha", "C_alpha", "D_alpha")
TILE_FIELDS = ("low", "high", "mask", "shift", "clamp", "mirror")
COLOR_FIELDS = (("set_prim", "prim_color"), ("set_env", "env_color"), ("set_blend", "blend_color"))
# Render-mode presets the engine supports, by Fast64's identifier
SUPPORTED_PRESETS_1 = {"G_RM_ZB_OPA_SURF", "G_RM_AA_ZB_OPA_SURF", "G_RM_AA_ZB_OPA_DECAL", "G_RM_AA_ZB_TEX_EDGE",
                       "G_RM_AA_ZB_XLU_SURF", "G_RM_AA_ZB_XLU_DECAL", "G_RM_ZB_OPA_DECAL", "G_RM_ZB_XLU_SURF",
                       "G_RM_ZB_XLU_DECAL", "G_RM_FOG_SHADE_A", "G_RM_FOG_PRIM_A", "G_RM_PASS"}
SUPPORTED_PRESETS_2 = {"G_RM_ZB_OPA_SURF2", "G_RM_AA_ZB_OPA_SURF2", "G_RM_AA_ZB_OPA_DECAL2", "G_RM_AA_ZB_TEX_EDGE2",
                       "G_RM_AA_ZB_XLU_SURF2", "G_RM_AA_ZB_XLU_DECAL2", "G_RM_ZB_OPA_DECAL2", "G_RM_ZB_XLU_SURF2",
                       "G_RM_ZB_XLU_DECAL2"}


def _log(msg):
    print("%s: %s" % (PREFIX, msg))


def _pow2(n):
    return n > 0 and (n & (n - 1)) == 0


def _tools_dir():
    """The folder of this file, for model_check.py beside it (None when run as pasted text)."""
    candidates = []
    if "__file__" in globals():
        candidates.append(os.path.dirname(os.path.abspath(__file__)))
    if bpy is not None:
        for text in bpy.data.texts:
            if text.filepath and os.path.basename(text.filepath) == "blender_model_export.py":
                candidates.append(os.path.dirname(bpy.path.abspath(text.filepath)))
    for d in candidates:
        if os.path.isfile(os.path.join(d, "model_check.py")):
            return d
    return None


def _is_fast64(mod):
    return (getattr(mod, "bl_info", None) or {}).get("name") == "Fast64"


def _ensure_fast64():
    """Fast64, enabled, found by its add-on name: its folder may be "fast64" (a clone)
    or "fast64-<commit>" (GitHub's zip, installed from disk)."""
    import addon_utils
    names = [m.__name__ for m in addon_utils.modules() if _is_fast64(m)]
    if not names:
        raise RuntimeError("Fast64 is not installed: no add-on named Fast64 (docs/BLENDER_SETUP.md, "
                           "\"Installing Fast64\")")
    enabled = [n for n in names if n in bpy.context.preferences.addons]
    name = enabled[0] if enabled else names[0]
    if not enabled:
        bpy.ops.preferences.addon_enable(module=name)
    mod = sys.modules.get(name)
    if mod is None or (name + ".fast64_internal") not in sys.modules:
        raise RuntimeError("Fast64 (%s) could not be enabled: see Blender's console" % name)
    return mod


def _fast64_module(fast64, sub):
    return sys.modules[fast64.__name__ + ".fast64_internal." + sub]


def _sprite_format(assets, stem):
    """The format mksprite gives <assets>/<stem>.png: its sidecar's --format, else the default."""
    sidecar = os.path.join(assets, stem + ".mksprite")
    if not os.path.isfile(sidecar):
        return MKSPRITE_DEFAULT_FORMAT, None
    words = open(sidecar).read().split()
    for i, w in enumerate(words):
        if w in ("--format", "-f") and i + 1 < len(words):
            return words[i + 1].upper(), sidecar
    return None, sidecar


def _store_fields(run, where, label, group, fields, fix):
    """Fields Tiny3D's importer reads without a default must be in the file, but Blender
    stores a property only once it has been set: write the unset ones back (their
    current value, Fast64's default), or with --no-fix report them."""
    unset = [f for f in fields if not group.is_property_set(f)]
    if not unset:
        return
    if not fix:
        run.error(where, "%s: %s never set, so not in the file, and Tiny3D's importer reads %s without a "
                  "default: set %s in Fast64's panel, or export without --no-fix" % (
                      label, ", ".join(unset), "it" if len(unset) == 1 else "them",
                      "it" if len(unset) == 1 else "them"))
        return
    for field in unset:
        value = getattr(group, field)
        if hasattr(value, "__len__") and not isinstance(value, str):
            value = tuple(value)
        setattr(group, field, value)
    run.fix(where, "%s: stored %s (never set, so Blender had not saved %s)" % (
        label, ", ".join(unset), "it" if len(unset) == 1 else "them"))


def _objects(objects, collection):
    if objects:
        found, missing = [], []
        for name in objects:
            (found.append(bpy.data.objects[name]) if name in bpy.data.objects else missing.append(name))
        if missing:
            raise ValueError("no object named %s in %s" % (", ".join(missing), bpy.data.filepath or "this scene"))
        return found
    if collection:
        if collection not in bpy.data.collections:
            raise ValueError("no collection named %s" % collection)
        return list(bpy.data.collections[collection].all_objects)
    selected = [o for o in bpy.context.selected_objects]
    if not selected:
        raise ValueError("nothing selected: select the objects to export, or name them (--object, --collection)")
    return selected


_FAST64 = [None]                 # the enabled Fast64 package, set by export_model()


class _Run:
    def __init__(self):
        self.errors, self.warnings, self.fixed = [], [], []

    def error(self, where, msg):
        self.errors.append("%s: %s" % (where, msg))

    def warn(self, where, msg):
        self.warnings.append("%s: %s" % (where, msg))

    def fix(self, where, msg):
        self.fixed.append("%s: %s" % (where, msg))


def _check_texture(run, where, f3d, tex, slot, assets, fix):
    """One texture slot of a material the combiner uses."""
    if tex.use_tex_reference:
        run.error(where, "Texture %d is a texture reference: the engine has no dynamic textures for models yet; "
                  "set an image" % slot)
        return
    img = tex.tex
    if img is None:
        run.error(where, "the combiner uses Texture %d but none is set: choose an image in the material's "
                  "Texture %d panel" % (slot, slot))
        return
    path = bpy.path.abspath(img.filepath) if img.filepath else ""
    if img.packed_file is not None or not path or not os.path.isfile(path):
        run.error(where, "image %r is not a file on disk (generated or packed): save it as a PNG at the top of %s "
                  "(Image > Save As) and load it from there" % (img.name, assets))
        return
    folder, base = os.path.split(os.path.normpath(path))
    stem, ext = os.path.splitext(base)
    if ext.lower() != ".png" or os.path.normcase(os.path.abspath(folder)) != os.path.normcase(os.path.abspath(assets)):
        run.error(where, "image %r is %s: a model's texture is a PNG at the top of the game's assets folder (%s), "
                  "which the build converts to rom:/<name>.sprite; move the file there and reload it"
                  % (img.name, path, assets))
        return
    if img.name != base:
        if fix:
            img.name = base
            run.fix(where, "image renamed to %s, its file's name (Tiny3D's importer finds the texture by it)" % base)
        else:
            run.error(where, "image %r is named unlike its file %s: rename it to %s" % (img.name, base, base))
    w, h = img.size
    fmt, sidecar = _sprite_format(assets, stem)
    if fmt is None:
        run.error(where, "%s has no --format: write the format into it (e.g. --format CI4)" % sidecar)
    elif tex.tex_format != fmt:
        if fix:
            run.fix(where, "Texture %d Format %s set to %s, the sprite's (%s)"
                    % (slot, tex.tex_format, fmt, os.path.basename(sidecar) if sidecar else "no sidecar: the default"))
            tex.tex_format = fmt
        else:
            run.error(where, "Texture %d Format is %s but the sprite is %s: set Format to %s"
                      % (slot, tex.tex_format, fmt, fmt))
    # Tile fields: with Autoprop the values Fast64 derives from the image (its
    # setAutoProp, which runs only in its panel's callbacks), then every one stored
    if tex.autoprop and fix:
        changed = []
        for name, axis, n in (("S", tex.S, w), ("T", tex.T, h)):
            want = {"mask": max(0, (n - 1).bit_length()), "shift": 0, "low": 0.0,
                    "high": float(n * (2 if axis.clamp and axis.mirror else 1) - 1)}
            for field, value in want.items():
                if not axis.is_property_set(field) or getattr(axis, field) != value:
                    setattr(axis, field, value)
                    changed.append("%s %s" % (name, field))
        if changed:
            run.fix(where, "Texture %d: Autoprop's tile values written for the image's %dx%d (%s)" % (
                slot, w, h, ", ".join(changed)))
    for name, axis in (("S", tex.S), ("T", tex.T)):
        _store_fields(run, where, "Texture %d %s" % (slot, name), axis, TILE_FIELDS, fix)
    for name, axis, n in (("S", tex.S, w), ("T", tex.T, h)):
        if not axis.clamp and not _pow2(n):
            run.error(where, "Texture %d %s wraps%s along a side of %d texels: libdragon wraps and mirrors only "
                      "along a power-of-two side and asserts at load. Turn on Clamp %s, or make the image's %s "
                      "a power of two" % (slot, name, " and mirrors" if axis.mirror else "", n, name,
                                          "width" if name == "S" else "height"))


def _check_material(run, mat, assets, fix):
    where = "material %r" % mat.name
    if not getattr(mat, "is_f3d", False):
        run.error(where, "not a Fast64 (F3D) material: create it with Fast64 (Material > Create F3D Material) "
                  "or use one of the template's (assets/blender/model_template.py)")
        return
    f3d = mat.f3d_mat
    rdp = f3d.rdp_settings
    if rdp.g_mdsft_cycletype not in ("G_CYC_1CYCLE", "G_CYC_2CYCLE"):
        run.error(where, "Cycle Type %s is for rectangles, never triangles (fill mode crashes the console): "
                  "set 1 Cycle (or 2 Cycle)" % rdp.g_mdsft_cycletype)
    if rdp.set_rendermode:
        if rdp.rendermode_advanced_enabled:
            run.error(where, "Render Mode is set with Advanced on: Tiny3D's importer reads only the presets; "
                      "turn Advanced off and pick a preset")
        one_cycle = rdp.g_mdsft_cycletype == "G_CYC_1CYCLE"
        first_cycle = ("G_RM_FOG_SHADE_A", "G_RM_FOG_PRIM_A", "G_RM_PASS")
        p1, p2 = rdp.rendermode_preset_cycle_1, rdp.rendermode_preset_cycle_2
        if "G_RM_ADD" in (p1, p2):
            run.error(where, "Render Mode Add: Tiny3D's importer has no additive blender and draws it opaque. Choose "
                      "Transparent and make the material additive in the game after the load: "
                      "model_set_material(&model, material, &MODEL_MATERIAL_OPTS(.blend = MODEL_BLEND_ADD)) "
                      "(docs/MATERIALS.md)")
        else:
            if not one_cycle and p1 not in first_cycle:
                # In 2 Cycle the surface is cycle 2's preset; the first passes the colour on
                if fix:
                    run.fix(where, "2 Cycle: Render Mode cycle 1 %s set to Pass (the surface is cycle 2's, %s)" % (
                        p1, p2))
                    rdp.rendermode_preset_cycle_1 = p1 = "G_RM_PASS"
                else:
                    run.error(where, "2 Cycle with Render Mode cycle 1 %s: in 2-cycle mode the surface is cycle 2's "
                              "preset (%s) and cycle 1 passes the colour on (Pass, Fog Shade or Fog Primitive); "
                              "the build's checker refuses it. --fix sets Pass" % (p1, p2))
            if p1 not in SUPPORTED_PRESETS_1:
                run.error(where, "Render Mode preset %s (cycle 1) is not one the engine supports: use Opaque, Opaque "
                          "Decal, Cutout, Transparent or Transparent Decal (docs/ASSET_PIPELINE.md)" % p1)
            elif one_cycle and p1 in first_cycle:
                run.error(where, "Render Mode %s is the first cycle of a 2-cycle material: with 1 Cycle choose the "
                          "surface (Opaque, Cutout, Transparent ...)" % p1)
            if p2 not in SUPPORTED_PRESETS_2:
                run.error(where, "Render Mode preset %s (cycle 2) is not one the engine supports: use Opaque, Opaque "
                          "Decal, Cutout, Transparent or Transparent Decal; in 1-cycle mode set it to the same "
                          "surface as cycle 1 (the importer reads both)" % p2)
    # A cut-out compares texel alpha with Blend Color's alpha, which the importer reads
    # whenever Set Blend Color is stored, on or off. Fast64's default and its cut-out
    # presets leave it at 1.0 with Set Blend Color off: every texel that is not fully
    # opaque would be dropped (the importer's own default, with no Blend Color, is 128).
    # A threshold the user did not choose (Set Blend Color off, or never set) becomes 0.5
    cutout = rdp.set_rendermode and "TEX_EDGE" in (rdp.rendermode_preset_cycle_1 + rdp.rendermode_preset_cycle_2)
    chosen = f3d.set_blend and f3d.is_property_set("blend_color")
    if cutout and fix and not chosen and f3d.blend_color[3] >= 1.0:
        c = f3d.blend_color
        f3d.blend_color = (c[0], c[1], c[2], 0.5)
        run.fix(where, "a cut-out without a threshold of its own (Set Blend Color off): Blend Color's alpha, which "
                "Tiny3D compares texel alpha with, set to 0.5 (127) instead of 1.0 (only fully opaque texels)")
    _store_fields(run, where, "RDP settings", rdp, RDP_FIELDS, fix)
    _store_fields(run, where, "Combiner cycle 1", f3d.combiner1, COMBINER_FIELDS, fix)
    _store_fields(run, where, "Combiner cycle 2", f3d.combiner2, COMBINER_FIELDS, fix)
    _store_fields(run, where, "Colours", f3d, [f for pair in COLOR_FIELDS for f in pair], fix)
    uses = _fast64_module(_FAST64[0], "f3d.f3d_material").all_combiner_uses(f3d)
    if uses.get("Texture 0"):
        _check_texture(run, where, f3d, f3d.tex0, 0, assets, fix)
    if uses.get("Texture 1"):
        _check_texture(run, where, f3d, f3d.tex1, 1, assets, fix)


def _check_vertex_alpha(run, where, mesh):
    """Fast64's vertex alpha is its "Alpha" attribute (grey: white is opaque): its export
    writes Alpha's brightness into Col's alpha, so alpha painted into Col itself is lost."""
    col, alpha = mesh.color_attributes.get("Col"), mesh.color_attributes.get("Alpha")
    if col is None or len(col.data) == 0:
        return
    col_alpha = any(d.color[3] < 0.999 for d in col.data)
    alpha_set = alpha is not None and any(min(d.color[:3]) < 0.999 for d in alpha.data)
    if col_alpha and not alpha_set:
        run.warn(where, 'its "Col" attribute has alpha below 1, but Fast64 takes the vertex alpha from the '
                 '"Alpha" attribute (grey; white is opaque) and writes it over the alpha of Col at export: paint the '
                 'alpha into "Alpha" (docs/MATERIALS.md, "Vertex alpha")')


def _check_objects(run, objs, assets, fix):
    meshes = []
    materials = {}
    layer = bpy.context.view_layer
    for obj in objs:
        where = "object %r" % obj.name
        if obj.name not in layer.objects:
            run.error(where, "is not in the current scene's view layer (%s): the export takes the current scene; "
                      "switch to the object's scene, or link it to this one" % bpy.context.scene.name)
            continue
        if obj.type == "ARMATURE":
            run.error(where, "an armature: skinned models come with Phase 5 (skeletal animation); export the "
                      "meshes without it")
            continue
        if obj.type != "MESH":
            if obj.type not in ("EMPTY", "LIGHT", "CAMERA", "FONT", "CURVE"):
                run.warn(where, "a %s, not exported (only meshes are)" % obj.type)
            continue
        meshes.append(obj)
        if any(m.type == "ARMATURE" for m in obj.modifiers) or (obj.parent and obj.parent.type == "ARMATURE"):
            run.error(where, "is skinned to an armature: skinned models come with Phase 5; remove the Armature "
                      "modifier (or apply it) for a static model")
        if obj.data.shape_keys is not None:
            run.error(where, "has shape keys: Tiny3D has no morph targets; apply them (Object > Apply > "
                      "Visual Geometry to Mesh) or remove them")
        if obj.animation_data and obj.animation_data.action:
            run.error(where, "is animated (action %r): animations come with Phase 5; the model is exported in its "
                      "rest pose without it, so remove the action or export a copy" % obj.animation_data.action.name)
        if not obj.material_slots or any(s.material is None for s in obj.material_slots):
            run.error(where, "has an empty material slot or none: every face needs a Fast64 material "
                      "(Tiny3D's importer drops faces without one)")
        used = {p.material_index for p in obj.data.polygons}
        for i in sorted(used):
            if i < len(obj.material_slots) and obj.material_slots[i].material is not None:
                materials[obj.material_slots[i].material.name] = obj.material_slots[i].material
        if "UVMap" not in obj.data.uv_layers:
            run.error(where, 'has no UV map named "UVMap" (Fast64 needs it): rename the UV map, or add one')
        names = [a.name for a in obj.data.color_attributes]
        _check_vertex_alpha(run, where, obj.data)
        if names and "Col" not in names:
            run.warn(where, 'has colour attributes (%s) but none named "Col": the vertex colours exported are '
                     'Fast64\'s "Col" attribute; rename the one to use' % ", ".join(names))
    for name in sorted(materials):
        _check_material(run, materials[name], assets, fix)
    return meshes


def _strip_glb(path):
    """Removes what the build does not read: the scenes', nodes' and meshes' custom
    properties (they hold Fast64's settings, among them absolute paths of the machine
    that exported), scenes other than the exported one, of each material's custom
    properties all but Fast64's material (f3d_mat), and the embedded images (the
    build converts the PNGs as sprites; Blender's exporter must embed them, or it
    stops looking for the vertex colours). The binary chunk keeps only the data the
    accessors read."""
    with open(path, "rb") as fh:
        data = fh.read()
    magic, version, _ = struct.unpack_from("<III", data, 0)
    jlen, jtype = struct.unpack_from("<II", data, 12)
    if magic != 0x46546C67 or jtype != 0x4E4F534A:
        raise ValueError("%s is not a glTF binary" % path)
    doc = json.loads(data[20:20 + jlen].decode("utf-8"))
    binary = b""
    if 20 + jlen + 8 <= len(data):
        blen, _btype = struct.unpack_from("<II", data, 20 + jlen)
        binary = data[20 + jlen + 8:20 + jlen + 8 + blen]
    scene = doc.get("scene", 0)
    if "scenes" in doc:
        doc["scenes"] = [doc["scenes"][scene]]
        doc["scene"] = 0
    for key in ("scenes", "nodes", "meshes"):
        for item in doc.get(key, []):
            item.pop("extras", None)
    doc.get("asset", {}).pop("extras", None)
    for mat in doc.get("materials", []):
        ex = mat.get("extras") or {}
        mat["extras"] = {k: ex[k] for k in ("f3d_mat", "f3d_mat.001", "is_f3d", "mat_ver") if k in ex}
    doc.pop("images", None)
    for tex in doc.get("textures", []):
        tex.pop("source", None)
    # Keep the buffer views the accessors read, packed in their order
    views = doc.get("bufferViews", [])
    used = []
    for acc in doc.get("accessors", []):
        refs = [acc.get("bufferView")]
        sparse = acc.get("sparse")
        if sparse:
            refs += [sparse["indices"]["bufferView"], sparse["values"]["bufferView"]]
        for r in refs:
            if r is not None and r not in used:
                used.append(r)
    remap, new_views, new_bin = {}, [], bytearray()
    for old in used:
        v = dict(views[old])
        new_bin += b"\0" * (-len(new_bin) % 4)
        start = v.get("byteOffset", 0)
        chunk = binary[start:start + v["byteLength"]]
        v["byteOffset"] = len(new_bin)
        new_bin += chunk
        remap[old] = len(new_views)
        new_views.append(v)
    for acc in doc.get("accessors", []):
        if "bufferView" in acc:
            acc["bufferView"] = remap[acc["bufferView"]]
        sparse = acc.get("sparse")
        if sparse:
            sparse["indices"]["bufferView"] = remap[sparse["indices"]["bufferView"]]
            sparse["values"]["bufferView"] = remap[sparse["values"]["bufferView"]]
    new_bin += b"\0" * (-len(new_bin) % 4)
    doc["bufferViews"] = new_views
    if doc.get("buffers"):
        doc["buffers"] = [{"byteLength": len(new_bin)}]
    text = json.dumps(doc, separators=(",", ":"), sort_keys=False).encode("utf-8")
    text += b" " * (-len(text) % 4)
    out = struct.pack("<III", magic, version, 12 + 8 + len(text) + 8 + len(new_bin))
    out += struct.pack("<II", len(text), jtype) + text
    out += struct.pack("<II", len(new_bin), 0x004E4942) + bytes(new_bin)
    with open(path, "wb") as fh:
        fh.write(out)


def _patch_fast64_hooks(fast64, hook_errors):
    """Fast64 reports a hook's error with a popup, which crashes a background Blender:
    collect the errors instead (the export then fails with them)."""
    mod = sys.modules.get(fast64.__name__ + ".fast64_internal.gltf_extension")
    if mod is None or not hasattr(mod, "GlTF2Extension"):
        return None
    original = mod.GlTF2Extension.call_hooks

    def call_hooks(self, hook, message_template, *hook_args):
        for extension in self.sub_extensions:
            try:
                if hasattr(extension, hook):
                    getattr(extension, hook)(*hook_args)
            except Exception as exc:              # noqa: BLE001 (collected and reported)
                hook_errors.append("Fast64 (%s.%s): %s" % (extension.__class__.__name__, hook, exc))
    mod.GlTF2Extension.call_hooks = call_hooks
    return (mod.GlTF2Extension, original)


_SCALE_LINE = re.compile(r"^\s*MODEL_SCALE\s*(?::=|\?=|=)\s*(\d+)\s*(?:#.*)?$")


def _game_scale(assets, game=None):
    """The game's MODEL_SCALE from its game.mk: (value or None, where it was looked for).
    The game is `game`, else the folder above the assets folder; the demo's assets/
    is the repository's, its game.mk src/scenes/game.mk."""
    if game:
        candidates = [os.path.join(game, "game.mk")]
    else:
        parent = os.path.dirname(assets)
        candidates = [os.path.join(parent, "game.mk"), os.path.join(parent, "src", "scenes", "game.mk")]
    for mk in candidates:
        if os.path.isfile(mk):
            with open(mk) as fh:
                for line in fh:
                    m = _SCALE_LINE.match(line)
                    if m:
                        return int(m.group(1)), mk
            return None, mk
    return None, None


def _no_out(msg):
    return {"out": None, "errors": [msg], "warnings": [], "fixed": []}


def export_model(out=None, objects=None, collection=None, assets=None, origin="world", fix=True, check=True,
                 scale=None, budget=None, game=None):
    """Exports the objects (names), a collection, or the selection to `out` (.glb). Returns
    {"out", "errors", "warnings", "fixed", "check", "scale"}; `out` is written only when
    there is no error."""
    run = _Run()
    if bpy is None:
        return _no_out("run this inside Blender (docs/BLENDER_SETUP.md)")
    if not out:
        # The convention: <game>/assets/blender/<name>.blend exports to <game>/assets/models/<name>.glb;
        # a .blend anywhere else needs its output named
        if not bpy.data.filepath:
            return _no_out("no output path: give out=... (--out), or save the .blend as <game>/assets/blender/<name>.blend")
        blend_dir, blend_name = os.path.split(os.path.abspath(bpy.data.filepath))
        if os.path.basename(blend_dir) != "blender" or os.path.basename(os.path.dirname(blend_dir)) != "assets":
            return _no_out("%s is not in a game's assets/blender/ folder, so there is no default output: give "
                           "out=... (--out <game>/assets/models/<name>.glb)" % bpy.data.filepath)
        out = os.path.join(os.path.dirname(blend_dir), "models", os.path.splitext(blend_name)[0] + ".glb")
    out = os.path.abspath(bpy.path.abspath(out))
    # Written beside it first (a dot file: the build's models/*.glb does not see it)
    tmp = os.path.join(os.path.dirname(out), "." + os.path.splitext(os.path.basename(out))[0] + ".export-tmp.glb")
    if not assets:
        parent = os.path.dirname(out)
        if os.path.basename(parent) != "models":
            return {"errors": ["%s is not in an assets/models/ folder: give the game's assets folder (assets=..., "
                               "--assets)" % out], "warnings": [], "fixed": []}
        assets = os.path.dirname(parent)
    assets = os.path.abspath(assets)
    # The game's scale, for the check: the argument, else its game.mk, else the default
    if scale:
        scale_note = "MODEL_SCALE %d (from the arguments)" % scale
    else:
        scale, mk = _game_scale(assets, game)
        if scale:
            scale_note = "MODEL_SCALE %d (from %s)" % (scale, mk)
        else:
            scale = 64
            scale_note = "MODEL_SCALE 64 (the default: %s)" % (
                "%s does not set it" % mk if mk else "no game.mk found for %s; give --game or --scale" % assets)
    _log(scale_note)

    try:
        fast64 = _ensure_fast64()
        _FAST64[0] = fast64
        objs = _objects(objects, collection)
    except (RuntimeError, ValueError) as exc:
        return {"out": out, "errors": [str(exc)], "warnings": [], "fixed": [], "scale": scale}
    meshes = _check_objects(run, objs, assets, fix)
    if not meshes:
        run.error("selection", "no mesh object to export")
    if run.errors:
        return {"out": out, "errors": run.errors, "warnings": run.warnings, "fixed": run.fixed}

    hook_errors = []
    patched = _patch_fast64_hooks(fast64, hook_errors)
    if patched is None:
        msg = ("Fast64's glTF extension (fast64_internal.gltf_extension.GlTF2Extension.call_hooks) was not found: "
               "its hooks' errors are NOT caught, and one would open a popup, which crashes Blender in background "
               "mode. This Fast64 differs from the tested 2.6.1 (docs/BLENDER_SETUP.md)")
        _log("WARNING: " + msg)
        run.warn("export", msg)
    # The selection is the export; with origin "object" the first object's origin is the
    # model's: the objects without an exported parent are moved for the export (in their
    # parent's space when they have one) and their saved locations put back exactly
    view_layer = bpy.context.view_layer
    old_sel = [o for o in bpy.context.selected_objects]
    old_active = view_layer.objects.active
    roots = [o for o in meshes if o.parent is None or o.parent not in meshes]
    saved = []
    if origin == "object":
        offset = meshes[0].matrix_world.translation.copy()
        for o in roots:
            delta = -offset
            if o.parent is not None:
                delta = (o.parent.matrix_world @ o.matrix_parent_inverse).to_3x3().inverted() @ delta
            saved.append((o, o.location.copy()))
            o.location = o.location + delta
        view_layer.update()
    try:
        for o in bpy.context.selected_objects:
            o.select_set(False)
        for o in meshes:
            o.select_set(True)
        view_layer.objects.active = meshes[0]
        os.makedirs(os.path.dirname(out), exist_ok=True)
        if os.path.exists(tmp):
            os.remove(tmp)
        # Images AUTO, not NONE: with NONE Blender's exporter (5.2) stops reading the
        # base colour's inputs and so never finds Fast64's "Col" vertex colours; the
        # images are removed from the file afterwards (_strip_glb). The vertex colours
        # are the attribute "Col" (Fast64's), as COLOR_0, the one the importer reads
        res = bpy.ops.export_scene.gltf(
            filepath=tmp, export_format="GLB", use_selection=True, export_extras=True, export_yup=True,
            export_apply=True, export_image_format="AUTO", export_materials="EXPORT", export_texcoords=True,
            export_normals=True, export_tangents=False, export_vertex_color="NAME", export_vertex_color_name="Col",
            export_all_vertex_colors=False, export_active_vertex_color_when_no_material=False,
            export_attributes=False, export_animations=False, export_skins=False, export_morph=False,
            export_cameras=False, export_lights=False)
    finally:
        for o, location in saved:
            o.location = location
        if saved:
            view_layer.update()
        for o in bpy.context.selected_objects:
            o.select_set(False)
        for o in old_sel:
            o.select_set(True)
        view_layer.objects.active = old_active
        if patched:
            patched[0].call_hooks = patched[1]
    if "FINISHED" not in res:
        run.error(out, "Blender's glTF exporter returned %s" % sorted(res))
    for e in hook_errors:
        run.error("export", e)
    result = {"out": out, "errors": run.errors, "warnings": run.warnings, "fixed": run.fixed, "scale": scale}
    if not run.errors:
        _strip_glb(tmp)
    if check and not run.errors:
        tools = _tools_dir()
        if tools is None:
            run.warn(out, "tools/model_check.py not found beside this script: the build will check the file")
        else:
            if tools not in sys.path:
                sys.path.insert(0, tools)
            import model_check
            if budget is None:
                candidate = os.path.join(assets, "models", model_check.BUDGET_FILE_NAME)
                budget = candidate if os.path.isfile(candidate) else None
            rep = model_check.check_model(tmp, assets, scale=scale, budget_path=budget,
                                          name=os.path.splitext(os.path.basename(out))[0])
            result["check"] = [line.replace(tmp, out) for line in rep.rows]
            result["errors"] += [e.replace(tmp, out) for e in rep.errors]
            result["warnings"] += [w.replace(tmp, out) for w in rep.warnings]
    # Written only when every check passed: a failed export leaves the old file as it was
    if result["errors"]:
        if os.path.exists(tmp):
            os.remove(tmp)
    else:
        os.replace(tmp, out)
    return result


def _cli_args(argv):
    import argparse
    parser = argparse.ArgumentParser(prog="blender_model_export.py")
    parser.add_argument("--out", help="the .glb to write (<game>/assets/models/<name>.glb)")
    parser.add_argument("--object", dest="objects", action="append", help="an object to export (repeatable)")
    parser.add_argument("--collection", help="export every object of this collection")
    parser.add_argument("--assets", help="the game's assets folder (default: the folder above models/)")
    parser.add_argument("--origin", choices=("world", "object"), default="world",
                        help="the model's origin: Blender's world origin (default) or the first object's origin")
    parser.add_argument("--scale", type=int, help="the game's MODEL_SCALE, for the check (default: read from its "
                                                  "game.mk, else 64)")
    parser.add_argument("--game", help="the game's folder, whose game.mk may set MODEL_SCALE (default: the folder "
                                       "above the assets folder)")
    parser.add_argument("--budget", help="the budget file (default: <assets>/models/budget.json if it exists)")
    parser.add_argument("--no-fix", dest="fix", action="store_false", help="report, do not change the .blend")
    parser.add_argument("--no-check", dest="check", action="store_false", help="skip tools/model_check.py")
    return vars(parser.parse_args(argv))


def _print(result):
    for line in result.get("fixed", []):
        _log("fixed: " + line)
    for line in result.get("check", []):
        print(line)
    for line in result.get("warnings", []):
        _log("warning: " + line)
    for line in result.get("errors", []):
        _log("error: " + line)
    if result.get("errors") and not result.get("out"):
        _log("FAILED: nothing exported")
        return
    _log("%s %s" % ("FAILED, not written:" if result.get("errors") else "wrote", result.get("out")))


if bpy is not None:
    try:
        if "EXPORT_ARGS" in globals():
            result = export_model(**EXPORT_ARGS)  # noqa: F821 (set by the caller's first line)
            _print(result)
        elif "--" in sys.argv:
            result = export_model(**_cli_args(sys.argv[sys.argv.index("--") + 1:]))
            _print(result)
            if result.get("errors"):
                sys.exit(1)
        elif __name__ == "__main__":
            result = export_model()
            _print(result)
    except SystemExit:
        raise
    except Exception:                             # noqa: BLE001 (batch: a non-zero exit, not a hang)
        traceback.print_exc()
        if bpy.app.background:
            sys.exit(2)
        raise
