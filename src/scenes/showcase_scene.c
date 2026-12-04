// Showcase (ROADMAP_v2 Phase 3 S15, docs/SHOWCASE.md): a shrine courtyard
// built from the Blender meshes, the relic cube turning over its pedestal,
// under four times of day. What stands where, the times, the views, the
// tour's sequencing and its camera are pure data and logic in
// showcase_view.c; this file loads, lights and draws them.
//
// Everything here is cold code: the props are drawn by the engine's pinned
// matrix-table loop, instance_matrix_draw() (render/instance.h; until Wave 5
// WC8 this scene's own showcase_draw_instances, the same machine code).

#include "showcase_scene.h"
#include <libdragon.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include "showcase_view.h"
#include "asset_view.h"
#include "game_menu.h"
#include "game_settings.h"
#include "game_textures.h"
#include "../render/mesh_lod.h"
#include "../render/mesh_textures.h"
#include "../render/floor.h"
#include "../render/shadow.h"
#include "../render/texture.h"
#include "../render/atmosphere.h"
#include "../render/skybox.h"
#include "../render/postfx.h"
#include "../render/particle.h"
#include "../render/light_anim.h"
#include "../render/instance.h"
#include "../input/action.h"
#include "../ui/text.h"
#include "../ui/menu.h"
#include "../ui/menu_driver.h"
#include "../ui/ui_hud.h"
#include "../ui/ui_layer.h"
#include "../ui/ui_style.h"
#include "../debug/engine_debug.h"
#include "../debug/profiler.h"
#include "../debug/stats.h"
#include "../debug/frametime.h"
#include "../debug/memstats.h"
#include "../debug/remote.h"
#include "../engine/engine.h"
#include "../engine/engine_config.h"
#include "../engine/util.h"

_Static_assert(SHOW_LIGHTS <= MAX_POINT_LIGHTS, "the relic's light, the torches' and the wisp's fit the point lights");
_Static_assert(SHOW_PROP_COUNT <= SCENE_MAX_OBJECTS, "the courtyard keeps to the scene object budget");
_Static_assert(SHOW_HUD_CHARS == UI_SLOT_TEXT - 1, "showcase_view.c formats HUD lines for a UI slot");

#define SHOW_MESH_DIR     "rom:/meshes"
#define SHOW_PANORAMA     "rom:/sky_panorama.sprite"

// Levels of detail: the default switch ratios (8, 16, 32 radii) keep every
// prop of a courtyard this size at level 0 in all but the widest views; a
// bias of 1.6 switches at 5, 10 and 20 radii (a column goes to level 1 ~650
// units away, where it is ~70 pixels tall and its 32 triangles read like 36)
#define SHOW_LOD_BIAS     1.6f

#define ORBIT_SPEED       2.0f      // radians per second at full deflection
#define ZOOM_SPEED        300.0f    // units per second
#define CAM_EL_MIN        0.06f     // the camera's orbit limits (camera_set_orbit_limits): above the
#define CAM_EL_MAX        1.25f     //   floor and below the zenith
#define CAM_DIST_MIN      200.0f
#define CAM_DIST_MAX      1200.0f
#define GLIDE_SECONDS     0.7f      // L/R's glide (the tour's is SHOW_GLIDE_FRAMES, frame-locked)
#define HUD_REFRESH       10        // frames between HUD updates (~6 Hz)
#define HUD_RENDER_BUDGET 3

// The relic's light: warm, pulsing, at the relic's centre, so it lights the
// pedestal, the floor and the torches around it rather than the relic itself
static const float GLOW_COLOR[3] = {1.00f, 0.78f, 0.40f};
#define GLOW_RADIUS       260.0f
#define GLOW_PERIOD       2.6f
// The torches' lights, above their bowls
static const float TORCH_COLOR[3] = {1.00f, 0.55f, 0.22f};
#define TORCH_INTENSITY   1.6f
#define TORCH_RADIUS      300.0f
#define TORCH_LIGHT_UP    18.0f
#define TORCH_FLAME_UP    4.0f
static const uint32_t TORCH_SEED[2] = {0x51A3u, 0x7C21u};
_Static_assert(SHOW_TORCHES <= 2, "a seed per torch: flames side by side flicker apart");
// The wisp: a cold light circling the courtyard after dusk, over the
// torches and inside the columns, with its motes
static const float WISP_COLOR[3] = {0.55f, 0.75f, 1.00f};
#define WISP_INTENSITY    1.6f
#define WISP_RADIUS       240.0f
#define WISP_ORBIT        190.0f
#define WISP_HEIGHT       40.0f
#define WISP_PERIOD       11.0f

#define BLOB_RADIUS       36.0f     // LightConfig.shadow.blob_radius: shadow.c scales it by bound / 80

// ------------------------------------------------------------------------
// Controls (docs/INPUT.md): a context of the scene's own, for every player;
// D-Up / D-Down stay free for the engine's debug context below it
// ------------------------------------------------------------------------

enum {
    SACT_ORBIT_X = ACTION_GAME_FIRST, SACT_ORBIT_Y,
    SACT_ZOOM_IN, SACT_ZOOM_OUT,
    SACT_TIME, SACT_TINT,
    SACT_VIEW_PREV, SACT_VIEW_NEXT,
    SACT_TOUR,
    SACT_MENU,
    SACT_SHADING,
    SACT_END
};
#define SHOW_ACTION_COUNT (SACT_END - ACTION_GAME_FIRST)
_Static_assert(SACT_END <= ACTION_MAX, "the showcase's actions fit");

static const ActionBinding show_bindings[] = {
    BIND_AXIS(SACT_ORBIT_X, AXIS_STICK_X, 1),
    BIND_AXIS(SACT_ORBIT_Y, AXIS_STICK_Y, 1),
    BIND(SACT_ZOOM_IN,   BTN_C_UP),
    BIND(SACT_ZOOM_OUT,  BTN_C_DOWN),
    BIND(SACT_TIME,      BTN_A),
    BIND(SACT_TINT,      BTN_B),
    BIND(SACT_VIEW_PREV, BTN_L),
    BIND(SACT_VIEW_NEXT, BTN_R),
    BIND(SACT_TOUR,      BTN_Z),
    BIND(SACT_MENU,      BTN_START),                 // the Start menu (game_menu.h)
    BIND(SACT_SHADING,   BTN_C_RIGHT),               // as in the mesh viewer
};
_Static_assert(ARRAY_LEN(show_bindings) <= ACTION_MAX_BINDINGS, "the showcase's bindings fit a context");

static const char *const show_action_names[SHOW_ACTION_COUNT] = {
    [SACT_ORBIT_X - ACTION_GAME_FIRST]   = "Orbit X",
    [SACT_ORBIT_Y - ACTION_GAME_FIRST]   = "Orbit Y",
    [SACT_ZOOM_IN - ACTION_GAME_FIRST]   = "Zoom In",
    [SACT_ZOOM_OUT - ACTION_GAME_FIRST]  = "Zoom Out",
    [SACT_TIME - ACTION_GAME_FIRST]      = "Time of Day",
    [SACT_TINT - ACTION_GAME_FIRST]      = "LOD Tint",
    [SACT_VIEW_PREV - ACTION_GAME_FIRST] = "Prev View",
    [SACT_VIEW_NEXT - ACTION_GAME_FIRST] = "Next View",
    [SACT_TOUR - ACTION_GAME_FIRST]      = "Auto Tour",
    [SACT_MENU - ACTION_GAME_FIRST]      = "Menu",
    [SACT_SHADING - ACTION_GAME_FIRST]   = "Shading",
};
static ActionContext show_ctx;

// The Start menu here (ui/menu_driver.h): the options this scene applies. The rest
// (camera, lighting, atmosphere, the Legacy scene's controls) is greyed out
// while it runs: the scene's own buttons set its time of day, shading and
// level tint
static const SettingId show_options[] = {
    GAME_MENU_SYSTEM_OPTIONS, SETTING_DEBUG_TEXT, SETTING_RESET_SCENE,
};

// ------------------------------------------------------------------------
// The draw table: the engine's matrix table (render/instance.h), which
// instance_matrix_draw() draws every frame, one mesh_draw per entry. Every
// init fills it: the props' matrices once, the relic's every frame, and the
// update rewrites an entry's mesh when its level of detail changes. 22
// entries fit the table's part clear of the shadow state, one per prop.
// ------------------------------------------------------------------------

_Static_assert(SHOW_PROP_COUNT <= INSTANCE_MATRIX_MAX, "every prop has an entry in the draw table");

// ------------------------------------------------------------------------
// What the scene loads: on the heap while it runs, nothing left after it
// ------------------------------------------------------------------------

// Where each mesh lives: a chain of levels from files (MeshLodChain, four
// Mesh structs, ~3.9 KB) or, without levels, one plain Mesh (~0.9 KB)
enum { SHOW_CHAINS = 6, SHOW_SINGLES = 3 };
static const struct { bool chain; uint8_t slot; } mesh_store[SHOW_MESH_COUNT] = {
    [SHOW_MESH_RELIC]    = {false, 0},
    [SHOW_MESH_PEDESTAL] = {true,  0},
    [SHOW_MESH_COLUMN]   = {true,  1},
    [SHOW_MESH_ARCH]     = {false, 1},
    [SHOW_MESH_TORCH]    = {true,  2},
    [SHOW_MESH_BARREL]   = {true,  3},
    [SHOW_MESH_CRATE]    = {false, 2},
    [SHOW_MESH_BOULDER]  = {true,  4},
    [SHOW_MESH_PINE]     = {true,  5},
};

typedef struct {
    MeshLodBands bands;         // the switch points at this prop's scale (count 1: no levels)
    int8_t  inst;               // its entry in the draw table, -1 when its mesh did not load
    int8_t  level;
} PropState;

typedef struct {
    bool    projected;
    int8_t  inst;
    vec3_t  pos;                // on the floor, under the prop (blob)
    float   bound;              // what shadow_draw_blob sizes the blob by
} ShowCaster;

typedef struct {
    MeshLodChain   chain[SHOW_CHAINS];
    Mesh           single[SHOW_SINGLES];
    MeshLOD        single_lod[SHOW_SINGLES];
    const MeshLOD *lod[SHOW_MESH_COUNT];      // every mesh's levels, whichever way it is stored
    Material       own[SHOW_CHAINS][MESH_LOD_MAX_LEVELS][MESH_MAX_MATERIALS];   // as loaded, for Tint
    PropState      prop[SHOW_PROP_COUNT];
    ShowCaster     caster[SHOW_PROP_COUNT];
    int            caster_count;
    int            heap_meshes;               // heap the loads kept (geometry, padding), for the log
} ShowAssets;

static ShowAssets   *assets;                  // NULL when the allocation failed: nothing is drawn
static MeshTextures tex;                      // the sprites the materials asked for: slots 8-15

// Tint: level 1 green, 2 blue, 3 magenta (the demo's LOD = Tint colours)
static const uint8_t TINT[MESH_LOD_MAX_LEVELS][3] = {
    {0, 0, 0}, {60, 200, 70}, {60, 110, 235}, {220, 60, 200},
};

// ------------------------------------------------------------------------
// Particles: definitions need static storage (the emitter keeps the pointer)
//
// Fire and sparks would add light (PARTICLE_BLEND_ADDITIVE), but the RDP's
// additive blend does not saturate: a sum over 1.0 wraps around
// (PARTICLES.md, Known limits). In ares every flame over the torch-lit floor
// and every sparkle against the day sky or the sunset fog came out as a green
// or pink square. An alpha-blended particle covers what is behind it by its
// alpha and cannot wrap: the scene's blend. Each effect is defined in both,
// [0] alpha and [1] additive; the tour's last view draws the additive ones,
// so one run pictures and measures both.
// ------------------------------------------------------------------------

#define BLENDS(def) { def(PARTICLE_BLEND_ALPHA), def(PARTICLE_BLEND_ADDITIVE) }

// A few motes rising around the relic, gold to white
#define SPARKLE_FX(blend) {                                                     \
    .burst_count = 0, .spawn_rate = 9.0f, .lifetime_min = 1.2f, .lifetime_max = 2.2f, \
    .velocity_min = {-10.0f, 12.0f, -10.0f}, .velocity_max = {10.0f, 30.0f, 10.0f},   \
    .gravity = {0.0f, 6.0f, 0.0f}, .drag = 0.3f,                                \
    .color_start = {255, 225, 140, 220}, .color_end = {255, 250, 230, 0},       \
    .scale_start = 2.5f, .scale_end = 1.0f,                                     \
    .spawn_shape = PARTICLE_SPAWN_SPHERE, .spawn_radius = 48.0f, .blend_mode = (blend) }
static const ParticleEmitterDef sparkle_fx[2] = BLENDS(SPARKLE_FX);
#define SPARKLE_POOL 20             // ~15 alive (9 per second for ~1.7 s)

// The torches' flames (Phase 3 S7b): textured particles, each a frame of the
// flame16 sheet's "burn" by its age (render/anim_texture.h, PARTICLES.md
// "Textured particles"), the sheet's 16x16 frames tinted warm and faded by
// the particle's colour. As many particles as the flat flames had (the SHOW
// rows' triangles stay), drawn larger: the flame fills about half its frame
#define FLAME_SHEET "rom:/anim/flame16.anim"
static AnimTexture flame_tex;              // loaded by every init, freed by the cleanup
#define FLAME_FX(blend) {                                                       \
    .burst_count = 0, .spawn_rate = 14.0f, .lifetime_min = 0.3f, .lifetime_max = 0.6f, \
    .velocity_min = {-8.0f, 30.0f, -8.0f}, .velocity_max = {8.0f, 70.0f, 8.0f},  \
    .gravity = {0.0f, 20.0f, 0.0f}, .drag = 0.4f,                               \
    .color_start = {255, 235, 200, 235}, .color_end = {250, 120, 50, 0},        \
    .scale_start = 9.0f, .scale_end = 4.0f,                                     \
    .spawn_shape = PARTICLE_SPAWN_SPHERE, .spawn_radius = 6.0f, .blend_mode = (blend), \
    .sheet = &flame_tex, .clip = 0, .anim_time = PARTICLE_ANIM_AGE }
static const ParticleEmitterDef flame_fx[2] = BLENDS(FLAME_FX);
#define FLAME_POOL 10               // ~6 alive each (14 per second for ~0.45 s)

// The wisp's trail: pale blue motes left behind as it circles
#define WISP_FX(blend) {                                                        \
    .burst_count = 0, .spawn_rate = 14.0f, .lifetime_min = 0.5f, .lifetime_max = 0.9f, \
    .velocity_min = {-6.0f, -4.0f, -6.0f}, .velocity_max = {6.0f, 10.0f, 6.0f}, \
    .gravity = {0.0f, 0.0f, 0.0f}, .drag = 0.5f,                                \
    .color_start = {170, 210, 255, 220}, .color_end = {80, 120, 240, 0},        \
    .scale_start = 4.0f, .scale_end = 1.0f,                                     \
    .spawn_shape = PARTICLE_SPAWN_SPHERE, .spawn_radius = 5.0f, .blend_mode = (blend) }
static const ParticleEmitterDef wisp_fx[2] = BLENDS(WISP_FX);
#define WISP_POOL 12                // ~10 alive (14 per second for ~0.7 s)

// ------------------------------------------------------------------------
// State: everything is set again by every init
// ------------------------------------------------------------------------

static bool       boot_tour;              // the next init starts the tour (make SHOWCASE=1)
static ShowTour   tour;
static bool       boot_waiting;           // the tour is holding its first view for the boot settle
static ShowMeasure measure;
static int        time_id;
static bool       tinted;
static bool       additive;               // the particles blend additively (the tour's last view)
static int        view_sel;               // the view the camera follows; -1: free camera
static int        view_last;              // the last view selected (L/R step from it)
static int        view_frames;            // frames since the view was entered
static ShowPose   glide_from;             // the camera when the view was entered
static float      glide_t;                // L/R's glide, 0..1 (1: arrived)
static float      relic_t;                // seconds of the relic's motion
static vec3_t     relic_pos;
static int        relic_inst;             // -1 when the relic did not load
static int        torch_prop[SHOW_TORCHES];   // their props: the lights and flames stand on them
static int        lights_lit;             // point lights the time of day lights
static int        emitter_sparkle;
static int        emitter_flame[SHOW_TORCHES];
static int        emitter_wisp;
static LightAnim  anims[SHOW_LIGHTS];
static int        heap_enter;             // heap in use when the scene started

// HUD: two panels of cached text (docs/UI.md)
static HudPanel hud_top, hud_bot;
static bool     hud_ready;
static bool     hud_changed;
static int      hl_title, hl_view, hl_perf, hl_keys;
static float    hud_fps;
static uint32_t hud_fps_ticks;

void showcase_scene_boot_tour(void) { boot_tour = true; }

static int heap_used(void) {
    heap_stats_t hs;
    sys_get_heap_stats(&hs);
    return hs.used;
}

static bool all_flat(void) { return mesh_get_shading_override() == MESH_SHADING_FLAT; }

// ------------------------------------------------------------------------
// Loading
// ------------------------------------------------------------------------

// One row per level loaded: heap is the geometry block and the padding to
// its colour, the sprites its materials loaded apart
static void log_load(int m, int k, MeshLoadStatus st, const Mesh *lm, int heap0, int tex0) {
    AssetBlock b = asset_mesh_block(lm);
    debugf("SHOW_LOAD,%s,%d,%s,tris=%d,heap=%d,tex_heap=%d,block=%d,colours=0x%04lx-0x%04lx,past_max=%d\n",
           show_mesh_file(m), k, mesh_load_status_name(st), mesh_lod_triangles(lm),
           heap_used() - heap0 - (tex.bytes - tex0), tex.bytes - tex0, b.bytes, (unsigned long)b.colour_lo,
           (unsigned long)b.colour_hi, b.past_max);
    (void)m; (void)k; (void)st; (void)heap0; (void)tex0; (void)b;   // debugf is compiled out in release
}

static void load_chain(int m) {
    int c = mesh_store[m].slot;
    MeshLodChain *ch = &assets->chain[c];
    mesh_lod_chain_begin(ch, show_mesh_file(m), NULL);
    MeshLoadStatus st;
    for (;;) {
        int k = ch->lod.count;
        int h = heap_used(), t = tex.bytes;
        if (!mesh_lod_chain_load_next(ch, SHOW_MESH_DIR, mesh_textures_resolve, &tex, &st)) break;
        log_load(m, k, st, k < ch->lod.count ? ch->lod.level[k] : NULL, h, t);
    }
    if (ch->lod.count == 0) debugf("SHOW_LOAD,%s,0,missing,tris=0,heap=0\n", show_mesh_file(m));
    // The pedestal is the centrepiece: its coarse level only from ~700 units
    // away (14 radii before the bias), so the close and the hero views keep its three tiers
    if (m == SHOW_MESH_PEDESTAL && ch->lod.count > 1) mesh_lod_set_ratio(&ch->lod, 1, 14.0f);
    for (int k = 0; k < ch->lod.count; k++)
        for (int i = 0; i < ch->mesh[k].material_count; i++) assets->own[c][k][i] = ch->mesh[k].materials[i];
    assets->lod[m] = &ch->lod;
}

static void load_single(int m) {
    int s = mesh_store[m].slot;
    Mesh *mesh = &assets->single[s];
    MeshLOD *lod = &assets->single_lod[s];
    mesh_init(mesh);                        // empty: the cleanup frees it whatever happens here
    mesh_lod_init(lod);
    assets->lod[m] = lod;
    // A missing file never reaches the loader (libdragon's file layer asserts on it)
    char path[96];
    struct stat st;
    if (!mesh_lod_path(path, sizeof(path), SHOW_MESH_DIR, show_mesh_file(m), 0) || stat(path, &st) != 0) {
        debugf("SHOW_LOAD,%s,0,missing,tris=0,heap=0\n", show_mesh_file(m));
        return;
    }
    int h = heap_used(), t = tex.bytes;
    MeshLoadStatus status = mesh_load(mesh, path, mesh_textures_resolve, &tex);
    log_load(m, 0, status, mesh, h, t);
    mesh_lod_add(lod, mesh);                // a failed load is an empty mesh: place_props leaves it out
}

static void load_meshes(void) {
    int heap0 = heap_used();
    for (int m = 0; m < SHOW_MESH_COUNT; m++) {
        if (mesh_store[m].chain) load_chain(m);
        else                     load_single(m);
    }
    assets->heap_meshes = heap_used() - heap0 - tex.bytes;
}

static void free_meshes(void) {
    for (int c = 0; c < SHOW_CHAINS; c++) mesh_lod_chain_free(&assets->chain[c]);
    for (int s = 0; s < SHOW_SINGLES; s++) mesh_cleanup(&assets->single[s]);
}

// The widest a mesh reaches around its vertical axis, in its own units
static float footprint(const Mesh *m) {
    float r2 = 0.0f;
    for (int i = 0; i < m->vertex_count; i++) {
        const float *p = m->vertices[i].position;
        float d = p[0] * p[0] + p[2] * p[2];
        if (d > r2) r2 = d;
    }
    return sqrtf(r2);
}

// The draw table and the shadow casters, from show_props: a prop whose mesh
// did not load is left out
static void place_props(void) {
    instance_matrix_clear();
    assets->caster_count = 0;
    relic_inst = -1;
    for (int i = 0; i < SHOW_PROP_COUNT; i++) {
        const ShowProp *p = &show_props[i];
        PropState *ps = &assets->prop[i];
        const MeshLOD *lod = assets->lod[p->mesh];
        ps->inst = -1;
        ps->level = 0;
        if (!lod || lod->count == 0 || !lod->level[0]->draw) continue;
        mesh_lod_bands(&ps->bands, lod, &p->scale, SHOW_LOD_BIAS);
        int n = instance_matrix_add(lod->level[0], NULL);
        if (n < 0) continue;
        ps->inst = (int8_t)n;
        mat4_from_srt(instance_matrix_model(n), &p->scale, 0.0f, p->yaw, 0.0f, &p->pos);
        if (i == SHOW_PROP_RELIC) relic_inst = n;

        if (p->shadow != SHOW_SHADOW_NONE) {
            // A blob as wide as the prop's foot (shadow_draw_blob: blob_radius
            // times bound / 80); a projected shadow reads only the mesh and the matrix
            float foot = 1.4f * footprint(lod->level[0]) * fmaxf(p->scale.x, p->scale.z);
            assets->caster[assets->caster_count++] = (ShowCaster){
                .projected = p->shadow == SHOW_SHADOW_PROJECTED,
                .inst = (int8_t)n,
                .pos = {p->pos.x, FLOOR_Y, p->pos.z},
                .bound = 80.0f * foot / BLOB_RADIUS,
            };
        }
    }
}

// The RDP loads texels from the sprites at run time: frames recorded earlier
// may still upload from them. mesh_textures_free() needs no wait for that:
// each sprite goes back to the heap once the RDP is past them (D43)
static void free_textures(void) {
    mesh_textures_free(&tex);
}

// ------------------------------------------------------------------------
// Particles
// ------------------------------------------------------------------------

// The flames burn with their torches' lights, the wisp's trail with its light
static void emitters_follow_lights(void) {
    for (int i = 0; i < SHOW_TORCHES; i++) particle_emitter_set_active(emitter_flame[i], lights_lit > 1 + i);
    particle_emitter_set_active(emitter_wisp, lights_lit > SHOW_LIGHT_WISP);
}

// The four emitters in one blend or the other. The system is the scene's
// alone: start it afresh (a slice is reclaimed only from the pool's tail)
static void make_emitters(bool add) {
    particle_cleanup();
    particle_init();
    int b = add ? 1 : 0;
    emitter_sparkle = particle_emitter_create(&sparkle_fx[b], relic_pos, SPARKLE_POOL);
    particle_emitter_set_active(emitter_sparkle, true);
    // The textured flames last: the renderer draws a blend's emitters in
    // handle order (here the order of creation), so the flat ones first
    // means one switch to the textured mode per frame and none back
    emitter_wisp = particle_emitter_create(&wisp_fx[b], (vec3_t){0.0f, WISP_HEIGHT, WISP_ORBIT}, WISP_POOL);
    for (int i = 0; i < SHOW_TORCHES; i++) {
        vec3_t top = show_torch_top(&show_props[torch_prop[i]]);
        emitter_flame[i] = particle_emitter_create(&flame_fx[b], (vec3_t){top.x, top.y + TORCH_FLAME_UP, top.z},
                                                   FLAME_POOL);
    }
    additive = add;
    emitters_follow_lights();
    hud_changed = true;
}

// ------------------------------------------------------------------------
// Times of day, lights, tint
// ------------------------------------------------------------------------

// The four point lights: 0 the relic's pulse, 1-2 the torches' flicker, 3
// the wisp's orbit (showcase_view.h). A time of day lights the first
// show_time_lights() of them; light_anim_update() skips the others. A new
// time rebuilds them from its values and keeps each animation's place, so a
// light goes on moving from where it was.
static void build_lights(Scene *scene, const ShowTime *tm) {
    LightConfig *L = &scene->lighting;
    PointLight *pl = L->point_lights;
    LightAnim old[SHOW_LIGHTS];
    memcpy(old, anims, sizeof(old));

    pl[0] = (PointLight){
        .position = relic_pos, .color = {GLOW_COLOR[0], GLOW_COLOR[1], GLOW_COLOR[2]},
        .intensity = 0.5f * (tm->glow_min + tm->glow_max), .radius = GLOW_RADIUS, .active = true,
    };
    anims[0] = light_anim_pulse(0, &pl[0], tm->glow_min, tm->glow_max, GLOW_PERIOD);
    for (int i = 0; i < SHOW_TORCHES; i++) {
        vec3_t top = show_torch_top(&show_props[torch_prop[i]]);
        pl[1 + i] = (PointLight){
            .position = {top.x, top.y + TORCH_LIGHT_UP, top.z},
            .color = {TORCH_COLOR[0], TORCH_COLOR[1], TORCH_COLOR[2]},
            .intensity = TORCH_INTENSITY, .radius = TORCH_RADIUS, .active = true,
        };
        anims[1 + i] = light_anim_flicker(1 + i, &pl[1 + i], 0.65f * TORCH_INTENSITY, 1.15f * TORCH_INTENSITY,
                                          0.06f, 10.0f, TORCH_SEED[i]);
    }
    const int w = SHOW_LIGHT_WISP;
    pl[w] = (PointLight){
        .position = {0.0f, WISP_HEIGHT, WISP_ORBIT}, .color = {WISP_COLOR[0], WISP_COLOR[1], WISP_COLOR[2]},
        .intensity = WISP_INTENSITY, .radius = WISP_RADIUS, .active = true,
    };
    anims[w] = light_anim_orbit(w, &pl[w], (vec3_t){0.0f, WISP_HEIGHT, 0.0f}, WISP_ORBIT, WISP_PERIOD, 0.0f);
    for (int i = 0; i < SHOW_LIGHTS; i++) anims[i].phase = old[i].phase;
    L->point_light_count = lights_lit = show_time_lights(tm);
}

static void apply_time(Scene *scene, int id) {
    time_id = ((id % SHOW_TIME_COUNT) + SHOW_TIME_COUNT) % SHOW_TIME_COUNT;
    const ShowTime *tm = show_time(time_id);
    const AtmospherePreset *ap = atmosphere_get_preset((AtmospherePresetID)tm->atmosphere);
    atmosphere_apply_preset((AtmospherePresetID)tm->atmosphere);
    atmosphere_set_fog_near(tm->fog_near);
    atmosphere_set_fog_far(tm->fog_far);
    scene->bg_color = ap->bg_color;
    grade_set((GradeId)tm->grade);

    LightConfig *L = &scene->lighting;
    float len = sqrtf(tm->sun_dir[0] * tm->sun_dir[0] + tm->sun_dir[1] * tm->sun_dir[1] +
                      tm->sun_dir[2] * tm->sun_dir[2]);
    for (int i = 0; i < 3; i++) {
        L->direction[i] = tm->sun_dir[i] / len;
        L->sun_color[i] = tm->sun_color[i];
        L->ambient[i] = tm->ambient[i];
    }
    L->sun_intensity = tm->sun_intensity;
    L->shadow.darkness = tm->shadow_darkness;
    build_lights(scene, tm);
    emitters_follow_lights();
    hud_changed = true;
}

// Every loaded level past 0 in its level's colour, or the loaded colours back
static void set_tint(bool on) {
    if (on == tinted || !assets) {
        tinted = on;
        return;
    }
    for (int c = 0; c < SHOW_CHAINS; c++) {
        MeshLodChain *ch = &assets->chain[c];
        for (int k = 1; k < ch->lod.count; k++) {
            if (!ch->owned[k]) continue;
            for (int i = 0; i < ch->mesh[k].material_count; i++) {
                Material mt = assets->own[c][k][i];
                if (on) {
                    mt.base_color[0] = TINT[k][0];
                    mt.base_color[1] = TINT[k][1];
                    mt.base_color[2] = TINT[k][2];
                }
                mesh_set_material(&ch->mesh[k], i, mt);
            }
        }
    }
    tinted = on;
    hud_changed = true;
}

// What the HUD and the rows show as in effect (SHOW_VIEW_* bits)
static unsigned flags_now(void) {
    return (tinted ? SHOW_VIEW_TINT : 0u) | (all_flat() ? SHOW_VIEW_FLAT : 0u) |
           (additive ? SHOW_VIEW_ADDITIVE : 0u);
}

// ------------------------------------------------------------------------
// Camera: views, the glide between them, the free orbit
// ------------------------------------------------------------------------

static ShowPose cam_pose(const Camera *c) {
    return (ShowPose){c->azimuth, c->elevation, c->distance, c->target.y};
}

static void cam_set(Camera *c, ShowPose p) {
    c->azimuth = fmodf(p.az, 6.2831853f);
    c->elevation = p.el;
    c->distance = p.dist;
    c->target = (vec3_t){0.0f, p.ty, 0.0f};
    c->dirty = true;
}

// The tour moves the camera from its first view on; while it holds the
// first view for the boot settle (WAIT) the camera stays where init put it
static bool tour_moves_camera(void) {
    return tour.phase == SHOW_TOUR_SETTLE || tour.phase == SHOW_TOUR_MEASURE || tour.phase == SHOW_TOUR_SHOT;
}

// The camera glides to view v (and the tour also sets its time, tint,
// shading and particle blend)
static void enter_view(Scene *scene, int v, bool from_tour) {
    const ShowView *sv = show_view(v);
    view_sel = ((v % SHOW_VIEW_COUNT) + SHOW_VIEW_COUNT) % SHOW_VIEW_COUNT;
    view_last = view_sel;
    view_frames = 0;
    glide_from = cam_pose(&scene->camera);
    glide_t = 0.0f;
    if (from_tour) {
        if (sv->time != time_id) apply_time(scene, sv->time);
        set_tint((sv->flags & SHOW_VIEW_TINT) != 0);
        mesh_set_shading_override((sv->flags & SHOW_VIEW_FLAT) ? MESH_SHADING_FLAT : MESH_SHADING_MATERIAL);
        bool add = (sv->flags & SHOW_VIEW_ADDITIVE) != 0;
        if (add != additive) make_emitters(add);
    }
    hud_changed = true;
}

static void camera_step(Scene *scene, float dt) {
    if (view_sel < 0) return;
    const ShowView *sv = show_view(view_sel);
    if (tour_moves_camera()) {
        cam_set(&scene->camera, show_tour_pose(&glide_from, sv, view_frames));
        return;
    }
    if (glide_t >= 1.0f) return;                            // arrived: the view holds still
    glide_t = fminf(1.0f, glide_t + dt / GLIDE_SECONDS);
    ShowPose to = show_view_pose(sv, 0);
    cam_set(&scene->camera, show_glide_pose(&glide_from, &to, glide_t));
}

// ------------------------------------------------------------------------
// The tour: rows and pictures
// ------------------------------------------------------------------------

static bool tour_pictures;      // this tour sends a picture per view: the boot tour of make SHOWCASE=1 only

static void tour_begin(Scene *scene, bool at_boot) {
    show_tour_start(&tour, SHOW_VIEW_COUNT, at_boot, !at_boot);
    tour_pictures = at_boot;
    glide_from = cam_pose(&scene->camera);                  // the first view glides in from here
    view_frames = 0;
    debugf("SHOW_META,build=%s,date=%s %s,views=%d,settle=%d,measure=%d,boot=%d\n", ENGINE_BUILD_NAME,
           __DATE__, __TIME__, SHOW_VIEW_COUNT, SHOW_SETTLE_FRAMES, SHOW_MEASURE_FRAMES, at_boot);
    debugf("%s\n", SHOW_HDR);
    debugf("%s\n", SHOW_DETAIL_HDR);
    boot_waiting = at_boot && get_ticks() < (uint64_t)SHOW_BOOT_SETTLE_S * TICKS_PER_SECOND;
    if (boot_waiting)
        debugf("SHOW_SETTLE,start,%.1f s after reset,measuring from %d s\n",
               (float)get_ticks() / TICKS_PER_SECOND, SHOW_BOOT_SETTLE_S);
    hud_changed = true;
}

// The player ends the tour (Z, or Start for the menu): the scene's own blend
// again, the camera theirs
static void tour_end_by_player(void) {
    show_tour_stop(&tour);
    boot_waiting = false;
    view_sel = -1;
    if (additive) make_emitters(false);
    hud_changed = true;
}

static void tour_sample(void) {
    const EngineStats *s = stats_get();                      // the frame before: a measured one
    show_measure_add(&measure, stats_tris_total(s), s->tris_mesh, s->tris_floor, s->tris_shadow,
                     s->tris_particle, s->mesh_draws, s->mesh_culled_frustum, s->particles_alive);
    if (!assets) return;                                     // nothing loaded, nothing drawn
    for (int i = 0; i < SHOW_PROP_COUNT; i++) {
        const PropState *ps = &assets->prop[i];
        const MeshLOD *lod = assets->lod[show_props[i].mesh];
        if (ps->inst >= 0 && lod && lod->count > 1) measure.levels[ps->level]++;
    }
}

static void tour_report(Scene *scene) {
    const ShowView *v = show_view(tour.view);
    FrameTimeStats ft;
    frametime_get(&ft, engine_frame_budget_ms());
    const MemStats *mem = memstats_get();
    ShowRow r = {
        .index = tour.view, .name = v->name, .frames = ft.count, .fps = ft.fps,
        .cpu_avg_ms = ft.cpu_avg_ms, .cpu_max_ms = ft.cpu_max_ms,
        .tris = show_measure_avg(&measure, measure.tris),
        .mesh_draws = show_measure_avg(&measure, measure.mesh_draws),
        .point_lights = scene->lighting.point_light_count,
        .particles = show_measure_avg(&measure, measure.particles),
        .heap_kb = mem->heap_used / 1024,
    };
    char row[256];
    show_format_row(row, sizeof(row), &r);
    debugf("%s\n", row);

    // Where the time went (the profiler's averages over the last ~32 frames)
    // and what the triangles were
    const RdpCounters *rdp = profiler_rdp_get();
    ShowDetail d = {
        .index = tour.view, .name = v->name, .time = show_time(time_id)->name, .flags = flags_now(),
        .mesh_tris = show_measure_avg(&measure, measure.mesh_tris),
        .floor_tris = show_measure_avg(&measure, measure.floor_tris),
        .shadow_tris = show_measure_avg(&measure, measure.shadow_tris),
        .particle_tris = show_measure_avg(&measure, measure.particle_tris),
        .culled_draws = show_measure_avg(&measure, measure.mesh_culled),
        .levels = {show_measure_avg(&measure, measure.levels[0]), show_measure_avg(&measure, measure.levels[1]),
                   show_measure_avg(&measure, measure.levels[2])},
        .late = ft.late,
        .rdp_busy_ms = rdp->available ? rdp->busy_ms : -1.0f,
    };
    if (g_prof_on) {
        static const int slots[SHOW_DETAIL_SLOTS] = {PROF_UPDATE, PROF_DRAW, PROF_OBJECTS, PROF_FLOOR,
                                                     PROF_SHADOWS, PROF_SKY, PROF_PARTICLE_DRAW, PROF_HUD};
        const ProfilerFrame *pf = profiler_get();
        for (int i = 0; i < SHOW_DETAIL_SLOTS; i++) d.slot_us[i] = pf->avg_us[slots[i]];
    }
    show_format_detail(row, sizeof(row), &d);
    debugf("%s\n", row);
    (void)r; (void)row; (void)mem; (void)d;                  // debugf is compiled out in release

    // The picture on screen is this view's last measured frame. The transfer
    // stalls ~0.2 s: after the measurement, in the update, never while a
    // frame records (debug/remote.h). Only the boot tour sends it: a tour a
    // player starts with Z must not hitch at every view because a PC listens
    if (tour_pictures) remote_screenshot(v->name);
}

// ------------------------------------------------------------------------
// HUD
// ------------------------------------------------------------------------

// The bottom panel holds its two monospace lines exactly (each line's box:
// 8 rows above its baseline, 4 below), 8 rows above the screen's bottom
#define HUD_LINE_H   12
#define HUD_BOT_H    (2 * HUD_LINE_H)
#define HUD_BOT_Y    (ENGINE_SCREEN_H - 8 - HUD_BOT_H)
#define HUD_BOT_LINE(i) (HUD_BOT_Y + 8 + (i) * HUD_LINE_H)

static void hud_setup(void) {
    if (hud_ready) return;
    const int w = ENGINE_SCREEN_W;
    hud_panel_init(&hud_top, 0, 2, w, 30, true, HUD_REFRESH, HUD_RENDER_BUDGET);
    hl_title = hud_panel_line(&hud_top, 8, 14, w - 16, FONT_UI_VAR, ALIGN_CENTER);
    hl_view  = hud_panel_line(&hud_top, 8, 27, w - 16, FONT_UI_MONO, ALIGN_CENTER);
    hud_panel_init(&hud_bot, 0, HUD_BOT_Y, w, HUD_BOT_H, true, HUD_REFRESH, HUD_RENDER_BUDGET);
    hl_perf = hud_panel_line(&hud_bot, 6, HUD_BOT_LINE(0), w - 12, FONT_UI_MONO, ALIGN_CENTER);
    hl_keys = hud_panel_line(&hud_bot, 6, HUD_BOT_LINE(1), w - 12, FONT_UI_MONO, ALIGN_CENTER);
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
    // hud_panel_due() first: it counts the frames
    bool top_due = hud_panel_due(&hud_top) || hud_changed;
    bool bot_due = hud_panel_due(&hud_bot) || hud_changed;
    char line[UI_SLOT_TEXT];
    bool touring = show_tour_on(&tour);
    if (top_due) {
        show_hud_title(line, sizeof(line), time_id);
        hud_panel_set(&hud_top, hl_title, st->hud_title, line);
        show_hud_view(line, sizeof(line), touring ? tour.view : view_sel, touring, flags_now());
        hud_panel_set(&hud_top, hl_view, touring ? st->hud_accent : st->hud_text, line);
    }
    if (bot_due) {
        uint32_t now = TICKS_READ();
        if (hud_fps_ticks == 0 || TICKS_DISTANCE(hud_fps_ticks, now) > (int32_t)(TICKS_PER_SECOND / 2)) {
            hud_fps = display_get_fps();
            hud_fps_ticks = now;
        }
        const EngineStats *s = stats_get();
        show_hud_perf(line, sizeof(line), hud_fps, profiler_cpu_ms(), (int)stats_tris_total(s),
                      (int)(s->mesh_draws - s->mesh_culled_frustum));
        hud_panel_set(&hud_bot, hl_perf, st->hud_accent, line);
        hud_panel_set(&hud_bot, hl_keys, st->hud_text,
                      touring ? "Z:stop tour  Start:menu" : "A:time B:tint C>:shade L/R:view Z:tour");
    }
    hud_changed = false;
}

// ------------------------------------------------------------------------
// Scene callbacks
// ------------------------------------------------------------------------

static void showcase_init(Scene *scene) {
    heap_enter = heap_used();
    tinted = false;
    additive = false;
    hud_changed = true;
    hud_fps = 0.0f;
    hud_fps_ticks = 0;
    relic_t = 0.0f;
    relic_pos = show_relic_position(0.0f);
    memset(anims, 0, sizeof(anims));
    show_tour_stop(&tour);
    boot_waiting = false;
    show_measure_reset(&measure);

    action_context_init(&show_ctx, "Showcase", 0, CTX_CONSUME, show_bindings, ARRAY_LEN(show_bindings));
    for (int p = 0; p < ACTION_PLAYERS; p++) action_push_context(p, &show_ctx);
    action_set_names(ACTION_GAME_FIRST, show_action_names, SHOW_ACTION_COUNT);
    // The Start menu with this scene's options; every one of them is applied
    // by the first update (the scene before may have been a benchmark)
    menu_driver_begin(show_options, ARRAY_LEN(show_options));

    // Fog, sky, the grade, the shading override and the action names are
    // engine-wide: the times of day and C-Right change them, and the next
    // scene starts from the game's defaults again (scene_init(), F23). The
    // particles are drawn in the post-draw, so the grade comes after them,
    // not in scene_draw() (docs/SKY.md)
    grade_set_deferred(true);

    // The meshes and the sprites their materials name, placed from the
    // geometry window's start (scene_init reset the placement)
    mesh_textures_init(&tex, &MESH_TEXTURES_CONFIG(.log_row = "SHOW_TEX"));   // rom:/<name>.sprite, slots 8-15
    instance_matrix_clear();
    relic_inst = -1;
    assets = malloc(sizeof(*assets));
    if (assets) {
        memset(assets, 0, sizeof(*assets));
        load_meshes();
        place_props();
    }
    int heap_panorama = heap_used();
    if (!skybox_load(SHOW_PANORAMA)) debugf("SHOW_LOAD,sky_panorama,0,failed\n");
    heap_panorama = heap_used() - heap_panorama;

    // The torches' lights and flames stand where the table puts the torches,
    // whether their mesh loaded or not. The flames' sheet first: an emitter is
    // created only with its sheet loaded (without it the torches have no flames)
    for (int i = 0, t = 0; i < SHOW_PROP_COUNT && t < SHOW_TORCHES; i++)
        if (show_props[i].mesh == SHOW_MESH_TORCH) torch_prop[t++] = i;
    int heap_flames = heap_used();
    anim_texture_load(&flame_tex, FLAME_SHEET, GAME_SHOWCASE_SHEET_SLOT_LO, GAME_SHOWCASE_SHEET_SLOT_HI);
    heap_flames = heap_used() - heap_flames;
    lights_lit = 0;
    make_emitters(false);

    LightConfig *L = &scene->lighting;
    L->specular_intensity = 0.3f;                           // stone and bronze, not plastic
    L->shadow.mode = SHADOW_PROJECTED;                      // casters choose blob or projected (draw)
    floor_shadow_decal(L);           // shadows as decals on the floor (Phase 3 S8)
    L->shadow.blob_radius = BLOB_RADIUS;

    // The first view, still: its pose is also where a tour's first glide starts.
    // The stick orbits within the courtyard's limits (every view lies inside them)
    camera_init(&scene->camera, &CAMERA_DEFAULT);
    camera_set_orbit_limits(&scene->camera, CAM_EL_MIN, CAM_EL_MAX, CAM_DIST_MIN, CAM_DIST_MAX);
    view_sel = 0;
    view_last = 0;
    view_frames = 0;
    glide_t = 1.0f;
    glide_from = show_view_pose(show_view(0), 0);
    cam_set(&scene->camera, glide_from);
    camera_update(&scene->camera);                          // drawn from this pose from the first frame
    apply_time(scene, show_view(0)->time);

    if (boot_tour) {
        boot_tour = false;                                  // once: not after leaving and coming back
        tour_begin(scene, true);
    }
    debugf("SHOW_HEAP,init,enter=%d,meshes=%d,sprites=%d,panorama=%d,flames=%d,total=%d\n", heap_enter,
           assets ? assets->heap_meshes : -1, tex.bytes, heap_panorama, heap_flames, heap_used() - heap_enter);
    (void)heap_panorama; (void)heap_flames;
}

static void showcase_update(Scene *scene, float dt) {
    // The Start menu: any player's Start opens it. A running tour ends first
    // (a menu over a measured view would be measured with it). Under the open
    // menu the courtyard keeps moving, the scene's buttons rest
    bool was_open = menu_driver_is_open();
    bool menu_open = menu_driver_update(SACT_MENU, true);
    if (menu_open && !was_open && show_tour_on(&tour)) {
        debugf("SHOW,ABORTED,%d\n", tour.view);
        tour_end_by_player();
    }
    if (!menu_open && settings_trigger(SETTING_RESET_SCENE)) {
        scene->reset_requested = true;
        return;
    }
    game_menu_apply_system();

    // The tour first: its report reads the frames before this one
    bool settled = get_ticks() >= (uint64_t)SHOW_BOOT_SETTLE_S * TICKS_PER_SECOND;
    unsigned ev = show_tour_frame(&tour, settled);
    if ((ev & SHOW_EV_VIEW) && boot_waiting) {
        boot_waiting = false;
        debugf("SHOW_SETTLE,done\n");
    }
    if (ev & SHOW_EV_VIEW) enter_view(scene, tour.view, true);
    if (ev & SHOW_EV_MEASURE) {
        frametime_reset();
        show_measure_reset(&measure);
    }
    if (ev & SHOW_EV_SAMPLE) tour_sample();
    if (ev & SHOW_EV_REPORT) tour_report(scene);
    if (ev & SHOW_EV_END) {
        debugf("SHOW,END,%d\n", SHOW_VIEW_COUNT);
        if (additive) make_emitters(false);                 // the scene's own blend again
        hud_changed = true;
    }

    // While the tour runs it owns the camera, the time, the tint, the shading
    // and the blend, and the camera, the relic, the lights and the particles
    // move by whole frames (the particles' spawns are random all the same)
    bool touring = show_tour_on(&tour);
    if (menu_open) {
        // nothing: the menu has the buttons
    } else if (action_pressed(0, SACT_TOUR)) {
        if (touring) tour_end_by_player();
        else         tour_begin(scene, false);
        touring = show_tour_on(&tour);
    } else if (!touring) {
        float ox = action_value(0, SACT_ORBIT_X), oy = action_value(0, SACT_ORBIT_Y);
        int zoom = action_held(0, SACT_ZOOM_OUT) - action_held(0, SACT_ZOOM_IN);
        if (ox != 0.0f || oy != 0.0f || zoom) {
            Camera *c = &scene->camera;
            if (view_sel >= 0) hud_changed = true;
            view_sel = -1;                                  // the player has the camera
            camera_orbit(c, -ox * ORBIT_SPEED * dt, oy * ORBIT_SPEED * dt);   // within the camera's limits (init)
            camera_zoom(c, zoom * ZOOM_SPEED * dt);
        }
        int step = action_pressed(0, SACT_VIEW_NEXT) - action_pressed(0, SACT_VIEW_PREV);
        if (step) enter_view(scene, view_last + step, false);
        if (action_pressed(0, SACT_TIME)) apply_time(scene, time_id + 1);
        if (action_pressed(0, SACT_TINT)) set_tint(!tinted);
        if (action_pressed(0, SACT_SHADING)) {
            // Smooth materials as authored, or every one flat (S5's A/B)
            mesh_set_shading_override(all_flat() ? MESH_SHADING_MATERIAL : MESH_SHADING_FLAT);
            hud_changed = true;
        }
    }
    float sdt = touring ? 1.0f / 60.0f : dt;

    camera_step(scene, sdt);
    view_frames++;
    camera_update(&scene->camera);           // this frame's eye for the levels (scene_update's is then a no-op)

    // The relic turns and bobs; its light and sparkles go with it
    relic_t += sdt;
    relic_pos = show_relic_position(relic_t);
    if (relic_inst >= 0) {
        const ShowProp *rp = &show_props[SHOW_PROP_RELIC];
        mat4_from_srt(instance_matrix_model(relic_inst), &rp->scale, show_relic_tilt(relic_t),
                      show_relic_yaw(relic_t), 0.0f, &relic_pos);
    }
    LightConfig *L = &scene->lighting;
    L->point_lights[0].position = relic_pos;
    light_anim_update(anims, SHOW_LIGHTS, L->point_lights, L->point_light_count, sdt);
    particle_emitter_set_position(emitter_sparkle, relic_pos);
    if (L->point_light_count > SHOW_LIGHT_WISP)
        particle_emitter_set_position(emitter_wisp, L->point_lights[SHOW_LIGHT_WISP].position);

    // Levels of detail: per prop one squared distance and two compares
    // against its precomputed switch points (docs/LOD.md, mesh_lod_bands)
    if (assets) {
        vec3_t eye = scene->camera.position;
        for (int i = 0; i < SHOW_PROP_COUNT; i++) {
            PropState *ps = &assets->prop[i];
            const MeshLOD *lod = assets->lod[show_props[i].mesh];
            if (ps->inst < 0 || !lod || lod->count < 2) continue;
            vec3_t e = mesh_lod_band_eye(&ps->bands, eye);
            vec3_t p = show_props[i].pos;
            float dx = p.x - e.x, dy = p.y - e.y, dz = p.z - e.z;
            int l = mesh_lod_band_select(&ps->bands, dx * dx + dy * dy + dz * dz, ps->level);
            if (l != ps->level) {
                ps->level = (int8_t)l;
                instance_matrix_set_mesh(ps->inst, lod->level[l]);
            }
        }
    }

    PROF_BEGIN(PROF_PARTICLE_UPDATE);
    particle_update(sdt);
    PROF_END(PROF_PARTICLE_UPDATE);
}

static void showcase_draw(Scene *scene) {
    (void)scene;
    const Camera *cam = scene_view_camera();
    const LightConfig *L = scene_view_light();

    PROF_BEGIN(PROF_FLOOR);
    floor_draw(cam, L);
    PROF_END(PROF_FLOOR);

    // Shadows on the floor first (Z read, no Z write), under the props
    if (assets && assets->caster_count) {
        PROF_BEGIN(PROF_SHADOWS);
        shadow_begin(cam, L);
        for (int c = 0; c < assets->caster_count; c++) {
            const ShowCaster *sc = &assets->caster[c];
            ShadowCaster cs = {.mesh = instance_matrix_mesh(sc->inst), .model = instance_matrix_model(sc->inst),
                               .position = sc->pos, .bound_radius = sc->bound};
            if (sc->projected) shadow_draw_projected(cam, L, &cs);
            else               shadow_draw_blob(cam, L, &cs);
        }
        shadow_end();
        PROF_END(PROF_SHADOWS);
    }

    PROF_BEGIN(PROF_OBJECTS);
    instance_matrix_draw(cam, L);
    PROF_END(PROF_OBJECTS);
}

static void showcase_post_draw(Scene *scene) {
    (void)scene;
    PROF_BEGIN(PROF_PARTICLE_DRAW);
    particle_draw(scene_view_camera());
    PROF_END(PROF_PARTICLE_DRAW);
    postfx_draw_grade();                                    // after the flames, before the HUD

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

static void showcase_cleanup(Scene *scene) {
    int heap0 = heap_used();
    if (tour.phase != SHOW_TOUR_OFF) debugf("SHOW,ABORTED,%d\n", tour.view);
    show_tour_stop(&tour);
    menu_driver_end();                                      // an open menu closes as Cancel
    hud_free();
    particle_cleanup();
    anim_texture_free(&flame_tex);          // after the emitters that drew from it
    // The engine would unload the panorama after this cleanup (F23); unloaded
    // here, SHOW_HEAP's "after" counts it. The grade: the next scene_init()
    skybox_unload();
    instance_matrix_clear();
    relic_inst = -1;
    if (assets) {
        free_meshes();
        free(assets);
        assets = NULL;
    }
    free_textures();
    tinted = false;
    additive = false;
    scene->lighting.point_light_count = 0;

    for (int p = 0; p < ACTION_PLAYERS; p++) action_pop_context(p, &show_ctx);
    // The HUD's surfaces, the panorama and the sprites above go back to the
    // heap once the RDP is past the frames that use them (engine_call_after_rdp):
    // on a switch before the next scene's init, on a soft reset a frame or two
    // later. Debug builds wait for them here, after every free is queued, so
    // that SHOW_HEAP's "after" is the heap with the whole cleanup done (equal to
    // "enter" when nothing leaks); release builds do not wait
#ifndef NDEBUG
    rspq_wait();
#endif
    debugf("SHOW_HEAP,cleanup,before=%d,after=%d,enter=%d\n", heap0, heap_used(), heap_enter);
    (void)heap0;
}

static Scene showcase_scene = {
    .name = "Showcase",
    // No declared textures: the meshes' sprites come through the resolver
    // (slots 8-15), freed by the cleanup
    .texture_count = 0,
    .world_offset = {0, 0, 0},
    .bg_color = {0xC0, 0xD8, 0xE8, 0xFF},
    .on_init = showcase_init,
    .on_update = showcase_update,
    .on_draw = showcase_draw,
    .on_post_draw = showcase_post_draw,
    .on_cleanup = showcase_cleanup,
    .loaded = false,
};

Scene *showcase_scene_get(void) {
    return &showcase_scene;
}
