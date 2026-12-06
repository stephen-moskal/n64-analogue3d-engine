"""The Blender template for Tiny3D models (docs/BLENDER_SETUP.md, docs/ASSET_PIPELINE.md).

Builds, in the running Blender, a scene to start a model from: metric units at
scale 1 (one Blender unit is MODEL_SCALE engine units, 64 by default), Fast64's
game mode Homebrew, and the four Fast64 materials the engine's Tiny3D path is
tested with, each on a small sample object and with every field Tiny3D's
importer reads set:

    t3d_opaque_textured   opaque, a CI4 texture repeating on both axes, lit
    t3d_opaque_vcol       opaque, the vertex colours ("Col"), lit
    t3d_cutout            a CI4 texture with transparent texels, alpha-compared
    t3d_translucent       blended, the primitive colour's alpha (0.5): drawn without
                          Z writes by model_draw_translucent(), after every opaque
                          surface; sorted back to front only within one scenery or instance table

and a note object. Fast64 must be installed and enabled (docs/BLENDER_SETUP.md).

Run it:
    GUI:    Scripting workspace > Text > Open this file > Run Script. It builds in a NEW
            scene, "T3D template", and switches the window to it: nothing of the open
            file is changed or removed. Save the .blend afterwards.
    batch:  blender --background --factory-startup --python assets/blender/model_template.py \\
                -- [--assets <game>/assets] [--save <path>.blend]
            In a background run it builds in the current scene (factory startup's).
            BLENDER_USER_SCRIPTS points Blender at Fast64; BLENDER_USER_CONFIG set to a
            folder of its own keeps the run away from your configuration
            (docs/BLENDER_SETUP.md, "Batch runs").

--assets writes the two sample textures (t3d_template_stone.png, _grille.png,
32x32, 16 colours) and their .mksprite sidecars (--format CI4) into a game's
assets folder when they are not there, so the template exports and builds as
it is; without it the images are generated in Blender's memory only (replace
them with your game's PNGs before exporting). Why a script and no .blend: Fast64
links its node groups from its own installation, so a saved .blend points at
the folder Fast64 was installed in on the machine that saved it.

The functions are a module for scripts that build a model from the template's
materials (examples/t3d/assets/blender/lantern.py): ensure_fast64(),
target_scene(name), setup_scene(), make_material(kind, name, image), write_texture(path, kind).
"""

import os
import struct
import sys
import zlib

try:
    import bpy
except ImportError:          # outside Blender: the module still imports (py_compile, the PNG writer)
    bpy = None

# The engine's convention (docs/ASSET_PIPELINE.md, "Units"): one Blender unit is
# MODEL_SCALE engine world units in the build (the Makefile's MODEL_SCALE, the
# importer's --base-scale); the template only notes it, the build applies it
MODEL_SCALE_DEFAULT = 64

KINDS = ("opaque_textured", "opaque_vcol", "cutout", "translucent")
# The other material classes (docs/MATERIALS.md), for scripts that build a
# model with them (examples/materials/assets/blender/gallery.py); the template
# scene shows the four above
CLASS_KINDS = ("decal", "translucent_textured", "glow", "detail", "blend_alpha", "blend_color", "envmap",
               "cel", "tint")
# The kinds that take a second image (Texture 1), sampled in the first cycle
TWO_TEXTURE_KINDS = ("detail", "blend_alpha", "blend_color")
# A cel ramp's S shift: Tiny3D's cel effect writes the light (0..255) x 128 as
# 1/32 texels into S, 0..1020 texels, which a shift of 7 brings onto 8 texels
CEL_RAMP_SHIFT = 7


# ---- textures -------------------------------------------------------------

def _png_chunk(tag, data):
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)


def png_indexed(width, height, palette, pixels):
    """A 4-bit indexed PNG (colour type 3) of up to 16 RGBA colours: the bytes are
    the same on every machine, and mksprite --format CI4 keeps the palette as it is."""
    assert len(palette) <= 16 and len(pixels) == width * height
    rows = b""
    for y in range(height):
        row = bytearray([0])                                   # filter: none
        for x in range(0, width, 2):
            hi = pixels[y * width + x]
            lo = pixels[y * width + x + 1] if x + 1 < width else 0
            row.append((hi << 4) | lo)
        rows += bytes(row)
    out = b"\x89PNG\r\n\x1a\n"
    out += _png_chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 4, 3, 0, 0, 0))
    out += _png_chunk(b"PLTE", b"".join(bytes(c[:3]) for c in palette))
    if any(c[3] != 255 for c in palette):
        out += _png_chunk(b"tRNS", bytes(c[3] for c in palette))
    out += _png_chunk(b"IDAT", zlib.compress(rows, 9))
    out += _png_chunk(b"IEND", b"")
    return out


def _noise(seed):
    state = [seed & 0xFFFFFFFF]

    def nxt():
        state[0] = (state[0] * 1103515245 + 12345) & 0x7FFFFFFF
        return state[0] >> 16
    return nxt


def texture_pixels(kind, size=32):
    """(palette, pixels) of a sample texture: "stone" (cut stone blocks, opaque)
    or "grille" (bars with transparent holes, for the cut-out material)."""
    rnd = _noise(0x5EED if kind == "stone" else 0x6A11)
    if kind == "stone":
        # mortar (dark), then stone greys from dark to light
        palette = [(58, 52, 46, 255)] + [(92 + 9 * i, 88 + 9 * i, 80 + 8 * i, 255) for i in range(15)]
        pixels = []
        for y in range(size):
            for x in range(size):
                course = y // 8
                bx = (x + (4 if course % 2 else 0)) % size
                mortar = (y % 8 == 7) or (bx % 16 == 15)
                if mortar:
                    pixels.append(0)
                else:
                    base = 6 + ((bx // 16) * 3 + course * 5) % 5
                    pixels.append(max(1, min(15, base + (rnd() % 5) - 2)))
        return palette, pixels
    # grille: iron bars every 8 texels, transparent between them (entry 0)
    palette = [(0, 0, 0, 0)] + [(60 + 10 * i, 58 + 9 * i, 64 + 10 * i, 255) for i in range(15)]
    pixels = []
    for y in range(size):
        for x in range(size):
            bar = (x % 8) in (0, 1) or (y % 8) in (0, 1)
            pixels.append(max(1, min(15, 8 + (rnd() % 5) - 2)) if bar else 0)
    return palette, pixels


def write_texture(path, kind, size=32):
    """Writes the sample texture `kind` as a PNG, and a .mksprite sidecar
    (--format CI4) beside it unless one exists. Existing PNGs are kept."""
    if not os.path.exists(path):
        palette, pixels = texture_pixels(kind, size)
        with open(path, "wb") as fh:
            fh.write(png_indexed(size, size, palette, pixels))
    sidecar = os.path.splitext(path)[0] + ".mksprite"
    if not os.path.exists(sidecar):
        with open(sidecar, "w", newline="\n") as fh:
            fh.write("--format CI4\n")
    return path


# ---- Fast64 ---------------------------------------------------------------

_FAST64 = [None]


def _is_fast64(mod):
    return (getattr(mod, "bl_info", None) or {}).get("name") == "Fast64"


def ensure_fast64():
    """Enables Fast64 and returns its version. Found by its add-on name: its folder may
    be "fast64" (a clone) or "fast64-<commit>" (GitHub's zip, installed from disk)."""
    import addon_utils
    names = [m.__name__ for m in addon_utils.modules() if _is_fast64(m)]
    if not names:
        raise RuntimeError("Fast64 is not installed: no add-on named Fast64 (docs/BLENDER_SETUP.md)")
    enabled = [n for n in names if n in bpy.context.preferences.addons]
    name = enabled[0] if enabled else names[0]
    if not enabled:
        bpy.ops.preferences.addon_enable(module=name)
    fast64 = sys.modules.get(name)
    if fast64 is None or (name + ".fast64_internal") not in sys.modules:
        raise RuntimeError("Fast64 (%s) could not be enabled: see Blender's console" % name)
    _FAST64[0] = fast64
    return ".".join(str(v) for v in fast64.bl_info["version"])


def _create_f3d_material(obj, preset):
    if _FAST64[0] is None:
        ensure_fast64()
    f3d_material = sys.modules[_FAST64[0].__name__ + ".fast64_internal.f3d.f3d_material"]
    return f3d_material.createF3DMat(obj, preset=preset)


def target_scene(name):
    """The scene to build in. In Blender's window: a new scene named `name`, made the
    window's scene, so nothing of the open file is changed or removed. In a background
    run (a factory-startup file, saved only where --save says): the current scene."""
    if bpy.app.background or bpy.context.window is None:
        return bpy.context.scene
    scene = bpy.data.scenes.new(name)
    bpy.context.window.scene = scene
    return scene


def setup_scene(scene=None):
    """Metric units at scale 1 (one Blender unit = one metre = MODEL_SCALE engine
    units), Fast64's Homebrew game mode."""
    scene = scene or bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.scale_length = 1.0
    scene.gameEditorMode = "Homebrew"
    return scene


def _set_tile(tex, size, wrap_s=True, wrap_t=True, shift=0, mirror=False):
    """Every tile field Tiny3D's importer reads, written explicitly: Blender stores a
    property only once it has been set, and the importer reads low, high, mask and
    shift without defaults. Wrapping needs a power-of-two side (libdragon asserts).
    shift: the texture's scale on the surface as a power of two (-2: four times
    smaller, repeating four times as often; a detail texture's)."""
    tex.autoprop = False
    for axis, n, wrap in ((tex.S, size[0], wrap_s), (tex.T, size[1], wrap_t)):
        axis.low = 0.0
        axis.high = float(n - 1)
        axis.mask = max(0, (n - 1).bit_length())
        axis.shift = shift
        axis.clamp = not wrap
        axis.mirror = bool(mirror and wrap)


def _set_combiner(comb, rgb, alpha):
    comb.A, comb.B, comb.C, comb.D = rgb
    comb.A_alpha, comb.B_alpha, comb.C_alpha, comb.D_alpha = alpha


def make_material(kind, name, obj, image=None):
    """A Fast64 material of one of the engine's classes (KINDS) on `obj`, in
    1-cycle mode, fog off, back faces culled, bilinear filtering."""
    preset = {"opaque_textured": "shaded_texture", "opaque_vcol": "shaded_solid",
              "cutout": "shaded_texture_cutout", "translucent": "shaded_solid_transparent"}[kind]
    mat = _create_f3d_material(obj, preset)
    mat.name = name
    if kind == "translucent":
        # Where it must be drawn: the module draws it without Z writes, but only
        # model_draw_translucent() after everything opaque shows what is behind it
        mat["t3d_note"] = ("translucent: draw with model_draw_translucent() after every opaque surface "
                           "(no Z writes); sorted back to front only within one scenery or instance table")
    f3d = mat.f3d_mat
    rdp = f3d.rdp_settings
    rdp.g_mdsft_cycletype = "G_CYC_1CYCLE"          # 2-cycle halves the RDP's fill rate
    rdp.g_fog = False                                # not read: the module's pass decides fog
    rdp.g_cull_back = True
    rdp.g_cull_front = False
    rdp.g_tex_gen = False
    rdp.g_mdsft_text_filt = "G_TF_BILERP"
    rdp.g_lighting = kind != "opaque_vcol"           # Fast64's preview: lit, or the vertex colours
    rdp.g_shade_smooth = True
    rdp.set_rendermode = True
    rdp.rendermode_advanced_enabled = False
    # Both cycles' presets name the same surface: Tiny3D's importer takes the Z mode
    # and alpha compare of both, even in 1-cycle mode
    rdp.rendermode_preset_cycle_1, rdp.rendermode_preset_cycle_2 = {
        "opaque_textured": ("G_RM_AA_ZB_OPA_SURF", "G_RM_AA_ZB_OPA_SURF2"),
        "opaque_vcol": ("G_RM_AA_ZB_OPA_SURF", "G_RM_AA_ZB_OPA_SURF2"),
        "cutout": ("G_RM_AA_ZB_TEX_EDGE", "G_RM_AA_ZB_TEX_EDGE2"),
        "translucent": ("G_RM_AA_ZB_XLU_SURF", "G_RM_AA_ZB_XLU_SURF2"),
    }[kind]
    if kind == "opaque_textured":
        rgb, alpha = ("TEXEL0", "0", "SHADE", "0"), ("0", "0", "0", "1")
    elif kind == "opaque_vcol":
        rgb, alpha = ("0", "0", "0", "SHADE"), ("0", "0", "0", "1")
    elif kind == "cutout":
        rgb, alpha = ("TEXEL0", "0", "SHADE", "0"), ("0", "0", "0", "TEXEL0")
    else:
        rgb, alpha = ("0", "0", "0", "SHADE"), ("0", "0", "0", "PRIMITIVE")
    _set_combiner(f3d.combiner1, rgb, alpha)
    _set_combiner(f3d.combiner2, ("0", "0", "0", "COMBINED"), ("0", "0", "0", "COMBINED"))
    # Colours the importer reads whenever their switch is stored: written explicitly
    f3d.set_prim = kind == "translucent"
    f3d.prim_color = (0.55, 0.75, 1.0, 0.5) if kind == "translucent" else (1.0, 1.0, 1.0, 1.0)
    f3d.set_env = False
    f3d.env_color = (1.0, 1.0, 1.0, 1.0)
    f3d.set_blend = kind == "cutout"
    f3d.blend_color = (0.0, 0.0, 0.0, 0.5)           # alpha: the cut-out threshold (0.5 = 127)
    if kind in ("opaque_textured", "cutout"):
        if image is None:
            raise ValueError("make_material(%r): a textured kind needs an image" % kind)
        f3d.tex0.tex = image
        f3d.tex0.tex_set = True
        f3d.tex0.tex_format = "CI4"
        f3d.tex0.ci_format = "RGBA16"
        _set_tile(f3d.tex0, image.size, wrap_s=True, wrap_t=True)
    f3d.tex1.tex_set = False
    return mat


def _set_texture(tex, image, fmt, **tile):
    tex.tex = image
    tex.tex_set = True
    tex.tex_format = fmt
    if fmt.startswith("CI"):
        tex.ci_format = "RGBA16"
    _set_tile(tex, image.size, **tile)


def make_class_material(kind, name, obj, image=None, image2=None, fmt="CI4", fmt2="I8", color=None):
    """A Fast64 material of one of the other classes (CLASS_KINDS; docs/MATERIALS.md
    has each one's picture and cost) on `obj`, fog off, back faces culled, bilinear,
    every field the importer reads set. `fmt`, `fmt2`: Fast64's format of the images
    (the sprites' sidecars must say the same); `color`: the primitive colour (RGBA).

    decal                 Texture 0 x the lit vertex colour, drawn only where a surface
                          drawn before it lies (Opaque Decal in both cycles)
    translucent_textured  Texture 0 x the lit vertex colour, blended by the primitive
                          colour's alpha (color, default 0.5)
    glow                  Texture 0 x the primitive colour, its alpha Texture 0's (an I8
                          texture: its intensity): authored Transparent; additive is set
                          by the game, model_set_material(.blend = MODEL_BLEND_ADD)
    detail                2 cycles: Texture 0 x Texture 1 (a detail texture, four times
                          as fine: Shift -2), then x the lit vertex colour
    blend_alpha           2 cycles: Texture 0 to Texture 1 by the vertex alpha, then x the
                          lit vertex colour; drawn without fog in a fogged pass
    blend_color           2 cycles: Texture 0 to Texture 1 by the vertex colour (grey: one
                          factor), then x the primitive colour: for an unlit pass, since
                          lit the light would move the blend
    envmap                Texture 0 placed by the view-space normal (Fast64's Texture
                          Gen), mirrored, x the lit vertex colour
    cel                   Texture 0, an 8-texel ramp the light chooses from once the game
                          sets MODEL_VFX_CEL_COLOR (no Fast64 field), x the primitive colour;
                          Shift S 7, Clamp S and Point filtering (hard bands): Tiny3D writes
                          the light x 128 into S
    tint                  the lit vertex colour x the environment colour, which the
                          material does not set (Set Env Color off): each draw's, a tint
    """
    if kind not in CLASS_KINDS:
        raise ValueError("make_class_material(%r): not one of %s" % (kind, ", ".join(CLASS_KINDS)))
    textured = kind not in ("tint",)
    if textured and image is None:
        raise ValueError("make_class_material(%r): needs an image" % kind)
    if kind in TWO_TEXTURE_KINDS and image2 is None:
        raise ValueError("make_class_material(%r): needs a second image (image2)" % kind)
    mat = _create_f3d_material(obj, "shaded_texture" if textured else "shaded_solid")
    mat.name = name
    f3d = mat.f3d_mat
    rdp = f3d.rdp_settings
    two = kind in TWO_TEXTURE_KINDS
    rdp.g_mdsft_cycletype = "G_CYC_2CYCLE" if two else "G_CYC_1CYCLE"
    rdp.g_fog = False
    rdp.g_cull_back = True
    rdp.g_cull_front = False
    rdp.g_tex_gen = kind == "envmap"
    rdp.g_mdsft_text_filt = "G_TF_POINT" if kind == "cel" else "G_TF_BILERP"   # a ramp's bands: hard edges
    rdp.g_lighting = True
    rdp.g_shade_smooth = True
    rdp.set_rendermode = True
    rdp.rendermode_advanced_enabled = False
    blended = kind in ("translucent_textured", "glow")
    if two:
        # The second cycle is the surface; the first passes the combiner on
        rdp.rendermode_preset_cycle_1, rdp.rendermode_preset_cycle_2 = "G_RM_PASS", "G_RM_AA_ZB_OPA_SURF2"
    elif kind == "decal":
        rdp.rendermode_preset_cycle_1, rdp.rendermode_preset_cycle_2 = "G_RM_AA_ZB_OPA_DECAL", "G_RM_AA_ZB_OPA_DECAL2"
    elif blended:
        rdp.rendermode_preset_cycle_1, rdp.rendermode_preset_cycle_2 = "G_RM_AA_ZB_XLU_SURF", "G_RM_AA_ZB_XLU_SURF2"
    else:
        rdp.rendermode_preset_cycle_1, rdp.rendermode_preset_cycle_2 = "G_RM_AA_ZB_OPA_SURF", "G_RM_AA_ZB_OPA_SURF2"
    one = ("0", "0", "0", "1")
    passed = (("0", "0", "0", "COMBINED"), ("0", "0", "0", "COMBINED"))
    cycle1, cycle2 = {
        "decal": ((("TEXEL0", "0", "SHADE", "0"), one), passed),
        "translucent_textured": ((("TEXEL0", "0", "SHADE", "0"), ("0", "0", "0", "PRIMITIVE")), passed),
        "glow": ((("TEXEL0", "0", "PRIMITIVE", "0"), ("0", "0", "0", "TEXEL0")), passed),
        # The textures are sampled in the first cycle only: in the second the RDP's
        # TEXEL0 input is Texture 1, and TEXEL1 the next pixel's Texture 0
        "detail": ((("TEXEL0", "0", "TEXEL1", "0"), one), (("COMBINED", "0", "SHADE", "0"), ("0", "0", "0", "COMBINED"))),
        "blend_alpha": ((("TEXEL1", "TEXEL0", "SHADE_ALPHA", "TEXEL0"), one),
                        (("COMBINED", "0", "SHADE", "0"), ("0", "0", "0", "COMBINED"))),
        "blend_color": ((("TEXEL1", "TEXEL0", "SHADE", "TEXEL0"), one),
                        (("COMBINED", "0", "PRIMITIVE", "0"), ("0", "0", "0", "COMBINED"))),
        "envmap": ((("TEXEL0", "0", "SHADE", "0"), one), passed),
        "cel": ((("TEXEL0", "0", "PRIMITIVE", "0"), one), passed),
        "tint": ((("ENVIRONMENT", "0", "SHADE", "0"), one), passed),
    }[kind]
    _set_combiner(f3d.combiner1, *cycle1)
    _set_combiner(f3d.combiner2, *cycle2)
    uses_prim = kind in ("translucent_textured", "glow", "blend_color", "cel")
    default_prim = {"translucent_textured": (1.0, 1.0, 1.0, 0.5), "glow": (1.0, 0.55, 0.2, 1.0)}
    f3d.set_prim = uses_prim
    f3d.prim_color = color or default_prim.get(kind, (1.0, 1.0, 1.0, 1.0))
    f3d.set_env = False                               # tint: the colour comes from each draw
    f3d.env_color = (1.0, 1.0, 1.0, 1.0)
    f3d.set_blend = False
    f3d.blend_color = (0.0, 0.0, 0.0, 0.5)
    if textured:
        tile = {"envmap": {"mirror": True}, "cel": {"wrap_s": False}}.get(kind, {})
        _set_texture(f3d.tex0, image, fmt, **tile)
        if kind == "cel":
            # Tiny3D's cel effect writes the lit colour's brightest channel x 128
            # into S (1/32 texels: 0..1020 texels): a shift of 7 maps it onto 8 texels
            f3d.tex0.S.shift = CEL_RAMP_SHIFT
    if kind in TWO_TEXTURE_KINDS:
        _set_texture(f3d.tex1, image2, fmt2, shift=-2 if kind == "detail" else 0)
    else:
        f3d.tex1.tex_set = False
    return mat


def load_image(path):
    """A PNG as a Blender image named after its file (the name Tiny3D's importer looks up)."""
    img = bpy.data.images.load(os.path.abspath(path), check_existing=True)
    img.name = os.path.basename(path)
    return img


def generated_image(name, kind, size=32):
    """A sample texture in Blender's memory only (no --assets): packed into the .blend."""
    palette, pixels = texture_pixels(kind, size)
    img = bpy.data.images.new(name, size, size, alpha=True)
    flat = []
    for y in range(size - 1, -1, -1):                # Blender's rows run bottom-up
        for x in range(size):
            r, g, b, a = palette[pixels[y * size + x]]
            flat += [r / 255.0, g / 255.0, b / 255.0, a / 255.0]
    img.pixels[:] = flat
    img.pack()
    return img


# ---- the template scene ---------------------------------------------------

def _box(name, size, location, collection):
    import bmesh
    me = bpy.data.meshes.new(name)
    obj = bpy.data.objects.new(name, me)
    collection.objects.link(obj)
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=size, verts=bm.verts)
    uv = bm.loops.layers.uv.new("UVMap")
    for f in bm.faces:                               # one texture repeat per face
        for loop, st in zip(f.loops, ((0, 0), (1, 0), (1, 1), (0, 1))):
            loop[uv].uv = st
    bm.to_mesh(me)
    bm.free()
    obj.location = location
    return obj


def _vertex_colours(obj, top, bottom):
    me = obj.data
    col = me.color_attributes.new("Col", "BYTE_COLOR", "CORNER")
    zs = [v.co.z for v in me.vertices]
    lo, hi = min(zs), max(zs)
    for li, loop in enumerate(me.loops):
        t = (me.vertices[loop.vertex_index].co.z - lo) / ((hi - lo) or 1.0)
        col.data[li].color = [bottom[i] + (top[i] - bottom[i]) * t for i in range(3)] + [1.0]
    me.color_attributes.active_color = col


NOTE = (
    "T3D model template (docs/ASSET_PIPELINE.md)\n"
    "1 Blender unit = %d engine units (MODEL_SCALE)\n"
    "Model at the origin, +Z up (the engine's +Y)\n"
    "Materials: t3d_opaque_textured, t3d_opaque_vcol,\n"
    "t3d_cutout, t3d_translucent (1-cycle, fog off)\n"
    "t3d_translucent: model_draw_translucent(), last\n"
    "Textures: PNGs in <game>/assets/ (top level)\n"
    "with a .mksprite sidecar (--format CI4)\n"
    "Export: tools/blender_model_export.py" % MODEL_SCALE_DEFAULT
)


def build_template(assets=None):
    """The template scene: the four materials on sample objects in a row along X,
    in the collection "T3D template", and the note."""
    version = ensure_fast64()
    scene = setup_scene(target_scene("T3D template"))
    coll = bpy.data.collections.new("T3D template")
    scene.collection.children.link(coll)

    images = {}
    for kind in ("stone", "grille"):
        name = "t3d_template_%s.png" % kind
        if assets:
            images[kind] = load_image(write_texture(os.path.join(assets, name), kind))
        else:
            images[kind] = generated_image(name, kind)

    samples = (
        ("opaque_textured", (1.0, 1.0, 1.0), None),
        ("opaque_vcol", (1.0, 1.0, 1.0), ((1.0, 0.85, 0.4), (0.6, 0.25, 0.1))),
        ("cutout", (1.0, 0.1, 1.0), None),
        ("translucent", (1.0, 0.1, 1.0), None),
    )
    for i, (kind, size, colours) in enumerate(samples):
        obj = _box("sample_" + kind, size, (i * 1.5, 0.0, size[2] / 2), coll)
        if colours:
            _vertex_colours(obj, colours[0], colours[1])
        image = images["stone"] if kind == "opaque_textured" else images["grille"] if kind == "cutout" else None
        make_material(kind, "t3d_" + kind, obj, image)

    curve = bpy.data.curves.new("note", "FONT")
    curve.body = NOTE
    curve.size = 0.12
    note = bpy.data.objects.new("note", curve)
    note.location = (0.0, -1.2, 0.0)
    coll.objects.link(note)
    print("MODEL_TEMPLATE,fast64=%s,blender=%s,materials=%d" % (version, bpy.app.version_string, len(samples)))
    return coll


def _cli(argv):
    import argparse
    parser = argparse.ArgumentParser(prog="model_template.py")
    parser.add_argument("--assets", help="a game's assets folder: write the sample textures there")
    parser.add_argument("--save", help="save the scene as this .blend")
    args = parser.parse_args(argv)
    build_template(args.assets)
    if args.save:
        bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(args.save))
        print("MODEL_TEMPLATE,saved,%s" % args.save)


if bpy is not None and __name__ == "__main__":
    _cli(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
