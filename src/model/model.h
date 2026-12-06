#ifndef MODEL_H
#define MODEL_H

// The Tiny3D module (Phase 4 T1, T4; docs/MODELS.md, docs/RENDER_PATHS.md):
// draws with Tiny3D, the engine's second, optional render path, in the same
// frame as the CPU path of render/. Compiled only when a build switches
// Tiny3D on (T3D=1, or GAME_T3D_DEFAULT or GAME_T3D := 1 in a game's game.mk;
// ENGINE_T3D is 1 then). What it offers:
//   - the pass: Tiny3D's drawing inside the engine's frame, with the scene's
//     camera, sun, point lights and fog bridged (or unlit), and options;
//   - per-frame matrices (a ring) and matrix builders;
//   - models: rom:/models/<name>.t3dm files from Blender (docs/ASSET_PIPELINE.md),
//     loaded and freed safely, drawn whole, by part, opaque and translucent
//     apart, with bounds, scrolling textures and statistics;
//   - scene objects that draw a model;
//   - in headers of their own (T5a): a large model drawn by part, culled, with
//     levels of detail (model_scenery.h), and instance tables of models and
//     LOD chains of models (model_instances.h).
//
// A scene that draws a model (examples/t3d/example_model.c is the whole of one;
// a large model culled part by part, the shrine valley: docs/LARGE_SCENES.md):
//
//   on_init:    model_start();                                  // Tiny3D up, outside a frame
//               model_load(&lamp, "rom:/models/lamp.t3dm");      // false: an empty model, logged
//               lamp_matrix = model_matrix_alloc();              // a matrix that never changes
//               model_matrix_srt(lamp_matrix, &scale, &rot, &pos);
//   on_draw:    if (model_pass_begin(scene_view_camera(), scene_view_light())) {
//                   model_draw(&lamp, lamp_matrix);              // opaque parts
//                   model_draw_translucent(&lamp, lamp_matrix);  // after everything opaque
//                   model_pass_end();
//               }
//               ... then the CPU path: floor_draw(), the scene's objects (scene_draw)
//   on_cleanup: model_free(&lamp); model_matrix_free(lamp_matrix); model_release();
//
// The rules the frame queue sets (docs/ENGINE.md; the spike T0, ROADMAP_v2 §8.2):
//   - Tiny3D starts outside a recorded frame (t3d_init registers an RSP
//     overlay, which libdragon refuses while a frame records). The module
//     starts it at its first call made outside one, so a game or a scene that
//     never calls the module allocates nothing and runs no Tiny3D code. Call
//     model_start() in on_init, before loading a model or recording a block of
//     Tiny3D commands. Tiny3D then stays up for the run: it is never destroyed
//     (that would unregister the overlay frames still queued call).
//   - Load models and record blocks in update code (on_init), never while a
//     frame records (model_load() refuses then); draw them in draw code; free
//     them with model_free() (it defers through engine_call_after_rdp()).
//   - Tiny3D reads a matrix when the RSP runs the draw, frames after the CPU
//     wrote it: a matrix that changes per frame comes from model_frame_matrix()
//     (the ring below), never a static one rewritten each frame.
//   - Draw order in a frame: sky (scene_draw) -> Z clear (scene_draw) -> the
//     Tiny3D pass (the start of on_draw) -> the CPU path -> colour grade -> HUD.
//   - Inside a pass a game may also call Tiny3D directly (t3d_matrix_*,
//     rspq_block_run of its own blocks, t3d_vert_load, t3d_tri_*, t3d_light_*,
//     t3d_state_*). Outside a pass only what touches no state of the frame:
//     vertex packing, the matrix builders. Tiny3D draws 70 vertices per load
//     (T3D_VERTEX_CACHE_SIZE): geometry built in C with more vertices is drawn
//     in several loads.

#include <stdbool.h>
#include <stdint.h>
#include "model_t3d.h"                  // Tiny3D's headers
#include "model_calc.h"                 // ModelPassOpts, ModelBox: the module's pure part
#include "model_hot.h"                  // MODEL_HOT: placement of per-object code
#include "model_light.h"                // model_light_set(): an object lit by a light probe's sample
#include "../engine/engine_config.h"
#include "../render/camera.h"
#include "../render/lighting.h"
#include "../scene/scene.h"

// --- Limits (-D in CFLAGS, a game's game.mk, and a clean build; docs/CONFIG.md) ---

// Matrices model_frame_matrix() hands out per frame: one per drawn object
// whose matrix changes (64 bytes each, MODEL_RING_DEPTH frames of them)
#ifndef MODEL_FRAME_MATRICES
#define MODEL_FRAME_MATRICES 128
#endif
// Frames of matrices that exist at once. A frame's matrices are read by the
// RSP up to ENGINE_FB_COUNT - 1 frames after the CPU wrote them (libdragon
// hands out a framebuffer for frame F + 2 only once F is on screen), plus the
// frames a game writes ahead: ENGINE_FB_COUNT allows matrices written one
// frame early (in the previous frame's draw). Two frames early needs one more.
#ifndef MODEL_RING_DEPTH
#define MODEL_RING_DEPTH ENGINE_FB_COUNT
#endif
// model_pass_begin() calls per frame: each attaches the camera, whose two
// matrices live MODEL_RING_DEPTH frames as well. Group a frame's Tiny3D
// drawing into few passes (each sets the RDP mode and ends by invalidating
// TMEM): one for the scenery, one for an instance table
#ifndef MODEL_PASSES_PER_FRAME
#define MODEL_PASSES_PER_FRAME 4
#endif
// Levels of Tiny3D's matrix stack (t3d_matrix_push), 64 bytes each, for the run
#ifndef MODEL_MATRIX_STACK
#define MODEL_MATRIX_STACK 8
#endif
// Materials of one model: a material's index is a byte in the module's part
// table, 255 meaning none, so at most 254 (model_file.c's assert); a model
// with more is refused at load (logged)
#ifndef MODEL_MAX_MATERIALS
#define MODEL_MAX_MATERIALS 64
#endif
_Static_assert(MODEL_RING_DEPTH >= ENGINE_FB_COUNT - 1, "MODEL_RING_DEPTH: at least ENGINE_FB_COUNT - 1 frames");
_Static_assert(MODEL_FRAME_MATRICES >= 1 && MODEL_FRAME_MATRICES <= 4096, "MODEL_FRAME_MATRICES: 1..4096");
_Static_assert(MODEL_PASSES_PER_FRAME >= 1 && MODEL_MATRIX_STACK >= 2, "a pass a frame, two stack levels");
_Static_assert(MODEL_MAX_MATERIALS >= 1 && MODEL_MAX_MATERIALS <= 255, "MODEL_MAX_MATERIALS: 1..255");

// --- Starting and stopping ---

// Starts what the module needs: Tiny3D, once per run, and the current
// scene's matrix ring and camera matrices (MODEL_RING_DEPTH *
// MODEL_FRAME_MATRICES * 64 bytes of uncached heap, 24 KB by default, and
// 1.5 KB). model_load(), model_pass_begin*() and model_frame_matrix*() do it
// as well; call it in on_init (update code) so that Tiny3D's commands can be
// recorded there. Once it has run, calls from draw code are fine. True when
// both are up (at once when they already are). False while a frame records if
// Tiny3D has never started (it cannot start then; logged once), and when the
// heap is out (logged once; what was allocated goes back at once, and the next
// try is in the next frame).
bool model_start(void);

// Gives the scene's ring and camera matrices back once the RSP and RDP are
// past every frame that reads them (engine_call_after_rdp()); the next call
// allocates new ones. Call it in on_cleanup, after model_free() of the
// scene's models. Tiny3D itself stays up, and so does the module's viewport
// struct (Tiny3D keeps a pointer to it). A scene that never calls it leaves
// them to the next scene, which reuses them. A pass still open is ended first
// (logged once). While a frame records its two deferred frees count against
// ENGINE_AFTER_RDP_PER_FRAME: call it in cleanup code.
void model_release(void);

// --- The pass ---

// Starts drawing with Tiny3D in this frame (draw code, after the Z clear: the
// start of on_draw), with the default options (MODEL_PASS_OPTS_DEFAULT,
// model_calc.h): the scene's fog and point lights bridged, no dithering or
// anti-aliasing, back faces culled. See model_pass_begin_ex(). Each further
// pass of a frame costs 0.35-0.56 ms of CPU, most of it the CPU path's texture
// uploads after it [console, T2]: one pass for a scene's opaque Tiny3D drawing.
bool model_pass_begin(const Camera *cam, const LightConfig *light);

// The same with options (NULL: the defaults). It sets
//   - the whole RDP mode: 1-cycle, Z read and write, perspective-correct,
//     bilinear, the SHADE combiner (vertex colour times light), the options'
//     dithering and anti-aliasing, and the fog blender when fog is on;
//   - the camera: cam's view and projection as they are, depth scaled to its
//     near and far planes (Tiny3D's pixels agree with the CPU path's to the
//     pixel and in depth). A second pass of the frame with the same camera
//     reuses the first's view-projection and frustum;
//   - the lights: light's ambient and sun, and (opts->point_lights) its point
//     lights through the calibrated falloff of model_calc.h; light == NULL is
//     an unlit pass: no light and a white ambient, the vertex colours as
//     authored (baked light). Tiny3D's colours stop at 255 per channel: a sun
//     whose colour times intensity passes 1 is clamped there (the CPU path
//     is not), and a point light's view-space position stops at +-8,191
//     units and its size at 4,096 (docs/MODELS.md, "The light bridge");
//   - the fog: on when opts->fog and the scene's fog (atmosphere_get_fog()) is
//     enabled, with its colour and range, so that a Tiny3D vertex and a
//     CPU-path vertex at the same depth get the same fog; off otherwise. Every
//     pass sets it again: no material or earlier pass leaks fog into it;
//   - Tiny3D's draw flags: shaded, Z, the options' cull mode;
//   - the scissor, to the whole screen (Tiny3D's viewport attach).
// opts NULL takes the defaults; a dither or anti-aliasing value outside its
// enum is taken as none, a cull value other than FRONT or NONE as BACK. The
// options and whether light was NULL are kept for the frame's model objects
// (model_object_draw). Pass the frame's scene_view_camera() (never NULL) and
// scene_view_light(). False (draw
// nothing, and do not call model_pass_end) when Tiny3D cannot start (a frame
// records and it never ran: model_start() in on_init), the heap is out, or
// the frame has begun MODEL_PASSES_PER_FRAME passes; each logged once. A pass
// the game left open (no model_pass_end()) is ended here, or at the next
// frame's first call of the module, with a log line once: what the CPU path
// drew after it in its frame may have used stale TMEM.
bool model_pass_begin_ex(const Camera *cam, const LightConfig *light, const ModelPassOpts *opts);

// Ends the pass: Tiny3D's triangle sync, then tmem_invalidate() (render/tmem.h):
// what Tiny3D loaded into TMEM is not what the TMEM owner believes is there,
// and without it the next CPU-path texture that looks resident would show
// Tiny3D's texels. The CPU path sets its own RDP mode per draw. Nothing
// happens without an open pass.
void model_pass_end(void);

// --- Per-frame matrices ---

// A matrix slot of the current frame (64 bytes, uncached, 16-byte aligned)
// for an object's model matrix: write it (model_matrix_srt(), model_matrix_st(),
// Tiny3D's builders), then hand it to model_draw() or Tiny3D (t3d_matrix_push(),
// t3d_matrix_set()) in this frame's pass. Valid until the frame has run on
// the RSP; the next frames get other slots, MODEL_RING_DEPTH frames later
// this one comes back. Update or draw code of the frame that draws it (or of
// the frame before). NULL when the frame has taken MODEL_FRAME_MATRICES
// slots, or when the ring cannot be allocated (the heap is out; each logged
// once): skip that object. A matrix that never changes needs no slot:
// model_matrix_alloc().
T3DMat4FP *model_frame_matrix(void);

// n consecutive slots of the current frame in one call (an instance loop's
// matrices: out[0] .. out[n - 1]); NULL, taking none, when fewer than n are
// left or n < 1 (logged once, as the slots used up)
T3DMat4FP *model_frame_matrices(int n);

// A model matrix from scale, Euler rotation (radians) and position in the
// engine's convention: the order of mat4_from_srt() (Y, then X, then Z), the
// one scene objects and the CPU path use, not Tiny3D's
// t3d_mat4fp_from_srt_euler() (Z, then Y, then X). Any code: it writes `out`
// and nothing of the frame. An object drawn with Tiny3D's own rotation
// builder costs 15 us of CPU, matrix and draw [console, T2]; this builder
// (mat4_from_srt(), then Tiny3D's conversion to fixed point) is not measured
// on the console
void model_matrix_srt(T3DMat4FP *out, const vec3_t *scale, const vec3_t *rot, const vec3_t *pos);

// Scale and position only, without sines and cosines: an object drawn with
// it costs 7.5 us of CPU, matrix and draw, against 15 with Tiny3D's rotation
// builder [console, T2: Bench = T3D builds its matrices this way]. Any code
void model_matrix_st(T3DMat4FP *out, const vec3_t *scale, const vec3_t *pos);

// A matrix of its own for an object that never moves (the cheapest object:
// 4.4 us a draw [console, T2]): 64 bytes of uncached heap, the identity until
// written. Any code. NULL when the heap is out. Free it with
// model_matrix_free(), which waits for the frames that may still read it
// (engine_call_after_rdp(): while a frame records one of the
// ENGINE_AFTER_RDP_PER_FRAME calls); NULL is ignored.
T3DMat4FP *model_matrix_alloc(void);
void       model_matrix_free(T3DMat4FP *matrix);

// --- Models ---

// A model loaded from a .t3dm file. Hold it by value (static storage or the
// scene's own memory); a game needs no Tiny3D header for it. A zeroed Model
// (or one whose load failed) is empty: it draws nothing and frees nothing.
// Start from MODEL_EMPTY or static storage: model_load() frees what the Model
// holds first, and a local or malloc'd Model left uninitialised hands it a
// garbage pointer to free later. Do not copy a loaded Model: both copies point
// at one ModelData, and freeing both frees it twice.
typedef struct ModelData ModelData;     // the module's: the file, its blocks, the part table
typedef struct {
    ModelData *data;                    // NULL: empty
    ModelBox   bounds;                  // the model's box, engine units around its origin (all 0 when empty)
    uint16_t   parts;                   // its parts: Tiny3D's objects, one per Blender object and
                                        //   material (the build's MODEL row: objects=)
    uint16_t   translucent_parts;       // of them, drawn by model_draw_translucent()
    uint16_t   materials;
    uint16_t   textures;                // texture files its materials load (shared ones too)
    uint32_t   triangles;               // in the file, every part
    uint32_t   vertices;                // the vertices its loads transform, every part
    uint32_t   file_bytes;
} Model;

// An empty Model, for one that is not in static storage:
//   Model m = MODEL_EMPTY;   or   *heap_model = MODEL_EMPTY;
#define MODEL_EMPTY ((Model){0})

// Loads `path` (rom:/models/<name>.t3dm) into m: the file, every texture its
// materials use (Tiny3D loads a texture at a material's first draw, which
// cannot happen while a frame records), and the draw recorded into blocks:
// one per material (its whole state) and one per part (its vertex loads and
// triangles). Update code only (on_init), after model_start(). What m held is
// freed first: m is a Model in static storage or set to MODEL_EMPTY, never an
// uninitialised one. False, leaving m empty, when the file is missing, is not
// a .t3dm of the version Tiny3D reads, names a texture the ROM does not hold,
// has more than MODEL_MAX_MATERIALS materials or a skeleton (Phase 5), when
// the module cannot start (Tiny3D, or the heap for the scene's ring), or when
// the heap has no room for the part table once the file is loaded (the file
// goes back at once); debug builds log each reason once, with the first file
// it refused. While a frame records it refuses before touching m (logged
// once): a model m holds stays loaded. Tiny3D's own loader asserts on a file
// it cannot allocate, and libdragon on a block it cannot allocate while
// recording: keep a heap margin of the file's size and more. Costs the file's
// size, the part table (20 bytes, 12 per part, 20 per material), the blocks
// (about 680 bytes each in the example's pane: one per part and one per
// material, so a model of many small parts takes more for its blocks than for
// its file) and the textures (shared with other models through Tiny3D's
// texture cache). The parts keep the file's order but for the opaque decals,
// which come after the other parts (a decal draws only on a surface drawn
// before it); a material whose picture depends on the shade alpha (the
// vertex alpha: its colour reads it, or its alpha does and it is blended or
// alpha-compared) is drawn without fog in a fogged pass, since Tiny3D writes
// the fog amount there (logged once; docs/MATERIALS.md).
bool model_load(Model *m, const char *path);

// Frees m once the frames that may still draw it have run: everything it
// holds goes to the RDP-deferred free in one engine_call_after_rdp() call
// (ENGINE_AFTER_RDP_PER_FRAME limits those per recorded frame: free many
// models in update or cleanup code). m is empty afterwards. An empty m is fine.
// Strings from model_part_name() point into the file: not used after this.
void model_free(Model *m);

// Draws m's opaque parts (every part without a translucent material) with
// `matrix`, in a pass: a model matrix the game keeps (model_matrix_alloc())
// or this frame's slot (model_frame_matrix()); NULL draws nothing. The RSP
// reads the matrix from RDRAM when it runs the draw: one of the game's own
// making lies in uncached memory, as those two do, or is written back from
// the data cache (data_cache_hit_writeback()) before the frame ends.
// Afterwards these are what the pass set, whatever m's materials did: the RDP
// mode with its combiner (rdpq's mode stack: pushed before, popped after),
// Tiny3D's draw flags and its vertex effect. Not restored, because the mode
// stack does not hold them: the prim, env and blend colours (a material sets
// them; a cut-out's alpha compare writes its threshold into the blend colour)
// and the fog colour (only the pass sets it), and the tiles. Tiny3D drawing of
// the game's own after a model sets the colours it reads. Draw code, in a
// pass; outside one it draws nothing (logged once). An empty m or a NULL
// matrix draws nothing and is not counted; a draw is counted in model_stats().
// Each call costs a matrix push and pop, a mode push and pop and the draw
// flags (its CPU cost on the console: docs/MODELS.md, section 19).
void model_draw(const Model *m, const T3DMat4FP *matrix);

// Draws m's translucent parts: blended, Z read without Z write, so what is
// drawn behind them later still shows. In a pass, after the frame's opaque
// geometry (the CPU path's too), nearest last: ordering translucent models
// against each other and against the CPU path's translucent objects is the
// game's (a scenery or an instance table orders its own: model_scenery.h,
// model_instances.h). Otherwise as model_draw()
void model_draw_translucent(const Model *m, const T3DMat4FP *matrix);

// The per-frame variant: a slot of this frame's ring, built from scale,
// rotation (model_matrix_srt()'s convention) and position, then
// model_draw(). Returns the slot for model_draw_translucent() of the same
// object, or NULL (nothing drawn) for an empty m or when the frame's slots
// are used up. In a pass: outside one it still takes and returns a slot, and
// model_draw() draws nothing (logged once)
const T3DMat4FP *model_draw_srt(const Model *m, const vec3_t *scale, const vec3_t *rot, const vec3_t *pos);

// One part (0 .. m->parts - 1), opaque or translucent, with its material,
// in a pass: a draw of its own (matrix push, mode push and pop). An index
// out of range draws nothing. Many parts of one model: model_draw_part_list()
void model_draw_part(const Model *m, int part, const T3DMat4FP *matrix);

// The parts listed, in the list's order, with one matrix and in one call:
// what a game's culling and levels of detail leave of a large model (a
// valley of sixty parts: skip the parts outside the view, pick each prop's
// level, draw the rest). A part's material is set only when it differs from
// the part drawn before it, so list the parts material by material
// (model_part_material()): a texture is then loaded once however many parts
// show it. Opaque and translucent parts alike: translucent ones last (a
// translucent material turns Z writes off until the call ends, so an opaque
// part listed after one is drawn without them). A part without a material
// draws with the material before it in the list. Against one
// model_draw_part() per part it saves each part's matrix push, mode push and
// pop, and every repeated material. Indices out of range are skipped; parts
// NULL or count < 1 draws nothing. In a pass; one draw in model_stats().
// docs/LARGE_SCENES.md builds a scene on it.
void model_draw_part_list(const Model *m, const uint16_t *parts, int count, const T3DMat4FP *matrix);

// The queries from here to model_material_find() read the loaded file: any
// code, nothing drawn, an empty m answers as out of range. Look names up in
// on_init and keep the indices (a name is found by comparing it with every
// part's or material's).

// A part's index by its name (the importer's: the Blender object's name,
// which the parts of its materials share), the first part of that name; -1
// if none. name is not NULL
int  model_part_find(const Model *m, const char *name);
// Its name ("" for an index out of range), a string in the file: valid until
// model_free()
const char *model_part_name(const Model *m, int part);
// Its box, engine units around the model's origin; false (out zeroed) for an
// index out of range. The world box of a drawn part: model_box_transform()
bool model_part_bounds(const Model *m, int part, ModelBox *out);
// Whether its material blends (drawn by model_draw_translucent()); false out
// of range
bool model_part_translucent(const Model *m, int part);
// Its material's index (0 .. m->materials - 1; -1 without one or out of
// range) and its triangle count (0 out of range)
int  model_part_material(const Model *m, int part);
int  model_part_triangles(const Model *m, int part);

// A material's index by its Blender name, -1 if none. name is not NULL
int  model_material_find(const Model *m, const char *name);

// Scrolls a material's texture (its first, Texture 0) at s and t texels per
// second on the engine's effect clock (material_fx_time(): scene_update()
// advances it, scene_init() zeroes it, material_fx_time_pause() holds it), as
// the CPU path's scrolling materials do and in the same direction (rates as
// MATERIAL_FX_RATE() rounds and clamps them). 0, 0 stops it. Any code; the
// next draw shows it. Tiny3D adds the scroll's offset to the coordinates as
// it loads the vertices, so it costs two small commands per run of that
// material's parts in a draw (two more at the draw's end) and no tile change.
// False (nothing changes; logged at every refusal) for an index out of
// range, a material without a texture, one with a vertex effect of its own
// (Fast64's texture generation), or a side that does not repeat (clamped, or
// not a power of two). The offset runs over one repeat of the texture: its
// size times 2^shift (Tiny3D's tile shift, libdragon's scale_log), twice that
// along a mirrored side (model_scroll_period()). A scrolled material's texture
// coordinates must stay within +-(1,024 - one repeat) texels: Tiny3D's sum
// saturates at +-1,024 texels.
bool model_set_scroll(Model *m, int material, float s_per_second, float t_per_second);

// --- Material classes from code (docs/MATERIALS.md) ---
//
// What Fast64 and Tiny3D's importer cannot say, a game sets per material after
// model_load(): an additive blend (the importer reads Fast64's "Add" render
// mode as opaque), cel shading (no Fast64 field), a colour of its own or a
// colour taken from the draw (a tint per object). The material's block is
// recorded again with the change; its parts move between model_draw() and
// model_draw_translucent() when the change makes them blend or stop blending.

// The blend (the RDP's blender in the material's second cycle)
typedef enum {
    MODEL_BLEND_KEEP,       // the file's
    MODEL_BLEND_OPAQUE,     // none: Z written, drawn by model_draw()
    MODEL_BLEND_ALPHA,      // the combiner's alpha over what is behind (Fast64's Transparent): Z read,
                            //   not written, drawn by model_draw_translucent()
    MODEL_BLEND_ADD,        // colour x alpha added to what is behind: glows, beams, sparks. As
                            //   MODEL_BLEND_ALPHA for Z and drawing. The RDP does not clamp the sum: a
                            //   channel that passes full brightness wraps to dark (libdragon's
                            //   RDPQ_BLENDER_ADDITIVE): keep colour x alpha + background under 1
} ModelBlend;

// The vertex effect Tiny3D's microcode applies as it loads the vertices
typedef enum {
    MODEL_VFX_KEEP,         // the file's (Fast64's Texture Gen: MODEL_VFX_SPHERICAL)
    MODEL_VFX_NONE,
    MODEL_VFX_SPHERICAL,    // environment mapping: Texture 0's coordinates from the view-space normal
    MODEL_VFX_CEL_COLOR,    // cel shading: Texture 0's S from the lit colour's brightest channel (0..255
                            //   times 128, in 1/32 texels): an 8-texel ramp with Shift S 7 and Clamp S
                            //   makes the light's bands
    MODEL_VFX_CEL_ALPHA,    // S from the lit alpha: the module's lights carry full alpha, so this is the
                            //   vertex alpha (a ramp chosen by painted alpha)
} ModelVertexFx;

// Where the material's prim or env colour comes from
typedef enum {
    MODEL_COLOR_KEEP,       // the file's: set by the material when Fast64's Set Prim / Env Color is on
    MODEL_COLOR_SET,        // the colour given here, set by the material
    MODEL_COLOR_DRAW,       // not set by the material: the colour the draw finds, a tint per object
                            //   (rdpq_set_prim_color() / rdpq_set_env_color() in the pass, before the
                            //   draw; Fast64's Set Prim / Env Color off says the same). With none set it
                            //   is whatever the register got last in command order: an earlier material
                            //   of the same draw that sets its own, an outline (the prim colour), a
                            //   CPU-path or HUD draw, the frame before. Within one draw a material drawn
                            //   before the tinted part replaces the game's colour: draw a tinted part on
                            //   its own (model_draw_part()) or keep the model's other materials off it
} ModelColorSource;

typedef struct {
    uint8_t blend;          // ModelBlend
    uint8_t vertex_fx;      // ModelVertexFx
    uint8_t prim_source;    // ModelColorSource
    uint8_t env_source;     // ModelColorSource
    color_t prim, env;      // with MODEL_COLOR_SET
} ModelMaterialOpts;

// Every field "keep the file's", then the fields named (a later one wins):
//   model_set_material(&m, model_material_find(&m, "glow"), &MODEL_MATERIAL_OPTS(.blend = MODEL_BLEND_ADD));
#define MODEL_MATERIAL_OPTS_DEFAULT_FIELDS \
    .blend = MODEL_BLEND_KEEP, .vertex_fx = MODEL_VFX_KEEP, .prim_source = MODEL_COLOR_KEEP, \
    .env_source = MODEL_COLOR_KEEP, .prim = {0xFF, 0xFF, 0xFF, 0xFF}, .env = {0xFF, 0xFF, 0xFF, 0xFF}
#define MODEL_MATERIAL_OPTS(...) ((ModelMaterialOpts){MODEL_MATERIAL_OPTS_DEFAULT_FIELDS, __VA_ARGS__})

// Changes material `material` of m as opts says (NULL: every field kept, the
// block recorded again all the same) and records its block again (the old one
// is freed after the frames that may still run it). Load-time code (on_init,
// after model_load()), not per frame: every call records a block (a few
// hundred bytes of heap, as at load; libdragon's rspq_block_begin() asserts
// when the heap is out) and queues a deferred free (engine_call_after_rdp(),
// at most ENGINE_AFTER_RDP_PER_FRAME a frame). A model loaded again starts
// from its file. Parts keep their place in the model's order (an opaque decal
// made translucent, or a Transparent Decal made opaque, is not moved). Set a
// model's materials before building a scenery or an instance table from it:
// a table built earlier keeps the opaque and translucent parts it found and
// must be rebuilt when a call moves a part between them (debug builds log
// such a table once at its selection). A scene object whose parts become
// translucent needs SCENE_OBJ_TRANSLUCENT from the game. False (nothing
// changes; debug builds log why, once per reason) while a frame records, for
// an index out of range, a value outside its enum, a vertex effect on a
// material that scrolls (model_set_scroll(); stop the scroll first) or a
// spherical or cel effect on a material without a texture.
bool model_set_material(Model *m, int material, const ModelMaterialOpts *opts);

// Draws part `part` of m (MODEL_ALL_PARTS: every opaque part) again as an
// outline (Tiny3D's vertex effect OUTLINE): every vertex pushed outwards on
// the screen along its normal by `size` (1..64, Tiny3D's units: docs/MATERIALS.md
// gives the width in pixels), back faces only, in one flat colour, so that a
// rim shows around the part drawn with the same matrix (before or after it).
// In a pass; fogged with it. Costs the part's vertices and triangles once
// more on the RSP, and on the RDP its back faces over the part's whole
// silhouette (rejected by the Z test inside it) plus the rim's fill; normals
// split at hard edges open gaps there (smooth the normals of an outlined mesh
// in Blender). A size below 1 or a part out of range draws nothing, a size
// above 64 draws at 64 (debug builds log each once). The prim colour is left
// set to `color`. Otherwise as model_draw()
#define MODEL_ALL_PARTS (-1)
void model_draw_outline(const Model *m, int part, const T3DMat4FP *matrix, color_t color, int size);

// --- Scene objects that draw a model ---
//
// A SceneObject draws a model when its on_draw is model_object_draw and its
// data the Model (static storage); its position, rotation and scale place
// it (the engine's convention). Inside SCENE_OBJECT(...):
//   scene_add_object(scene, &SCENE_OBJECT(.position = p, MODEL_OBJECT(&lamp)));
// How it is drawn:
//   - model_draw_objects(scene) in the scene's own pass (on_draw) draws the
//     opaque parts of every visible model object (SceneObject.visible: no
//     frustum test: an instance table culls, model_instances.h) at once, one
//     ring slot each: the way for a few objects;
//   - the engine then calls each object's on_draw (after on_draw, among the
//     CPU path's objects; one flagged SCENE_OBJ_TRANSLUCENT after every opaque
//     object, back to front): it draws what the batch did not, in a pass of
//     its own: the translucent parts of a batched object, the whole model of
//     an object no batch drew. A pass costs what RENDER_PATHS.md section 3
//     says and counts against MODEL_PASSES_PER_FRAME: flag the objects with
//     translucent parts and keep them few (many copies: model_instances.h). That pass
//     takes the options of the frame's last pass begun before it, and is
//     unlit when that pass was (light NULL), so the translucent parts of an
//     unlit, unfogged or dithered scene look like its pass; in a frame that
//     has begun no pass, the defaults and the scene's light.
// Its shadow (Phase 4 T5b, model_shadow.h, docs/MODELS.md section 15): the
// object's SceneObject.mesh is its shadow proxy, a low-polygon runtime mesh
// of the model's shape (or model_shadow_box()). The engine never draws it
// (on_draw draws the model); with SCENE_OBJ_CASTS_SHADOW the scene's shadow
// pass casts it (scene_draw_shadows(), shadow_ground_draw_scene()):
//   SCENE_OBJECT(.position = p, .flags = SCENE_OBJ_CASTS_SHADOW, .mesh = &lamp_proxy, MODEL_OBJECT(&lamp))
// Two consequences: a proxy with a translucent material moves the object into
// the translucent order (scene_object_translucent() reads the mesh): give
// proxies opaque materials; and an on_draw of the game's that draws
// obj->mesh (a selection highlight) would draw the proxy, not the model.
#define MODEL_OBJECT(model)  .on_draw = model_object_draw, .data = (void *)(model)

// The on_draw callback (scene.h's signature): the engine calls it; a game
// calls it only from a custom draw of its own objects. It uses the pass a
// caller left open, else opens one of its own as above
void model_object_draw(SceneObject *obj, const Camera *cam, const LightConfig *light);

// In a pass (outside one: 0, logged once): draws the opaque parts of the
// scene's visible model objects (SceneObject.visible, a loaded model with
// opaque parts); returns how many objects it drew. All or nothing: it takes
// one slot per object in one call, and when fewer are left of the frame's
// MODEL_FRAME_MATRICES (the ring slots the frame's other draws took count) it
// draws none (returns 0; logged once). The engine's call of each object then
// tries a pass of its own per object (a pass and a slot each), so few if any
// are drawn: keep MODEL_FRAME_MATRICES above the frame's moving objects plus
// its model objects.
int  model_draw_objects(const Scene *scene);

// --- State, for overlays and logs ---

typedef struct {
    bool     running;          // Tiny3D has started (it stays up)
    uint32_t heap_bytes;       // the scene's ring and camera matrices (0 after model_release)
    // In update code the frame's draw has not run yet: the current frame's
    // counts hold only what the update took (usually 0); read the _last fields
    uint16_t matrices;         // slots the current frame has taken
    uint16_t matrices_last;    // ... the frame before
    uint16_t matrices_peak;    // the most one frame has taken since model_start() allocated the ring
    uint16_t passes;           // passes the current frame has begun
    uint16_t passes_last;      // ... the frame before
    uint32_t refused;          // refusals since boot: model_frame_matrix*() NULLs, model_pass_begin*()
                               //   falses, draws outside a pass, a start or load while a frame
                               //   records, the ring's heap (model_load()'s file reasons are not)
    uint32_t unended;          // passes the game left open (ended by the module) since boot
    // What model_draw*() submitted to Tiny3D (triangles before culling, vertices
    // transformed; geometry a game draws with Tiny3D's own calls is not seen)
    uint32_t triangles, vertices, draws;              // the current frame so far
    uint32_t triangles_last, vertices_last, draws_last;   // the frame before
} ModelStats;

// Any code, any time (before model_start() too: running false, no heap)
void model_stats(ModelStats *out);

#endif
