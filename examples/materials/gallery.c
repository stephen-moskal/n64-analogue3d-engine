// The materials example's scene (docs/MATERIALS.md): the gallery model, one
// object per material class on a floor, drawn by Tiny3D; a camera that steps
// from class to class (L / R, D-Left / D-Right) or shows all of them (A),
// orbits with the stick and zooms with C-Up / C-Down; B turns the scene's fog
// on and off. The HUD names the class, how it is made, and the frame's three
// clocks (CPU, RSP span, RDP: debug builds measure them).
//
// What Fast64 cannot say, the scene sets in code after the load: the additive
// blend and cel shading (model_set_material()), the scroll
// (model_set_scroll()), the outline (model_draw_outline()) and the tints (the
// tint material leaves its environment colour to each draw:
// rdpq_set_env_color() before it). The class that blends two textures by the
// vertex colour is drawn in an unlit pass of its own, the rest in one lit pass.
//
// For the tour's measurements (tour.c) the scene draws, instead of the
// gallery, full-screen layers of one class from the second model (layers.glb);
// for its checks, layers of materials that follow each other in one draw (a
// part list, and the instance table's batch draw of every layer).

#include "materials.h"
#include "engine/engine.h"
#include "engine/util.h"
#include "engine/rsp_span.h"
#include "debug/engine_debug.h"
#include "debug/profiler.h"
#include "render/atmosphere.h"
#include "render/camera.h"
#include "model/model_instances.h"
#include "ui/text.h"
#include <math.h>
#include <string.h>

const ClassInfo material_classes[CLS_COUNT] = {
    [CLS_OPAQUE]      = {"opaque",      "Opaque",                 "1 cycle: Texture 0 x lit colour"},
    [CLS_VCOL]        = {"vcol",        "Vertex colour",          "1 cycle: the lit vertex colour"},
    [CLS_CUTOUT]      = {"cutout",      "Cut-out",                "Cutout: texel alpha against 0.5"},
    [CLS_DECAL]       = {"decal",       "Decal",                  "Opaque Decal: on the slab, no Z fight"},
    [CLS_TRANSLUCENT] = {"translucent", "Translucent",            "Transparent: blended, no Z write"},
    [CLS_ADDITIVE]    = {"additive",    "Additive",               "code: MODEL_BLEND_ADD"},
    [CLS_DETAIL]      = {"detail",      "Detail texture",         "2 cycles: Texture 0 x Texture 1"},
    [CLS_BLEND_ALPHA] = {"blend_alpha", "Blend by vertex alpha",  "2 cycles: by Alpha; drawn unfogged"},
    [CLS_BLEND_COLOR] = {"blend_color", "Blend by vertex colour", "2 cycles: by Col; an unlit pass"},
    [CLS_MIPMAP]      = {"mipmap",      "Mip levels",             "right: --mipmap BOX; left: none"},
    [CLS_ENVMAP]      = {"envmap",      "Environment map",        "Texture Gen: Texture 0 by normal"},
    [CLS_CEL]         = {"cel",         "Cel shading",            "code: MODEL_VFX_CEL_COLOR, a ramp"},
    [CLS_OUTLINE]     = {"outline",     "Outline",                "code: model_draw_outline()"},
    [CLS_SCROLL]      = {"scroll",      "Scrolling texture",      "code: model_set_scroll()"},
    [CLS_TINT]        = {"tint",        "Tint per draw",          "Set Env Color off: the draw's"},
};

// The camera at a class: in front of it (+Z), a little above
#define STOP_DISTANCE      220.0f
#define STOP_ELEVATION     0.35f
#define STOP_TARGET_Y      40.0f
#define OVERVIEW_DISTANCE  900.0f
#define OVERVIEW_ELEVATION 0.80f
#define CAMERA_GLIDE       5.0f       // per second: how fast the camera's target follows a new stop
#define ORBIT_SPEED        1.6f       // radians per second at full stick
#define ZOOM_SPEED         320.0f     // units per second
#define CAMERA_DIST_MIN    80.0f
#define CAMERA_DIST_MAX    1400.0f
#define CAMERA_EL_MIN      0.05f
#define CAMERA_EL_MAX      1.40f
// The classes that are seen better from elsewhere: the ground patches from
// above, the mip strips along their length from low down
static const struct { int cls; float elevation, distance; } STOP_VIEWS[] = {
    {CLS_BLEND_ALPHA, 0.95f, 200.0f}, {CLS_BLEND_COLOR, 0.95f, 200.0f}, {CLS_MIPMAP, 0.22f, 150.0f},
};
// The effects set in code
#define SCROLL_S           6.0f       // texels per second
#define SCROLL_T           -2.0f
#define OUTLINE_SIZE       16         // model_draw_outline()'s size (Tiny3D's units)
#define TINT_COPIES        3
#define TINT_SPACING       51.2f      // the tint cube's copies, 0.8 Blender units apart
static const color_t TINTS[TINT_COPIES] = {{0xE0, 0x50, 0x40, 0xFF}, {0x50, 0xC0, 0x60, 0xFF},
                                           {0x50, 0x70, 0xE0, 0xFF}};
static const color_t OUTLINE_COLOR = {0x10, 0x10, 0x18, 0xFF};
// The fog (B): a stop's class is under half fogged, the far side of the gallery gone
static const color_t FOG_COLOR = {0x90, 0xA0, 0xB8, 0xFF};
#define FOG_NEAR           60.0f
#define FOG_FAR            520.0f
// Measuring: layers.glb's quads (2 x 2 Blender units: 128 engine units across,
// facing +Z), each stretched past the screen's edges at its depth, far to near
#define LAYERS_MAX         8
#define LAYER_HALF         64.0f
#define LAYER_MARGIN       1.15f
#define LAYER_CAMERA_Z     400.0f
#define LAYER_STEP_Z       60.0f
#define PARTS_MAX          64
// The HUD: the class at the top, the clocks and the controls in two lines at the bottom
#define HUD_X              16
#define HUD_TOP_Y          22
#define HUD_LINE           12
#define HUD_BOTTOM_Y       (ENGINE_SCREEN_H - 38)
// The tour's check of materials that follow each other in one draw ("pairs"):
// a 2-cycle material, then a mipmapped one, then a 2-cycle one without a
// texture, then the mipmapped one again; a fogless material, then the fog's
// return before a textured one and a mipmapped one (TINY3D_FINDINGS R9)
static const char *const PAIR_LAYERS[] = {"detail", "mipmap", "solid2", "mipmap", "blend_alpha", "mipmap_off", "mipmap"};
#define PAIRS_MAX          8
_Static_assert(ARRAY_LEN(PAIR_LAYERS) <= PAIRS_MAX, "the pairs' part list holds PAIR_LAYERS");

static const ActionBinding bindings[] = {
    BIND(ACT_PREV, BTN_L), BIND(ACT_PREV, BTN_D_LEFT), BIND(ACT_NEXT, BTN_R), BIND(ACT_NEXT, BTN_D_RIGHT),
    BIND(ACT_OVERVIEW, BTN_A), BIND(ACT_FOG, BTN_B), BIND(ACT_ZOOM_IN, BTN_C_UP), BIND(ACT_ZOOM_OUT, BTN_C_DOWN),
    BIND_AXIS(ACT_ORBIT_X, AXIS_STICK_X, 1), BIND_AXIS(ACT_ORBIT_Y, AXIS_STICK_Y, 1),
};
static ActionContext controls;

static Model      gallery, layers;
static T3DMat4FP *gallery_matrix;           // the gallery never moves: the identity, its own
static uint16_t   opaque_list[PARTS_MAX], translucent_list[PARTS_MAX];
static int        opaque_count, translucent_count;
static int        class_part[CLS_COUNT];    // the gallery part the camera looks at
static int        tint_part, outline_part, blend_color_part;
static vec3_t     stop_target;              // the camera glides its target here
static int        stop;                     // a class, or GALLERY_OVERVIEW
static bool       fog_on, hud_on;
// Measuring (gallery_set_layers)
static bool       layer_mode;
static int        layer_part, layer_base, layer_count;
static bool       layer_unlit, layer_outline, layer_tint;
static float      layer_scale[LAYERS_MAX];
static uint16_t   pair_list[PAIRS_MAX];
static int        pair_count;                // > 0: the layers are the pairs' part list
static bool       layer_batch;               // the layers are copies of the whole layers model (an instance table)
static ModelInstances batch = MODEL_INSTANCES_EMPTY;
static int        batch_first;               // its LAYERS_MAX instances' first index

// ---- The effects Fast64 cannot say, set after the load ----

static void set_classes(Model *m) {
    model_set_material(m, model_material_find(m, "m_additive"), &MODEL_MATERIAL_OPTS(.blend = MODEL_BLEND_ADD));
    model_set_material(m, model_material_find(m, "m_cel"), &MODEL_MATERIAL_OPTS(.vertex_fx = MODEL_VFX_CEL_COLOR));
    model_set_scroll(m, model_material_find(m, "m_scroll"), SCROLL_S, SCROLL_T);
}

// The gallery's parts in two lists, in the module's order (a model's decal
// parts come after its other opaque parts: a part list draws in its own order,
// so a decal must follow the surface under it). The tint cube and the patch
// blended by vertex colour are drawn apart
static void sort_parts(void) {
    opaque_count = translucent_count = 0;
    for (int i = 0; i < gallery.parts && i < PARTS_MAX; i++) {
        if (i == tint_part || i == blend_color_part) continue;
        if (model_part_translucent(&gallery, i)) translucent_list[translucent_count++] = (uint16_t)i;
        else opaque_list[opaque_count++] = (uint16_t)i;
    }
}

// ---- The camera ----

static void stop_pose(Camera *cam) {
    if (stop == GALLERY_OVERVIEW) {
        stop_target = (vec3_t){0.0f, 0.0f, 0.0f};
        cam->distance = OVERVIEW_DISTANCE;
        cam->elevation = OVERVIEW_ELEVATION;
        cam->azimuth = 0.0f;
        cam->dirty = true;
        return;
    }
    ModelBox box;
    model_part_bounds(&gallery, class_part[stop], &box);
    float c[3];
    model_box_center(&box, c);
    stop_target = (vec3_t){c[0], c[1] > STOP_TARGET_Y ? c[1] : STOP_TARGET_Y, c[2]};
    cam->distance = STOP_DISTANCE;
    cam->elevation = STOP_ELEVATION;
    for (unsigned i = 0; i < ARRAY_LEN(STOP_VIEWS); i++) {
        if (STOP_VIEWS[i].cls != stop) continue;
        cam->distance = STOP_VIEWS[i].distance;
        cam->elevation = STOP_VIEWS[i].elevation;
        stop_target.y = c[1];
    }
    cam->azimuth = 0.0f;
    cam->dirty = true;
}

void gallery_set_stop(int cls) {
    stop = (cls >= 0 && cls < CLS_COUNT) ? cls : GALLERY_OVERVIEW;
    Camera *cam = &gallery_scene_get()->camera;
    stop_pose(cam);
    cam->target = stop_target;      // at once (the tour's pictures); the controls glide
}

void gallery_set_fog(bool on) {
    fog_on = on;
    atmosphere_set_fog_color(FOG_COLOR);
    atmosphere_set_fog_near(FOG_NEAR);
    atmosphere_set_fog_far(FOG_FAR);
    atmosphere_set_fog_enabled(on);
    gallery_scene_get()->bg_color = on ? FOG_COLOR : (color_t){0x28, 0x2C, 0x38, 0xFF};
}

void gallery_hud(bool on) { hud_on = on; }

// ---- Measuring ----

static int layer_find(const char *name) {
    char full[32] = "L_";
    strncat(full, name, sizeof(full) - 3);
    return model_part_find(&layers, full);
}

void gallery_set_layers(const char *name, int count) {
    Camera *cam = &gallery_scene_get()->camera;
    layer_count = pair_count = 0;
    layer_batch = false;
    for (int k = 0; k < LAYERS_MAX; k++) model_instances_show(&batch, batch_first + k, false);
    layer_mode = name != NULL;
    if (!layer_mode) {
        camera_set_mode(cam, CAMERA_MODE_ORBITAL);
        gallery_set_stop(stop);
        return;
    }
    layer_outline = strcmp(name, "outline") == 0;
    layer_part = layer_find(layer_outline || strcmp(name, "outline_off") == 0 ? "outline" : name);
    layer_base = strcmp(name, "decal") == 0 ? layer_find("decal_base") : -1;
    layer_unlit = strcmp(name, "blend_color") == 0;
    layer_tint = strcmp(name, "tint") == 0;
    if (strcmp(name, "pairs") == 0) {
        for (unsigned i = 0; i < ARRAY_LEN(PAIR_LAYERS); i++) {
            const int part = layer_find(PAIR_LAYERS[i]);
            if (part >= 0) pair_list[pair_count++] = (uint16_t)part;
        }
        layer_part = pair_count ? pair_list[0] : -1;
    }
    layer_batch = strcmp(name, "batch") == 0 && batch.table.slot;
    if (layer_batch) layer_part = 0;
    layer_count = layer_part < 0 ? 0 : (count < LAYERS_MAX ? count : LAYERS_MAX);
    // Each layer a little wider than the view at its depth
    const float half_w = tanf(0.5f * cam->fov_y) * cam->aspect;
    for (int k = 0; k < layer_count; k++) {
        const float s = LAYER_MARGIN * (LAYER_CAMERA_Z + k * LAYER_STEP_Z) * half_w / LAYER_HALF;
        layer_scale[k] = s;
        if (layer_batch) {
            model_instances_set(&batch, batch_first + k, &(vec3_t){0.0f, 0.0f, -k * LAYER_STEP_Z},
                                &(vec3_t){0.0f, 0.0f, 0.0f}, &(vec3_t){s, s, s});
            model_instances_show(&batch, batch_first + k, true);
        }
    }
    camera_set_fixed(cam, (vec3_t){0.0f, 0.0f, LAYER_CAMERA_Z}, (vec3_t){0.0f, 0.0f, 0.0f});
    camera_set_mode(cam, CAMERA_MODE_FIXED);
}

int gallery_layers_drawn(void) { return layer_count; }

static void draw_layers(void) {
    const ModelPassOpts opts = MODEL_PASS_OPTS(.fog = fog_on);
    if (!model_pass_begin_ex(scene_view_camera(), layer_unlit ? NULL : scene_view_light(), &opts)) return;
    if (layer_batch) {
        // Every opaque layer of the model, each material set once for all copies
        model_instances_draw(&batch, scene_view_camera());
        model_pass_end();
        return;
    }
    T3DMat4FP *m = model_frame_matrices(layer_count);
    // Far to near: each layer passes the Z test of the one behind it, so every one is filled
    for (int k = layer_count - 1; m && k >= 0; k--) {
        const float s = layer_scale[k];
        model_matrix_st(&m[k], &(vec3_t){s, s, s}, &(vec3_t){0.0f, 0.0f, -k * LAYER_STEP_Z});
        if (layer_base >= 0) model_draw_part(&layers, layer_base, &m[k]);     // the decal's surface
        if (layer_tint) rdpq_set_env_color(TINTS[k % TINT_COPIES]);
        if (pair_count) model_draw_part_list(&layers, pair_list, pair_count, &m[k]);     // one draw
        else model_draw_part(&layers, layer_part, &m[k]);
        if (layer_outline) model_draw_outline(&layers, layer_part, &m[k], OUTLINE_COLOR, OUTLINE_SIZE);
    }
    model_pass_end();
}

// ---- The scene ----

static void gallery_init(Scene *scene) {
    model_start();
    model_load(&gallery, GALLERY_PATH);
    model_load(&layers, LAYERS_PATH);
    set_classes(&gallery);
    set_classes(&layers);
    gallery_matrix = model_matrix_alloc();
    // The batch check's copies of the layers model: hidden until the tour shows them
    if (model_instances_init(&batch, &MODEL_INSTANCES_DEF(.capacity = LAYERS_MAX, .kinds = 1))) {
        const int kind = model_instances_add_model(&batch, &layers);
        batch_first = -1;
        for (int k = 0; k < LAYERS_MAX; k++) {
            const int i = model_instances_add(&batch, &MODEL_INSTANCE(.kind = (uint8_t)kind,
                                                                      .flags = MODEL_INSTANCE_HIDDEN));
            if (batch_first < 0) batch_first = i;
        }
    }
    for (int c = 0; c < CLS_COUNT; c++) class_part[c] = model_part_find(&gallery, material_classes[c].id);
    tint_part = class_part[CLS_TINT];
    outline_part = class_part[CLS_OUTLINE];
    blend_color_part = class_part[CLS_BLEND_COLOR];
    sort_parts();

    camera_set_orbit_limits(&scene->camera, CAMERA_EL_MIN, CAMERA_EL_MAX, CAMERA_DIST_MIN, CAMERA_DIST_MAX);
    layer_mode = false;
    layer_count = 0;
    hud_on = true;
    gallery_set_fog(false);
    gallery_set_stop(CLS_OPAQUE);
    camera_update(&scene->camera);

    action_context_init(&controls, "Gallery", 0, CTX_CONSUME, bindings, ARRAY_LEN(bindings));
    action_push_context(0, &controls);
}

static void gallery_update(Scene *scene, float dt) {
    Camera *cam = &scene->camera;
    if (layer_mode) return;                 // measuring: the camera is fixed
    if (action_pressed(0, ACT_NEXT)) {
        stop = stop == GALLERY_OVERVIEW ? 0 : (stop + 1) % CLS_COUNT;
        stop_pose(cam);
    }
    if (action_pressed(0, ACT_PREV)) {
        stop = stop == GALLERY_OVERVIEW ? CLS_COUNT - 1 : (stop + CLS_COUNT - 1) % CLS_COUNT;
        stop_pose(cam);
    }
    if (action_pressed(0, ACT_OVERVIEW)) {
        static int last = CLS_OPAQUE;
        if (stop != GALLERY_OVERVIEW) last = stop;
        stop = stop == GALLERY_OVERVIEW ? last : GALLERY_OVERVIEW;
        stop_pose(cam);
    }
    if (action_pressed(0, ACT_FOG)) gallery_set_fog(!fog_on);
    camera_orbit(cam, -action_value(0, ACT_ORBIT_X) * ORBIT_SPEED * dt, action_value(0, ACT_ORBIT_Y) * ORBIT_SPEED * dt);
    camera_zoom(cam, (action_value(0, ACT_ZOOM_OUT) - action_value(0, ACT_ZOOM_IN)) * ZOOM_SPEED * dt);
    // The target glides to the stop
    const float k = 1.0f - expf(-CAMERA_GLIDE * dt);
    cam->target = (vec3_t){cam->target.x + (stop_target.x - cam->target.x) * k,
                           cam->target.y + (stop_target.y - cam->target.y) * k,
                           cam->target.z + (stop_target.z - cam->target.z) * k};
    cam->dirty = true;
}

// The cube that takes its colour from the draw, three times
static void draw_tints(void) {
    T3DMat4FP *m = tint_part >= 0 ? model_frame_matrices(TINT_COPIES) : NULL;
    for (int k = 0; m && k < TINT_COPIES; k++) {
        model_matrix_st(&m[k], &(vec3_t){1.0f, 1.0f, 1.0f}, &(vec3_t){(k - 1) * TINT_SPACING, 0.0f, 0.0f});
        rdpq_set_env_color(TINTS[k]);       // its material sets no environment colour
        model_draw_part(&gallery, tint_part, &m[k]);
    }
}

static void gallery_draw(Scene *scene) {
    if (layer_mode) {
        if (layer_count) draw_layers();
        return;
    }
    const Camera *cam = scene_view_camera();
    const ModelPassOpts opts = MODEL_PASS_OPTS(.fog = fog_on);
    // Two textures blended by the vertex colour take the shade colour as the
    // blend: lit, the light would move it. An unlit pass of its own
    if (blend_color_part >= 0 && model_pass_begin_ex(cam, NULL, &opts)) {
        model_draw_part(&gallery, blend_color_part, gallery_matrix);
        model_pass_end();
    }
    if (model_pass_begin_ex(cam, scene_view_light(), &opts)) {
        model_draw_part_list(&gallery, opaque_list, opaque_count, gallery_matrix);
        draw_tints();
        if (outline_part >= 0) model_draw_outline(&gallery, outline_part, gallery_matrix, OUTLINE_COLOR, OUTLINE_SIZE);
        // Blended parts last, after every opaque surface: the glass and the glow
        model_draw_part_list(&gallery, translucent_list, translucent_count, gallery_matrix);
        model_pass_end();
    }
    (void)scene;
}

static void gallery_post_draw(Scene *scene) {
    (void)scene;
    if (!hud_on) return;
    const color_t white = {0xFF, 0xFF, 0xFF, 0xFF}, grey = {0xC0, 0xC8, 0xD8, 0xFF};
    TextBoxConfig line = {.x = HUD_X, .y = HUD_TOP_Y, .font_id = FONT_UI_MONO, .color = white};
    if (layer_mode) return;                 // measuring: the frame holds what is measured only
    if (stop == GALLERY_OVERVIEW) {
        text_draw_fmt(&line, "%d material classes%s", CLS_COUNT, fog_on ? ", fogged" : "");
    } else {
        text_draw_fmt(&line, "%d/%d %s%s", stop + 1, CLS_COUNT, material_classes[stop].title, fog_on ? ", fogged" : "");
        line.y += HUD_LINE;
        line.color = grey;
        text_draw(&line, material_classes[stop].how);
    }
    // The frame's three clocks: debug builds measure them (docs/RENDER_PATHS.md, section 3)
    line.y = HUD_BOTTOM_Y;
    line.color = white;
#if ENGINE_PROFILE
    RspSpanStats span;
    engine_rsp_span(&span);
    const RdpCounters *rdp = profiler_rdp_get();
    text_draw_fmt(&line, "CPU %5.2f  RSP %5.2f  RDP %5.2f ms", (double)profiler_cpu_ms(),
                  span.available ? span.avg_us / 1000.0 : -1.0, rdp->available ? (double)rdp->busy_ms : -1.0);
#else
    text_draw(&line, "clocks: debug builds");
#endif
    line.y += HUD_LINE;
    line.color = grey;
    text_draw(&line, "L/R class  A all  stick orbit  C zoom  B fog");
}

static void gallery_cleanup(Scene *scene) {
    (void)scene;
    action_pop_context(0, &controls);
    model_instances_free(&batch);           // before the model it draws
    model_free(&gallery);
    model_free(&layers);
    model_matrix_free(gallery_matrix);
    gallery_matrix = NULL;
    model_release();
}

static Scene gallery_scene = {
    .name         = "Materials",
    .bg_color     = {0x28, 0x2C, 0x38, 0xFF},
    .on_init      = gallery_init,
    .on_update    = gallery_update,
    .on_draw      = gallery_draw,
    .on_post_draw = gallery_post_draw,
    .on_cleanup   = gallery_cleanup,
};

Scene *gallery_scene_get(void) { return &gallery_scene; }
