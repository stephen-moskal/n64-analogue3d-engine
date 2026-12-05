// Mesh viewer (ROADMAP_v2 Phase 3 S4, docs/VIEWER.md): one mesh on the floor
// under an orbital camera, with what a developer wants to know about it. It
// draws one mesh per frame, so nothing here is pinned (ENGINE_HOT*).

#include "viewer_scene.h"
#include "game_menu.h"
#include "game_settings.h"
#include "game_textures.h"
#include <libdragon.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include "../render/mesh_defs.h"
#include "../render/cube.h"
#include "../render/floor.h"
#include "../render/shadow.h"
#include "../render/texture.h"
#include "../render/atmosphere.h"
#include "../input/action.h"
#include "../ui/menu.h"
#include "../ui/menu_driver.h"
#include "../ui/text.h"
#include "../ui/ui_hud.h"
#include "../ui/ui_layer.h"
#include "../ui/ui_style.h"
#include "../debug/engine_debug.h"
#include "../debug/profiler.h"
#include "../engine/engine.h"
#include "../engine/engine_config.h"
#include "../engine/util.h"
#if ENGINE_T3D
#include "../model/model.h"         // Tiny3D builds: rom:/models/*.t3dm after the meshes (Phase 4 T4)
#endif

// ------------------------------------------------------------------------
// Runtime meshes from the ROM (shared with Bench = Assets)
// ------------------------------------------------------------------------

static int heap_used(void) {
    heap_stats_t hs;
    sys_get_heap_stats(&hs);
    return hs.used;
}

// Shared by the viewer and Bench = Assets (never live together)
static AssetList files;                     // the .mesh files in rom:/meshes/, sorted
static AssetSlot slot;                      // the one file loaded

const AssetList *viewer_scan_meshes(void) {
    asset_list_clear(&files);
    dir_t d;
    // 0: an entry; -1: the end; below: no such directory
    for (int r = dir_findfirst(ASSET_DIR, &d); r == 0; r = dir_findnext(ASSET_DIR, &d)) {
        if (d.d_type == DT_REG) asset_list_add(&files, d.d_name);
    }
    return &files;
}

// Frames still queued may load texels from the sprites: mesh_textures_free()
// hands them back to the heap once the RDP is past them (D43), no wait here
void viewer_free_mesh(void) {
    if (slot.live) mesh_cleanup(&slot.mesh);
    slot.live = false;
    mesh_textures_free(&slot.tex);
    slot.load = (AssetLoad){.status = MESH_LOAD_IO, .file_bytes = -1};
}

const AssetSlot *viewer_load_mesh(const char *name, const char *tex_row) {
    viewer_free_mesh();
    AssetLoad *r = &slot.load;
    char path[sizeof(ASSET_DIR) + ASSET_NAME_MAX + 1];
    snprintf(path, sizeof(path), "%s/%s", ASSET_DIR, name);
    // A file that is not in the ROM never reaches the loader (libdragon's
    // file helpers assert on a missing file in debug builds)
    struct stat st;
    if (stat(path, &st) != 0) {
        mesh_init(&slot.mesh);
        return &slot;
    }
    r->file_bytes = (int)st.st_size;

    mesh_placement_reset();                // placed like the first mesh of a scene (D26)
    MeshTextures *tex = &slot.tex;
    mesh_textures_init(tex, &MESH_TEXTURES_CONFIG(.log_row = tex_row));   // rom:/<name>.sprite, slots 8-15
    int heap0 = heap_used();
    uint32_t t0 = TICKS_READ();
    r->status = mesh_load(&slot.mesh, path, mesh_textures_resolve, tex);
    uint32_t ticks = (uint32_t)TICKS_DISTANCE(t0, TICKS_READ()) - tex->check_ticks;
    slot.live = true;                      // empty on failure: mesh_cleanup() is harmless
    r->load_us = (uint32_t)((uint64_t)ticks * 1000000u / TICKS_PER_SECOND);
    r->tex_bytes = tex->bytes;
    r->heap_bytes = heap_used() - heap0 - r->tex_bytes;
    r->tex_missing = tex->failed;
    r->tex_size = tex->mismatched;
    return &slot;
}

// ------------------------------------------------------------------------
// Configuration
// ------------------------------------------------------------------------

#define VIEWER_RADIUS     100.0f    // world radius every mesh's bounding sphere is scaled to
#define VIEWER_DISTANCE   360.0f    // camera distance after a reset (the sphere fills ~half the height)
#define VIEWER_ELEVATION  0.35f
#define VIEWER_AIM_DROP   30.0f     // the camera aims this far below the centre: the mesh clears the HUD
#define ORBIT_SPEED       2.5f      // radians per second at full deflection
#define ZOOM_SPEED        300.0f    // units per second
#define SPIN_SPEED        0.6f      // turntable, radians per second
#define DRAW_AVG_FRAMES   16        // draw time: exponential average over ~16 frames
#define HUD_REFRESH       10        // frames between HUD updates (~6 Hz)
#define HUD_RENDER_BUDGET 3         // text lines re-rendered per frame at most

static const color_t VIEWER_BG = {0x28, 0x2C, 0x38, 0xFF};

// ------------------------------------------------------------------------
// Controls (docs/INPUT.md): a context of the viewer's own, for every player;
// D-Up / D-Down stay free for the engine's debug context below it
// ------------------------------------------------------------------------

enum {
    VACT_ORBIT_X = ACTION_GAME_FIRST, VACT_ORBIT_Y,
    VACT_ZOOM_IN, VACT_ZOOM_OUT,
    VACT_NEXT, VACT_PREV,
    VACT_LIGHT_NEXT, VACT_LIGHT_PREV,
    VACT_ATMOS,
    VACT_SPIN,
    VACT_RESET,
    VACT_SHADING,
    VACT_MENU,
    VACT_END
};
#define VIEWER_ACTION_COUNT (VACT_END - ACTION_GAME_FIRST)
_Static_assert(VACT_END <= ACTION_MAX, "the viewer's actions fit");

static const ActionBinding viewer_bindings[] = {
    BIND_AXIS(VACT_ORBIT_X, AXIS_STICK_X, 1),
    BIND_AXIS(VACT_ORBIT_Y, AXIS_STICK_Y, 1),
    BIND(VACT_ZOOM_IN,    BTN_C_UP),
    BIND(VACT_ZOOM_OUT,   BTN_C_DOWN),
    BIND(VACT_NEXT,       BTN_D_RIGHT),
    BIND(VACT_PREV,       BTN_D_LEFT),
    BIND(VACT_LIGHT_NEXT, BTN_R),
    BIND(VACT_LIGHT_PREV, BTN_L),
    BIND(VACT_ATMOS,      BTN_Z),
    BIND(VACT_SPIN,       BTN_A),
    BIND(VACT_RESET,      BTN_B),
    BIND(VACT_SHADING,    BTN_C_RIGHT),
    BIND(VACT_MENU,       BTN_START),               // the Start menu (game_menu.h)
};
_Static_assert(ARRAY_LEN(viewer_bindings) <= ACTION_MAX_BINDINGS, "the viewer's bindings fit a context");

// The Input overlay page shows them while the viewer runs; the game's own
// come back when the next scene starts (scene_init(), F23)
static const char *const viewer_action_names[VIEWER_ACTION_COUNT] = {
    [VACT_ORBIT_X - ACTION_GAME_FIRST]    = "Orbit X",
    [VACT_ORBIT_Y - ACTION_GAME_FIRST]    = "Orbit Y",
    [VACT_ZOOM_IN - ACTION_GAME_FIRST]    = "Zoom In",
    [VACT_ZOOM_OUT - ACTION_GAME_FIRST]   = "Zoom Out",
    [VACT_NEXT - ACTION_GAME_FIRST]       = "Next Mesh",
    [VACT_PREV - ACTION_GAME_FIRST]       = "Prev Mesh",
    [VACT_LIGHT_NEXT - ACTION_GAME_FIRST] = "Next Light",
    [VACT_LIGHT_PREV - ACTION_GAME_FIRST] = "Prev Light",
    [VACT_ATMOS - ACTION_GAME_FIRST]      = "Atmosphere",
    [VACT_SPIN - ACTION_GAME_FIRST]       = "Spin",
    [VACT_RESET - ACTION_GAME_FIRST]      = "Reset View",
    [VACT_SHADING - ACTION_GAME_FIRST]    = "Shading",
    [VACT_MENU - ACTION_GAME_FIRST]       = "Menu",
};
static ActionContext viewer_ctx;

// The Start menu here (the game's), as in every scene that offers it: the
// system options, Debug Text (the HUD) and Reset Scene; the rest is greyed
// out while the viewer runs. The scene is left through Debug > Scene
static const SettingId viewer_options[] = {
    GAME_MENU_SYSTEM_OPTIONS, SETTING_DEBUG_TEXT, SETTING_RESET_SCENE,
};

// ------------------------------------------------------------------------
// Light presets (L/R): what shows a mesh's normals and materials. The
// atmosphere preset (Z) tints the sun with its own colour.
// ------------------------------------------------------------------------

typedef struct {
    const char *name;
    float dir[3];               // toward the light, normalised when applied
    float intensity;
    float ambient;
    bool  points;               // two coloured point lights beside the mesh
    bool  shadow;               // projected shadow
} ViewerLight;

static const ViewerLight light_presets[] = {
    {"Default",  { 1.0f, 1.0f,  1.0f}, 1.0f, 0.15f, false, true},   // lighting_init()'s sun
    {"Overhead", { 0.1f, 1.0f,  0.2f}, 1.0f, 0.15f, false, true},
    {"Side",     { 1.0f, 0.35f, 0.0f}, 1.0f, 0.10f, false, true},   // one half lit: normals, silhouette
    {"Back",     {-0.3f, 0.6f, -1.0f}, 1.0f, 0.25f, false, true},   // from behind the default view
    {"Flat",     { 1.0f, 1.0f,  1.0f}, 0.0f, 0.95f, false, false},  // base colours, no shading
    {"Points",   { 1.0f, 1.0f,  1.0f}, 0.3f, 0.10f, true,  true},   // the point-light path
};
#define LIGHT_PRESET_COUNT ARRAY_LEN(light_presets)

// ------------------------------------------------------------------------
// The list: the built-in shapes, then the files
// ------------------------------------------------------------------------

typedef struct {
    const char *name;
    const Mesh *(*get)(void);
} ViewerBuiltin;

static const ViewerBuiltin builtins[] = {
    {"pillar",   mesh_defs_get_pillar},
    {"platform", mesh_defs_get_platform},
    {"pyramid",  mesh_defs_get_pyramid},
    {"sphere",   mesh_defs_get_sphere},
    {"cube",     cube_get_mesh},            // textured: slots 0-5, declared by the scene (game_textures.h)
};
#define BUILTIN_COUNT ARRAY_LEN(builtins)

// ------------------------------------------------------------------------
// State. The selection and the presets survive a soft reset and leaving the
// scene (a Reset Soak reloads the file on show); the view does not.
// ------------------------------------------------------------------------

static int           sel;                   // entry shown: builtins first, then files
static int           light_idx;
static int           atmos_idx;             // 0 off, 1.. ATMOSPHERE_PRESET_COUNT: preset - 1
static const Mesh   *shown;                 // NULL: nothing to draw (a failed load)
static AssetLoad     load;                  // of the file shown (the loaded mesh is `slot`, above)
static AssetCounts   counts;
static AssetBlock    block;
static AssetFit      fit;
static float         yaw;
static bool          spin = true;
static float         draw_us_avg;
static uint32_t      draw_frames;           // frames the shown mesh was drawn

// HUD: two panels of cached text (docs/UI.md)
static HudPanel hud_top, hud_bot;
static bool     hud_ready;
static bool     hud_changed;            // the mesh or a preset changed: refresh now, not at the next due frame
static int      hl_title, hl_presets, hl_geom, hl_mat, hl_load, hl_block, hl_perf, hl_keys1, hl_keys2;
static float    hud_fps;
static uint32_t hud_fps_ticks;

#if ENGINE_T3D
// Tiny3D models (docs/MODELS.md), listed after the meshes: one loaded at a
// time, drawn by the module's pass, lit by the light preset (C-Right: unlit)
static AssetList        model_files;        // the .t3dm files in rom:/models/, sorted
static Model            model_shown;        // the model of the entry shown (empty otherwise)
static bool             model_selected;     // the entry shown is a model
static bool             model_unlit;        // C-Right on a model: the unlit pass (baked colours)
static AssetModelCounts model_counts;
static const T3DMat4FP *model_matrix;       // this frame's: the translucent pass after the floor uses it too
#define MODEL_ENTRIES   model_files.count
#else
#define MODEL_ENTRIES   0
#endif

static int entry_count(void) { return BUILTIN_COUNT + files.count + MODEL_ENTRIES; }

static const char *entry_name(int i) {
#if ENGINE_T3D
    if (i >= BUILTIN_COUNT + files.count) return model_files.names[i - BUILTIN_COUNT - files.count];
#endif
    return i < BUILTIN_COUNT ? builtins[i].name : files.names[i - BUILTIN_COUNT];
}

// ------------------------------------------------------------------------
// Presets
// ------------------------------------------------------------------------

static void apply_lighting(Scene *scene) {
    const ViewerLight *p = &light_presets[light_idx];
    LightConfig *L = &scene->lighting;
    lighting_init(L);                                      // sun colour, specular
    float len = sqrtf(p->dir[0] * p->dir[0] + p->dir[1] * p->dir[1] + p->dir[2] * p->dir[2]);
    for (int i = 0; i < 3; i++) {
        L->direction[i] = p->dir[i] / len;
        L->ambient[i] = p->ambient;
    }
    L->sun_intensity = p->intensity;
    if (atmos_idx > 0) {
        const LightingHint *hint = &atmosphere_get_preset((AtmospherePresetID)(atmos_idx - 1))->lighting;
        for (int i = 0; i < 3; i++) L->sun_color[i] = hint->sun_color[i];
    }
    L->point_light_count = 0;
    if (p->points) {
        static const vec3_t pos[2] = {{-160.0f, 40.0f, 60.0f}, {160.0f, 40.0f, 60.0f}};
        static const float col[2][3] = {{1.0f, 0.35f, 0.2f}, {0.25f, 0.45f, 1.0f}};
        for (int i = 0; i < 2; i++) {
            L->point_lights[i] = (PointLight){
                .position = pos[i], .color = {col[i][0], col[i][1], col[i][2]},
                .intensity = 1.5f, .radius = 450.0f, .active = true,
            };
        }
        L->point_light_count = 2;
    }
    L->shadow.mode = p->shadow ? SHADOW_PROJECTED : SHADOW_OFF;
    floor_shadow_decal(L);           // shadows as decals on the floor (Phase 3 S8)
    hud_changed = true;                                    // the preset names
}

static const char *atmos_name(void) {
    return atmos_idx > 0 ? atmosphere_get_preset((AtmospherePresetID)(atmos_idx - 1))->name : "Off";
}

static void apply_atmosphere(Scene *scene) {
    if (atmos_idx > 0) {
        const AtmospherePreset *p = atmosphere_get_preset((AtmospherePresetID)(atmos_idx - 1));
        atmosphere_apply_preset((AtmospherePresetID)(atmos_idx - 1));
        scene->bg_color = p->bg_color;
    } else {
        atmosphere_set_fog_enabled(false);
        atmosphere_set_sky_enabled(false);
        scene->bg_color = VIEWER_BG;
    }
}

// ------------------------------------------------------------------------
// The mesh shown
// ------------------------------------------------------------------------

static void reset_view(Scene *scene) {
    CameraConfig cfg = CAMERA_DEFAULT;
    cfg.distance  = VIEWER_DISTANCE;
    cfg.elevation = VIEWER_ELEVATION;
    cfg.target    = asset_fit_target(&fit);
    cfg.target.y -= VIEWER_AIM_DROP;
    camera_init(&scene->camera, &cfg);
    yaw = 0.0f;
}

static bool all_flat(void) { return mesh_get_shading_override() == MESH_SHADING_FLAT; }

// The draw time of the mesh being left, or of the shading being left, for the
// log (debug builds)
static void log_draw_time(void) {
    if (draw_frames < 60) return;
    debugf("VIEWER_DRAW,%d,%s%s,%lu,%.0f,%s\n", sel, sel < BUILTIN_COUNT ? "builtin:" : "",
           entry_name(sel), (unsigned long)draw_frames, draw_us_avg, all_flat() ? "all_flat" : "material");
}

static void release_loaded(void) {
    log_draw_time();
    draw_frames = 0;
    viewer_free_mesh();
    shown = NULL;
#if ENGINE_T3D
    model_free(&model_shown);               // after the frames that still draw it
    model_selected = false;
#endif
}

static const char *requested;      // viewer_scene_request(): shown at the next update

void viewer_scene_request(const char *name) { requested = name; }

static void select_entry(Scene *scene, int index);

// The requested entry, if the list has it: a name matches with or without its extension
static void show_requested(Scene *scene) {
    const char *want = requested;
    requested = NULL;
    size_t len = strlen(want);
    for (int i = 0; i < entry_count(); i++) {
        const char *name = entry_name(i);
        if (strncmp(name, want, len) == 0 && (name[len] == '\0' || name[len] == '.')) {
            if (i != sel) select_entry(scene, i);
            return;
        }
    }
}

#if ENGINE_T3D
// The model of entry `sel`: loaded with its time and heap, fitted to the view
// as a mesh is (its box's bounding sphere), logged as a VIEWER_MODEL row
static void select_model(Scene *scene) {
    const char *name = entry_name(sel);
    char path[sizeof(ASSET_MODEL_DIR) + ASSET_NAME_MAX + 1];
    snprintf(path, sizeof(path), "%s/%s", ASSET_MODEL_DIR, name);
    const int heap0 = heap_used();
    const uint32_t t0 = TICKS_READ();
    const bool ok = model_load(&model_shown, path);         // false: logged, an empty model
    const uint32_t ticks = (uint32_t)TICKS_DISTANCE(t0, TICKS_READ());
    model_selected = true;
    shown = NULL;
    load = (AssetLoad){
        .status = ok ? MESH_LOAD_OK : MESH_LOAD_IO, .file_bytes = ok ? (int)model_shown.file_bytes : -1,
        .heap_bytes = heap_used() - heap0, .load_us = (uint32_t)((uint64_t)ticks * 1000000u / TICKS_PER_SECOND),
    };
    const Model *m = &model_shown;
    model_counts = (AssetModelCounts){
        .parts = m->parts, .translucent = m->translucent_parts, .materials = m->materials,
        .textures = m->textures, .triangles = (long)m->triangles, .vertices = (long)m->vertices,
    };
    memcpy(model_counts.min, m->bounds.min, sizeof(model_counts.min));
    memcpy(model_counts.max, m->bounds.max, sizeof(model_counts.max));
    counts = (AssetCounts){0};
    block = (AssetBlock){0};
    float c[3];
    model_box_center(&m->bounds, c);
    fit = asset_fit((vec3_t){c[0], c[1], c[2]}, sqrtf(model_box_radius2(&m->bounds)), m->bounds.min[1],
                    VIEWER_RADIUS, FLOOR_Y);
    scene->camera.target = asset_fit_target(&fit);
    scene->camera.target.y -= VIEWER_AIM_DROP;
    scene->camera.dirty = true;
    draw_us_avg = 0.0f;
    draw_frames = 0;
    hud_changed = true;
    debugf("VIEWER_MODEL,%d,%s,%s,%d,%d,%d,%lu,%lu,%d,%lu,%d,%d,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f\n", sel, name,
           ok ? "ok" : "failed", m->parts, m->translucent_parts, m->materials, (unsigned long)m->triangles,
           (unsigned long)m->vertices, m->textures, (unsigned long)load.load_us, load.heap_bytes, load.file_bytes,
           (double)m->bounds.min[0], (double)m->bounds.max[0], (double)m->bounds.min[1], (double)m->bounds.max[1],
           (double)m->bounds.min[2], (double)m->bounds.max[2]);
}
#endif

static void select_entry(Scene *scene, int index) {
    release_loaded();
    int n = entry_count();
    sel = n > 0 ? ((index % n) + n) % n : 0;
#if ENGINE_T3D
    if (sel >= BUILTIN_COUNT + files.count) {
        select_model(scene);
        return;
    }
#endif
    if (sel < BUILTIN_COUNT) {
        shown = builtins[sel].get();
        load = (AssetLoad){.status = MESH_LOAD_OK, .file_bytes = -1, .heap_bytes = -1};
    } else {
        const AssetSlot *s = viewer_load_mesh(files.names[sel - BUILTIN_COUNT], "VIEWER_TEX");
        load = s->load;
        shown = (load.status == MESH_LOAD_OK && s->mesh.draw) ? &s->mesh : NULL;
    }
    counts = asset_counts(shown);
    block = asset_mesh_block(shown);
    fit = shown ? asset_fit(shown->bound_center, shown->bound_radius,
                            asset_min_y(shown->vertices, shown->vertex_count), VIEWER_RADIUS, FLOOR_Y)
                : asset_fit((vec3_t){0, 0, 0}, 0.0f, 0.0f, VIEWER_RADIUS, FLOOR_Y);
    // Keep the orbit, aim at the new mesh
    scene->camera.target = asset_fit_target(&fit);
    scene->camera.target.y -= VIEWER_AIM_DROP;
    scene->camera.dirty = true;
    draw_us_avg = 0.0f;
    draw_frames = 0;
    hud_changed = true;

    // The bounds are the mesh's own (local units, engine axes): with the fit
    // and the camera (docs/VIEWER.md) they give the view to compare with
    debugf("VIEWER,%d,%s%s,%s,%d,%d,%d,%lu,%d,%d,%d,%d,%d,%d,%d,%d,0x%04lx,0x%04lx,%d,%d,%d,"
           "%.4f,%.4f,%.4f,%.4f,%d,%s\n",
           sel, sel < BUILTIN_COUNT ? "builtin:" : "", entry_name(sel),
           sel < BUILTIN_COUNT ? "builtin" : mesh_load_status_name(load.status),
           counts.vertices, counts.triangles, counts.groups, (unsigned long)load.load_us,
           load.heap_bytes, load.file_bytes, load.tex_bytes, counts.planar, counts.curved,
           counts.materials, counts.textured, block.bytes, (unsigned long)block.colour_lo,
           (unsigned long)block.colour_hi, block.past_max, load.tex_missing, load.tex_size,
           shown ? shown->bound_center.x : 0.0f, shown ? shown->bound_center.y : 0.0f,
           shown ? shown->bound_center.z : 0.0f, shown ? shown->bound_radius : 0.0f,
           counts.smooth, counts.materials ? counts.shading : "-");
}

// ------------------------------------------------------------------------
// HUD
// ------------------------------------------------------------------------

// The bottom panel holds exactly its six monospace lines (each line's box:
// 8 rows above its baseline, 4 below, hud_panel_line), 8 rows above the
// screen's bottom edge
#define HUD_LINE_H   12
#define HUD_BOT_H    (6 * HUD_LINE_H)
#define HUD_BOT_Y    (ENGINE_SCREEN_H - 8 - HUD_BOT_H)
#define HUD_BOT_LINE(i) (HUD_BOT_Y + 8 + (i) * HUD_LINE_H)     // baseline of line i
_Static_assert(ASSET_HUD_CHARS == UI_SLOT_TEXT - 1, "asset_view.c formats HUD lines for a UI slot");

static void hud_setup(void) {
    if (hud_ready) return;
    const int w = ENGINE_SCREEN_W, half = (w - 12) / 2;
    hud_panel_init(&hud_top, 0, 2, w, 30, true, HUD_REFRESH, HUD_RENDER_BUDGET);
    hl_title   = hud_panel_line(&hud_top, 8, 14, w - 16, FONT_UI_VAR, ALIGN_CENTER);
    hl_presets = hud_panel_line(&hud_top, 8, 27, w - 16, FONT_UI_MONO, ALIGN_CENTER);
    hud_panel_init(&hud_bot, 0, HUD_BOT_Y, w, HUD_BOT_H, true, HUD_REFRESH, HUD_RENDER_BUDGET);
    hl_geom  = hud_panel_line(&hud_bot, 6, HUD_BOT_LINE(0), w - 12, FONT_UI_MONO, ALIGN_LEFT);
    hl_mat   = hud_panel_line(&hud_bot, 6, HUD_BOT_LINE(1), w - 12, FONT_UI_MONO, ALIGN_LEFT);
    hl_load  = hud_panel_line(&hud_bot, 6, HUD_BOT_LINE(2), w - 12, FONT_UI_MONO, ALIGN_LEFT);
    hl_block = hud_panel_line(&hud_bot, 6, HUD_BOT_LINE(3), w - 12, FONT_UI_MONO, ALIGN_LEFT);
    hl_perf  = hud_panel_line(&hud_bot, 6, HUD_BOT_LINE(4), w - 12, FONT_UI_MONO, ALIGN_LEFT);
    hl_keys1 = hud_panel_line(&hud_bot, 6, HUD_BOT_LINE(5), half, FONT_UI_MONO, ALIGN_LEFT);
    hl_keys2 = hud_panel_line(&hud_bot, w - 6 - half, HUD_BOT_LINE(5), half, FONT_UI_MONO, ALIGN_RIGHT);
    hud_ready = true;
}

static void hud_free(void) {
    if (!hud_ready) return;
    hud_panel_free(&hud_top);
    hud_panel_free(&hud_bot);
    hud_ready = false;
}

static void hud_update(void) {
    const UiStyle *st = &ui_style_debug;
    bool builtin = sel < BUILTIN_COUNT;
    // hud_panel_due() first: it counts the frames
    bool top_due = hud_panel_due(&hud_top) || hud_changed;
    bool bot_due = hud_panel_due(&hud_bot) || hud_changed;
    hud_changed = false;
    char line[UI_SLOT_TEXT];
    if (top_due) {
#if ENGINE_T3D
        char model_name[ASSET_NAME_MAX];
        if (model_selected) asset_model_title_name(model_name, sizeof(model_name), entry_name(sel));
        asset_hud_title(line, sizeof(line), sel + 1, entry_count(), builtin,
                        model_selected ? model_name : entry_name(sel));
#else
        asset_hud_title(line, sizeof(line), sel + 1, entry_count(), builtin, entry_name(sel));
#endif
        hud_panel_set(&hud_top, hl_title, st->hud_title, line);
        hud_panel_setf(&hud_top, hl_presets, st->hud_text, "LIGHT %s  ATM %s%s",
                       light_presets[light_idx].name, atmos_name(), spin ? "  SPIN" : "");
    }
    if (!bot_due) return;
#if ENGINE_T3D
    if (model_selected) {
        // A model's counts, its pass (lit or unlit), its load, its box
        asset_hud_model(line, sizeof(line), &model_counts);
        hud_panel_set(&hud_bot, hl_geom, st->hud_text, line);
        bool bad = asset_hud_model_status(line, sizeof(line), &model_counts, model_shown.data != NULL, model_unlit);
        hud_panel_set(&hud_bot, hl_mat, bad ? st->gauge_warn : st->hud_text, line);
        asset_hud_load(line, sizeof(line), load.load_us, load.heap_bytes, load.file_bytes);
        hud_panel_set(&hud_bot, hl_load, st->hud_text, line);
        asset_hud_box(line, sizeof(line), &model_counts);
        hud_panel_set(&hud_bot, hl_block, st->hud_text, line);
    } else
#endif
    {
        bool ok = load.status == MESH_LOAD_OK && shown;
        asset_hud_geometry(line, sizeof(line), &counts);
        hud_panel_set(&hud_bot, hl_geom, st->hud_text, line);
        bool warn = asset_hud_materials(line, sizeof(line), &counts, builtin, ok,
                                        mesh_load_status_name(load.status), load.tex_missing, load.tex_size,
                                        all_flat());
        hud_panel_set(&hud_bot, hl_mat, warn ? st->gauge_warn : st->hud_text, line);
        // HEAP: what the load kept, its sprites included (the log rows split the two)
        asset_hud_load(line, sizeof(line), load.load_us,
                       builtin ? -1 : load.heap_bytes + load.tex_bytes, load.file_bytes);
        hud_panel_set(&hud_bot, hl_load, st->hud_text, line);
        warn = asset_hud_block(line, sizeof(line), &block);
        hud_panel_set(&hud_bot, hl_block, warn ? st->gauge_warn : st->hud_text, line);
    }
    // FPS (smoothed over half a second) and CPU, as the demo shows them
    uint32_t now = TICKS_READ();
    if (hud_fps_ticks == 0 || TICKS_DISTANCE(hud_fps_ticks, now) > (int32_t)(TICKS_PER_SECOND / 2)) {
        hud_fps = display_get_fps();
        hud_fps_ticks = now;
    }
    asset_hud_perf(line, sizeof(line), draw_us_avg, hud_fps, profiler_cpu_ms());
    hud_panel_set(&hud_bot, hl_perf, st->hud_accent, line);
    hud_panel_set(&hud_bot, hl_keys1, st->hud_text, "D:mesh L/R:light Z:atm");
    hud_panel_set(&hud_bot, hl_keys2, st->hud_text, "A:spin B:view St:menu");
}

// ------------------------------------------------------------------------
// Scene callbacks
// ------------------------------------------------------------------------

static void viewer_init(Scene *scene) {
    action_context_init(&viewer_ctx, "Viewer", 0, CTX_CONSUME, viewer_bindings, ARRAY_LEN(viewer_bindings));
    for (int p = 0; p < ACTION_PLAYERS; p++) action_push_context(p, &viewer_ctx);
    action_set_names(ACTION_GAME_FIRST, viewer_action_names, VIEWER_ACTION_COUNT);
    // The Start menu with the viewer's options; the first update applies
    // every one of them (the scene before may have been a benchmark)
    menu_driver_begin(viewer_options, ARRAY_LEN(viewer_options));

    // Fog, sky, the shading override (C-Right) and the action names are
    // engine-wide: the viewer changes them freely, and the next scene starts
    // from the game's defaults again (scene_init(), F23)

    // The built-in shapes, placed from the window's start (scene_init reset
    // the placement); the cube's textures are the scene's declared ones
    mesh_defs_init();
    cube_init(game_cube_slots);

    viewer_scan_meshes();
    debugf("VIEWER_LIST,%d,%d,%s\n", files.count, files.dropped, files.count ? ASSET_DIR : "none");
    debugf("VIEWER_HDR,index,name,status,verts,tris,groups,load_us,heap,file_bytes,tex_heap,"
           "planar,curved,materials,textured,block_bytes,colour_lo,colour_hi,past_max,"
           "tex_missing,tex_size,bound_x,bound_y,bound_z,bound_r,smooth,shading\n");
#if ENGINE_T3D
    // The models, and Tiny3D started for them here, outside a recorded frame
    asset_list_clear(&model_files);
    dir_t md;
    for (int r = dir_findfirst(ASSET_MODEL_DIR, &md); r == 0; r = dir_findnext(ASSET_MODEL_DIR, &md)) {
        if (md.d_type == DT_REG) asset_list_add_model(&model_files, md.d_name);
    }
    if (model_files.count) model_start();
    debugf("VIEWER_MODEL_LIST,%d,%d,%s\n", model_files.count, model_files.dropped,
           model_files.count ? ASSET_MODEL_DIR : "none");
    debugf("VIEWER_MODEL_HDR,index,name,status,parts,translucent,materials,tris,verts,textures,load_us,heap,"
           "file_bytes,min_x,max_x,min_y,max_y,min_z,max_z\n");
#endif

    hud_fps = 0.0f;
    hud_fps_ticks = 0;
    if (light_idx >= LIGHT_PRESET_COUNT) light_idx = 0;
    apply_atmosphere(scene);
    apply_lighting(scene);
    select_entry(scene, sel < entry_count() ? sel : 0);
    reset_view(scene);
}

static void viewer_update(Scene *scene, float dt) {
    // The Start menu: any player's Start opens it. Under the open menu the
    // turntable keeps turning; the viewer's buttons rest
    bool menu_open = menu_driver_update(VACT_MENU, true);
    if (!menu_open && settings_trigger(SETTING_RESET_SCENE)) {
        scene->reset_requested = true;
        return;
    }
    game_menu_apply_system();
    if (spin) yaw = fmodf(yaw + SPIN_SPEED * dt, 6.2831853f);
    if (requested) show_requested(scene);
    if (menu_open) return;

    int step = action_pressed(0, VACT_NEXT) - action_pressed(0, VACT_PREV);
    if (step) select_entry(scene, sel + step);
    int light = action_pressed(0, VACT_LIGHT_NEXT) - action_pressed(0, VACT_LIGHT_PREV);
    if (light) {
        light_idx = (light_idx + light + LIGHT_PRESET_COUNT) % LIGHT_PRESET_COUNT;
        apply_lighting(scene);
    }
    if (action_pressed(0, VACT_ATMOS)) {
        atmos_idx = (atmos_idx + 1) % (ATMOSPHERE_PRESET_COUNT + 1);
        apply_atmosphere(scene);
        apply_lighting(scene);                  // the preset's sun colour
    }
    if (action_pressed(0, VACT_SPIN)) {
        spin = !spin;
        hud_changed = true;
    }
    if (action_pressed(0, VACT_RESET)) reset_view(scene);
    if (action_pressed(0, VACT_SHADING)) {
        // Smooth materials as authored or all flat (a model: lit or unlit):
        // the draw time restarts with the shading, and the log gets the one it leaves
        log_draw_time();
        draw_frames = 0;
#if ENGINE_T3D
        if (model_selected) model_unlit = !model_unlit;
        else
#endif
        mesh_set_shading_override(all_flat() ? MESH_SHADING_MATERIAL : MESH_SHADING_FLAT);
        hud_changed = true;
    }

    float ox = action_value(0, VACT_ORBIT_X), oy = action_value(0, VACT_ORBIT_Y);
    if (ox != 0.0f || oy != 0.0f) camera_orbit(&scene->camera, -ox * ORBIT_SPEED * dt, oy * ORBIT_SPEED * dt);
    int zoom = action_held(0, VACT_ZOOM_OUT) - action_held(0, VACT_ZOOM_IN);
    if (zoom) camera_zoom(&scene->camera, zoom * ZOOM_SPEED * dt);
}

#if ENGINE_T3D
// The model shown, turning like a mesh: its opaque parts in a pass before the
// floor; its translucent parts after the floor (translucent_pass), so the
// floor behind them shows through (docs/MODELS.md, "Translucent parts")
static float model_draw_us;

static void model_pass(const Camera *cam, const LightConfig *L, bool translucent) {
    if (!model_shown.data || (translucent && (!model_shown.translucent_parts || !model_matrix))) return;
    if (!model_pass_begin_ex(cam, model_unlit ? NULL : L, NULL)) return;
    const uint32_t t0 = TICKS_READ();
    if (translucent) {
        model_draw_translucent(&model_shown, model_matrix);
    } else {
        const vec3_t scale = {fit.scale, fit.scale, fit.scale}, rot = {0.0f, yaw, 0.0f};
        const vec3_t pos = asset_fit_position(&fit, yaw);
        model_matrix = model_draw_srt(&model_shown, &scale, &rot, &pos);
        model_draw_us = 0.0f;
    }
    model_draw_us += (float)TICKS_DISTANCE(t0, TICKS_READ()) * 1e6f / TICKS_PER_SECOND;
    model_pass_end();
}
#endif

static void viewer_draw(Scene *scene) {
    (void)scene;
    const Camera *cam = scene_view_camera();
    const LightConfig *L = scene_view_light();

#if ENGINE_T3D
    if (model_selected) {
        model_matrix = NULL;
        {
            PROF_BEGIN(PROF_OBJECTS);
            model_pass(cam, L, false);
            PROF_END(PROF_OBJECTS);
        }
        PROF_BEGIN(PROF_FLOOR);
        floor_draw(cam, L);
        PROF_END(PROF_FLOOR);
        {
            PROF_BEGIN(PROF_OBJECTS);
            model_pass(cam, L, true);
            PROF_END(PROF_OBJECTS);
        }
        if (!model_shown.data) return;
        draw_us_avg = draw_frames ? draw_us_avg + (model_draw_us - draw_us_avg) / DRAW_AVG_FRAMES : model_draw_us;
        draw_frames++;
        return;
    }
#endif
    PROF_BEGIN(PROF_FLOOR);
    floor_draw(cam, L);
    PROF_END(PROF_FLOOR);
    if (!shown) return;

    vec3_t scale = {fit.scale, fit.scale, fit.scale};
    vec3_t pos = asset_fit_position(&fit, yaw);
    mat4_t model;
    mat4_from_srt(&model, &scale, 0.0f, yaw, 0.0f, &pos);

    if (L->shadow.mode != SHADOW_OFF) {
        PROF_BEGIN(PROF_SHADOWS);
        shadow_begin(cam, L);
        ShadowCaster c = {
            .mesh = shown, .model = &model, .position = pos,
            .bound_radius = shown->bound_radius * fit.scale,
        };
        shadow_draw_projected(cam, L, &c);
        shadow_end();
        PROF_END(PROF_SHADOWS);
    }

    PROF_BEGIN(PROF_OBJECTS);
    uint32_t t0 = TICKS_READ();
    mesh_draw(shown, &model, cam, L);
    float us = (float)TICKS_DISTANCE(t0, TICKS_READ()) * 1e6f / TICKS_PER_SECOND;
    PROF_END(PROF_OBJECTS);
    draw_us_avg = draw_frames ? draw_us_avg + (us - draw_us_avg) / DRAW_AVG_FRAMES : us;
    draw_frames++;
}

static void viewer_post_draw(Scene *scene) {
    (void)scene;
    // The HUD (Settings > Debug Text), then the Start menu over it: the
    // bottom panel rests while the menu is open (the menu's key line is there)
    if (settings_bool(SETTING_DEBUG_TEXT)) {
        PROF_BEGIN(PROF_HUD);
        hud_setup();
        hud_update();
        hud_panel_draw(&hud_top, &ui_style_debug);
        if (!menu_driver_is_open()) hud_panel_draw(&hud_bot, &ui_style_debug);
        PROF_END(PROF_HUD);
    }
    menu_driver_draw();
}

static void viewer_cleanup(Scene *scene) {
    (void)scene;
    menu_driver_end();                          // an open menu closes as Cancel
    release_loaded();
#if ENGINE_T3D
    if (model_files.count) model_release();     // the module's ring, after the model (release_loaded)
#endif
    cube_cleanup();
    mesh_defs_cleanup();
    hud_free();
    for (int p = 0; p < ACTION_PLAYERS; p++) action_pop_context(p, &viewer_ctx);
}

static Scene viewer_scene = {
    .name = "Viewer",
    // The cube's faces (game_textures.h); slots 8-15 are the loaded meshes'
    .texture_paths = { GAME_CUBE_FACE_PATHS },
    .texture_slots = { GAME_CUBE_FACE_SLOTS },
    .texture_count = GAME_CUBE_FACE_COUNT,
    .world_offset = {0, 0, 0},
    .bg_color = {0x28, 0x2C, 0x38, 0xFF},
    .on_init = viewer_init,
    .on_update = viewer_update,
    .on_draw = viewer_draw,
    .on_post_draw = viewer_post_draw,
    .on_cleanup = viewer_cleanup,
    .loaded = false,
};

Scene *viewer_scene_get(void) {
    return &viewer_scene;
}
