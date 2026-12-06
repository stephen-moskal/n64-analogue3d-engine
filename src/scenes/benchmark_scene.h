#ifndef BENCHMARK_SCENE_H
#define BENCHMARK_SCENE_H

/*
 * Benchmark scene (ROADMAP_v2 P1.8).
 *
 * A deterministic stress test: each benchmark ramps one load (objects,
 * particles, point lights, distinct textures, shadows, full-screen fill
 * layers) in steps. Each step runs 60 warm-up frames and 240 measured frames
 * with a fixed camera path, then prints one CSV row over debugf:
 *
 *   BENCH,<kind>,<step>,<param>,<frames>,<fps>,<avg_ms>,<p99_ms>,<low1_fps>,
 *         <cpu_avg_ms>,<cpu_max_ms>,<rdp_busy_ms>,<rdp_busy_pct>,<tris>,
 *         <tex_uploads>,<heap_kb>
 *
 * and "BENCH,END,..." when done. Start from the Debug tab (Scene: Benchmark,
 * Bench: which one). Press Start to abort. The scene returns to the demo when
 * finished. Capture with `sc64deployer debug | Tee-Object capture.log` and
 * compare runs with tools/bench_compare.py.
 */

#include <stdbool.h>
#include "../scene/scene.h"

/*
 * The benchmark kinds, one line each: X(id, CSV name, Debug tab label, ops,
 * description). The BenchKind enum (BENCH_<id>, in this order: the Debug
 * tab's Bench option is cast straight to it), the CSV `kind` column, the
 * Bench labels and the HUD's description (one %d for the step parameter) are
 * all generated from it. A kind in its own file names its ops object here,
 * OPS(bench_<kind>_ops) (src/scenes/bench_kind.h); NO_OPS kinds are built
 * into benchmark_scene.c. Adding a kind: one line above the end marker of
 * BENCH_KINDS_MENU (a kind a person picks in the Debug tab) or of
 * BENCH_KINDS_BOOT (measured only by a boot-benchmark ROM), plus its
 * bench_<kind>.c (docs/EXTENDING.md, "Add a benchmark kind").
 *
 * Not in All: Overload (D18), Layout (D26), Audio, UI, Latency (S9), Mesh
 * (Phase 3 S1, S3), RSP (Phase 3 S2, D38), Assets (Phase 3 S4), Sky
 * (Phase 3 S9), LOD (Phase 3 S10), Shade (Phase 3 S5), Display (Phase 3
 * S11a), Anim (Phase 3 S7a), TMEM (Phase 3 S6), Alpha (Phase 3 S8),
 * Sprites (Phase 3 S7b), Material (Phase 3 S11b), T3D (Phase 4 T2) and
 * Formats (Phase 4 X1).
 */
#define BENCH_KINDS_MENU(X)                                                                             \
    X(ALL,       "all",       "All",       NO_OPS,              "Empty scene: engine baseline")         \
    X(OBJECTS,   "objects",   "Objects",   NO_OPS,              "%d flat pillars, 32 tris each")        \
    X(PARTICLES, "particles", "Particles", NO_OPS,              "%d: blend*1000+particles (0 additive, 1 alpha, 2 both)") \
    X(LIGHTS,    "lights",    "Lights",    NO_OPS,              "16 pillars lit by %d point lights")    \
    X(TEXTURES,  "textures",  "Textures",  NO_OPS,              "16 boxes, %d distinct textures")       \
    X(SHADOWS,   "shadows",   "Shadows",   NO_OPS,              "16 pillars, shadow mode %d:off/blob/proj") \
    X(FILLRATE,  "fillrate",  "Fillrate",  NO_OPS,              "%d full-screen blended layers")        \
    X(OVERLOAD,  "overload",  "Overload",  NO_OPS,              "+%d ms CPU burn, floor + 16 pillars")  \
    X(AUDIO,     "audio",     "Audio",     NO_OPS,              "%d: codec*100+poll*10+sfx (0 none 1 raw 2 vadpcm 3 opus)") \
    X(UI,        "ui",        "UI",        NO_OPS,              "%d: menu 0x-1x, style 2x-3x, HUD 4x, dlg 5x") \
    X(LATENCY,   "latency",   "Latency",   NO_OPS,              "%d: latency*100+burn ms (0 classic, 1 low, 2 lowest)") \
    X(MESH,      "mesh",      "Mesh",      OPS(bench_mesh_ops), "%d: variant*1000+objects")             \
    X(ASSETS,    "assets",    "Assets",    OPS(bench_assets_ops), "%d: variant*1000+objects (0 C pillar, 1 pillar.mesh, 2+ files)") \
    X(SKY,       "sky",       "Sky",       OPS(bench_sky_ops),  "%d: variant*1000+objects (0 gradient, 1 ci4, 2 +grade, 3 fade, 4 ci8, 5 rgba16, 6 32 rows, 7 2x)") \
    X(LOD,       "lod",       "LOD",       OPS(bench_lod_ops),  "%d: variant*1000+objects (0 off, 1 on, 2 bias, 3-4 lights, 5-6 barrels, 7 pick, 8 warm)") \
    X(SHADE,     "shade",     "Shade",     OPS(bench_shade_ops), "%d: variant*1000+objects (flat/smooth pairs)") \
    X(ANIM,      "anim",      "Anim",      OPS(bench_anim_ops), "%d: variant*1000+players (0 one update, 1 two halves warm, 2 finished)") \
    X(TMEM,      "tmem",      "TMEM",      OPS(bench_tmem_ops), "%d: variant*1000+textures (0 rgba16, 1 ordered, 2 ci4, 3 ordered)") \
    X(ALPHA,     "alpha",     "Alpha",     OPS(bench_alpha_ops), "%d: variant*1000+objects (0 opaque, 1 unsorted, 2 sorted, 3 fog, 4 tex, 5 Scene.objects, 6 mixed, 7-8 orbit, 9 decals)") \
    X(SPRITES,   "sprites",   "Sprites",   OPS(bench_sprites_ops), "%d: variant*1000+count (0-4 billboards, 5-9 particles, 10 mixed, 11 large)") \
    X(MATERIAL,  "material",  "Material",  OPS(bench_material_ops), "%d: variant*1000+objects (0-5 water, 6-10 ground mipmaps, 11-13 field, 14 fallback)") \
    /* new kinds a person picks from the Debug tab go above this line */

// Boot-only kinds: measured by a boot-benchmark ROM (make BENCH=1 BENCH_KIND=<NAME>),
// not offered in the Debug tab's Bench item, which holds MENU_MAX_OPTIONS choices.
// A kind that only makes sense as an unattended measurement goes here.
#define BENCH_KINDS_BOOT(X)                                                                             \
    X(LAYOUT,    "layout",    "Layout",    NO_OPS,              "%d: variant*1000+pillars (0 shared, 1-4 at 0/2/4/6 KB, 5 reversed)") \
    X(RSP,       "rsp",       "RSP",       NO_OPS,              "%d: variant*1000+pillars")             \
    X(DISPLAY,   "display",   "Display",   OPS(bench_display_ops), "%d: VI mode (filter*10+gamma)*100+part") \
    BENCH_KIND_FORMATS(X)                                                                               \
    BENCH_KIND_TERRAIN(X)                                                                               \
    BENCH_KIND_T3D(X)                                                                                   \
    /* new boot-only kinds go above this line */

// Bench = T3D (Phase 4 T2, bench_t3d.c): the CPU path against Tiny3D, the
// three clocks. Only in a boot benchmark that runs it, built with Tiny3D on
// (make BENCH=1 BENCH_KIND=T3D T3D=1 sets ENGINE_BENCH_T3D): any other build,
// T3D=1 benchmark twins included, calls none of Tiny3D through it, so its
// image stays its twin's (tools/ci_build.sh checks it)
#if defined(ENGINE_BENCH_T3D) && ENGINE_BENCH_T3D
#define BENCH_KIND_T3D(X) \
    X(T3D,       "t3d",       "T3D",       OPS(bench_t3d_ops),  "%d: variant*1000+count (0 cpu, 1-9 Tiny3D, 10 wall, 11-13 mixed, 15-19 music/A-B/Z, 20-27 fill)")
#else
#define BENCH_KIND_T3D(X)
#endif

// Bench = Formats (Phase 4 X1, bench_formats.c): every texel format, the
// flipbook and the palette operations. Only in a boot benchmark that runs it
// (make BENCH=1 BENCH_KIND=FORMATS: src/scenes/game.mk sets
// ENGINE_BENCH_FORMATS): the demo uses the palette and format modules only
// here, so every other build links none of them, nor the kind's own code
#if defined(ENGINE_BENCH_FORMATS) && ENGINE_BENCH_FORMATS
#define BENCH_KIND_FORMATS(X) \
    X(FORMATS,   "formats",   "Formats",   OPS(bench_formats_ops), "%d: variant*1000+count (0-12 formats, 20-24 drawers, 30-35 palettes)")
#else
#define BENCH_KIND_FORMATS(X)
#endif

// Bench = Terrain (Phase 4 H1, bench_terrain.c): the height field's queries,
// rays and the walker. Only in a boot benchmark that runs it (make BENCH=1
// BENCH_KIND=TERRAIN sets ENGINE_BENCH_TERRAIN): the demo's other builds link
// none of the terrain code through it
#if defined(ENGINE_BENCH_TERRAIN) && ENGINE_BENCH_TERRAIN
#define BENCH_KIND_TERRAIN(X) \
    X(TERRAIN,   "terrain",   "Terrain",   OPS(bench_terrain_ops), "%d: variant*1000+count (0 height, 1 sample, 2 ray down, 3-5 rays 256/1024/4096, 6 world ray, 7 sphere, 8 walker)")
#else
#define BENCH_KIND_TERRAIN(X)
#endif

// Every kind: the menu's first (the Bench option's value is the BenchKind), then the boot-only ones
#define BENCH_KINDS(X) BENCH_KINDS_MENU(X) BENCH_KINDS_BOOT(X)

typedef enum {
#define BENCH_KIND_ENUM(id, name, label, ops, desc) BENCH_##id,
    BENCH_KINDS(BENCH_KIND_ENUM)
#undef BENCH_KIND_ENUM
    BENCH_KIND_COUNT
} BenchKind;

// How many kinds the Debug tab's Bench item offers: the first ones of the enum
enum {
#define BENCH_KIND_ONE(id, name, label, ops, desc) + 1
    BENCH_KIND_MENU_COUNT = 0 BENCH_KINDS_MENU(BENCH_KIND_ONE)
#undef BENCH_KIND_ONE
};

Scene *benchmark_scene_get(void);
void   benchmark_scene_configure(BenchKind kind);   // before switching to the scene
bool   benchmark_scene_finished(void);              // true once done or aborted
bool   benchmark_scene_aborted(void);               // the last run was aborted (Start)
const char *benchmark_kind_name(BenchKind kind);

#endif
