#ifndef MODEL_CALC_H
#define MODEL_CALC_H

// The Tiny3D module's pure arithmetic (Phase 4 T4; docs/MODELS.md): the pass
// options and their defaults, boxes, the point-light bridge's falloff, the
// texture scroll's offsets and a model file's header. No rendering calls and
// no Tiny3D header: host-tested in tests/host/test_model_calc.c. Header-only
// (static inline), so the module's archive and the host tests share it
// without a source file of its own; model.h includes it.

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "../render/material_fx.h"      // the effect clock's and the scroll rates' units
#include "model_hot.h"                  // MODEL_HOT, for the module's files that include this through model.h

// --- The pass's options (model_pass_begin_ex) ---

// The RDP's dithering of the pass's colours (libdragon's rdpq_dither_t: the
// RGB and the alpha pattern alike). The CPU path draws without dithering.
typedef enum {
    MODEL_DITHER_NONE,      // DITHER_NONE_NONE: the CPU path's, banding on smooth gradients
    MODEL_DITHER_SQUARE,    // DITHER_SQUARE_SQUARE: Tiny3D's own (t3d_frame_start); the VI's de-dither
                            //   filter (VI Filter = AA+Dedither, docs/DISPLAY.md) removes this pattern
    MODEL_DITHER_BAYER,     // DITHER_BAYER_BAYER: an ordered pattern the de-dither filter does not know
    MODEL_DITHER_NOISE,     // DITHER_NOISE_NOISE: random per pixel and frame
} ModelDither;

// RDP anti-aliasing of the pass's edges (rdpq_antialias_t). Costs RDP time:
// +50 % on the benchmark's pillars [console, T2]
typedef enum {
    MODEL_AA_NONE,          // AA_NONE: the CPU path's
    MODEL_AA_STANDARD,      // AA_STANDARD: Tiny3D's own (t3d_frame_start)
    MODEL_AA_REDUCED,       // AA_REDUCED: cheaper, for opaque geometry
} ModelAntialias;

// Which faces Tiny3D skips. A model's materials set their own (Fast64's Cull
// Back / Cull Front); this is for geometry a game draws with Tiny3D's calls
typedef enum {
    MODEL_CULL_BACK,        // back faces (counter-clockwise from outside is front, as on the CPU path)
    MODEL_CULL_FRONT,
    MODEL_CULL_NONE,
} ModelCull;

typedef struct {
    bool    fog;            // the scene's fog (atmosphere_get_fog()) when it is on; false: never fogged
    bool    point_lights;   // the light's point lights (LightConfig.point_lights) beside its sun; each
                            //   one lengthens the RSP's time per vertex (RENDER_PATHS.md, section 3)
    uint8_t dither;         // ModelDither
    uint8_t antialias;      // ModelAntialias
    uint8_t cull;           // ModelCull
} ModelPassOpts;

// The defaults, then the fields named after them (a later one wins):
//   model_pass_begin_ex(cam, NULL, &MODEL_PASS_OPTS(.dither = MODEL_DITHER_SQUARE));
// model_pass_begin(cam, light) is model_pass_begin_ex(cam, light, NULL): these.
#define MODEL_PASS_OPTS_DEFAULT_FIELDS \
    .fog = true, .point_lights = true, .dither = MODEL_DITHER_NONE, .antialias = MODEL_AA_NONE, \
    .cull = MODEL_CULL_BACK
#define MODEL_PASS_OPTS(...)     ((ModelPassOpts){MODEL_PASS_OPTS_DEFAULT_FIELDS, __VA_ARGS__})
#define MODEL_PASS_OPTS_DEFAULT  MODEL_PASS_OPTS()

// --- Boxes ---

// An axis-aligned box in engine units
typedef struct {
    float min[3], max[3];
} ModelBox;

// A box from Tiny3D's 16-bit corners (a model's or a part's, in the file)
static inline ModelBox model_box_from_s16(const int16_t min[3], const int16_t max[3]) {
    ModelBox b;
    for (int i = 0; i < 3; i++) {
        b.min[i] = (float)min[i];
        b.max[i] = (float)max[i];
    }
    return b;
}

static inline void model_box_center(const ModelBox *b, float out[3]) {
    for (int i = 0; i < 3; i++) out[i] = 0.5f * (b->min[i] + b->max[i]);
}

// Half the box's diagonal: the radius of the sphere around model_box_center()
// that holds the box (no square root: the caller takes it when it needs one)
static inline float model_box_radius2(const ModelBox *b) {
    float r2 = 0.0f;
    for (int i = 0; i < 3; i++) {
        const float h = 0.5f * (b->max[i] - b->min[i]);
        r2 += h * h;
    }
    return r2;
}

// The box that holds `local` after the affine matrix m (column-major,
// m[col][row], the engine's mat4_t and Tiny3D's T3DMat4: rotation, scale and
// translation; the last row is ignored): the world box of a part for
// culling. Exact for scale and translation, the smallest axis-aligned box
// around the turned box otherwise.
static inline ModelBox model_box_transform(const ModelBox *local, const float m[4][4]) {
    float c[3], e[3];
    for (int i = 0; i < 3; i++) {
        c[i] = 0.5f * (local->min[i] + local->max[i]);
        e[i] = 0.5f * (local->max[i] - local->min[i]);
    }
    ModelBox out;
    for (int r = 0; r < 3; r++) {
        float wc = m[3][r], we = 0.0f;
        for (int k = 0; k < 3; k++) {
            wc += m[k][r] * c[k];
            we += (m[k][r] < 0.0f ? -m[k][r] : m[k][r]) * e[k];
        }
        out.min[r] = wc - we;
        out.max[r] = wc + we;
    }
    return out;
}

// --- The point-light bridge ---
//
// The CPU path lights a vertex at distance d from a point light of radius r
// and intensity I with I * (1 - (d/r)^2)^2, nothing beyond r (lighting.c).
// Tiny3D's microcode (rsp_tiny3d.rspl, pointLight) lights it with
// min(1, (s / (2d))^2) for the `size` s that t3d_light_set_point() takes, in
// world units: full light within s/2, the inverse square beyond, never 0.
// MODEL_POINT_SIZE_PER_RADIUS is the s/r that brings the second curve
// nearest the first (least squares over 0..1.5 r, each distance weighted by
// the ring of floor at it, 0.64-0.66 equally good): Tiny3D gives full light
// to 0.33 r (the CPU path 0.80 there), the curves cross at 0.38 r (0.73) and
// 0.75 r (0.19), Tiny3D is the darker between (0.36 against 0.50 at 0.54 r)
// and leaves a tail beyond r (11 % at r, 5 % at 1.5 r). docs/MODELS.md,
// "The light bridge", has both curves. A game that wants Tiny3D's lights
// wider or tighter sets it with -D (a clean build; docs/CONFIG.md).
#ifndef MODEL_POINT_SIZE_PER_RADIUS
#define MODEL_POINT_SIZE_PER_RADIUS 0.65f
#endif

// The size for t3d_light_set_point(): intensity above 1 widens the light
// (Tiny3D's colour cannot exceed 255 per channel, so the brightness it adds
// goes into the tail: (s/2d)^2 scales with s^2 = I)
static inline float model_point_size(float radius, float intensity) {
    if (!(radius > 0.0f)) return 0.0f;
    float s = radius * MODEL_POINT_SIZE_PER_RADIUS;
    if (intensity > 1.0f) {
        // sqrt(I) for 1 < I <= 4 by two Newton steps from (1 + I) / 2: no
        // libm call (the module links no function a game would not)
        float x = 0.5f * (1.0f + intensity);
        x = 0.5f * (x + intensity / x);
        x = 0.5f * (x + intensity / x);
        s *= x;
    }
    return s;
}

// What a point light's colour is multiplied by (0..1): intensity up to 1
// dims the colour, above 1 it widens the light instead (model_point_size)
static inline float model_point_color_scale(float intensity) {
    return intensity > 1.0f ? 1.0f : (intensity > 0.0f ? intensity : 0.0f);
}

// --- Texture scroll (model_set_scroll) ---
//
// Tiny3D adds a per-draw offset to every vertex's texture coordinates when
// it loads the vertices (its vertex effect T3D_VERTEX_FX_UV_OFFSET, 1/32
// texel units, saturating at 16 bits), so a scrolled material needs no tile
// command and its recorded blocks stay as they are. The offset is the
// CPU path's scroll position (material_fx_phase(): rate times the engine's
// effect clock) kept within one repeat of the texture, negated: Tiny3D
// samples texel s + offset where the RDP's tile origin samples s - origin,
// so the same rate moves a texture the same way on both paths.

// A side's repeat in 1/32 texel units: size texels (a power of two, as
// wrapping needs) times 2^scale_log (Tiny3D's tile shift: libdragon's
// scale_log, -5..10, negative shrinks the texture on the surface).
// 0 when it cannot scroll: not a power of two, or a repeat of more than 1,024
// texels or less than 1/32 of one
#define MODEL_SCROLL_PERIOD_MAX 32768u          // 1,024 texels
static inline uint32_t model_scroll_period(int size, int scale_log) {
    if (size <= 0 || (size & (size - 1)) || scale_log < -15 || scale_log > 15) return 0;
    uint64_t p = (uint64_t)size * 32u;
    p = scale_log >= 0 ? p << scale_log : p >> -scale_log;
    return (p == 0 || p > MODEL_SCROLL_PERIOD_MAX) ? 0 : (uint32_t)p;
}

// The rate's units: MATERIAL_FX_RATE_ONE (16) per texel per second, the
// clock's MATERIAL_FX_TIME_ONE (2^32) per second; the offset's 32 per texel
#define MODEL_SCROLL_RATE_SHIFT 4
#define MODEL_SCROLL_SHIFT (MATERIAL_FX_TIME_SHIFT + MODEL_SCROLL_RATE_SHIFT - 5)
_Static_assert(MATERIAL_FX_RATE_ONE == 1 << MODEL_SCROLL_RATE_SHIFT, "rates are 16 per texel per second");

// The offset (1/32 texels, -period32 < offset <= 0) of a side scrolled at
// `rate` (MATERIAL_FX_RATE units) at clock time `time` (material_fx_time()),
// with the repeat `period32` (model_scroll_period()). Exact however long the
// clock runs: the product's wrap at 2^64 is a multiple of every period
static inline int32_t model_scroll_offset(int16_t rate, uint64_t time, uint32_t period32) {
    if (rate == 0 || period32 == 0 || (period32 & (period32 - 1)) || period32 > MODEL_SCROLL_PERIOD_MAX) return 0;
    const uint64_t p = (uint64_t)(int64_t)rate * time;
    return -(int32_t)((uint32_t)(p >> MODEL_SCROLL_SHIFT) & (period32 - 1u));
}

// --- Materials (docs/MATERIALS.md) ---
//
// What a material's colour combiner reads, from the combiner as Tiny3D's
// importer stores it (rdpq_combiner_t: bit 63 set for two cycles; both
// cycles' fields, the second a copy of the first in a 1-cycle material). The
// fields are the RDP's SET_COMBINE_MODE: per cycle the colour's multiplier
// (5 bits) and the alpha's four inputs (3 bits each)
#define MODEL_CC_2PASS          (1ull << 63)
#define MODEL_CC_ALPHA_SHADE    4u      // an alpha input: the shade alpha
#define MODEL_CC_ALPHA_COMBINED 0u      // alpha sub_a, sub_b, add: the first cycle's alpha (mul: the LOD fraction)
#define MODEL_CC_SHADE_ALPHA    11u     // the colour multiplier: the shade alpha
#define MODEL_CC_COMBINED_ALPHA 7u      // the colour multiplier: the first cycle's alpha
// The colour multiplier's place in the first cycle and in the second
#define MODEL_CC_RGB_MUL0 47
#define MODEL_CC_RGB_MUL1 32

static inline unsigned model_cc_field(uint64_t cc, int at, unsigned mask) { return (unsigned)(cc >> at) & mask; }

// A cycle's alpha (0 the first, 1 the second) reads `input` in sub_a, sub_b
// or add, or (with_mul) in mul
static inline bool model_cc_alpha_reads(uint64_t cc, int cycle, unsigned input, bool with_mul) {
    static const uint8_t at[2][4] = {{44, 12, 9, 41}, {21, 3, 0, 18}};     // sub_a, sub_b, add, mul
    for (int k = 0; k < (with_mul ? 4 : 3); k++)
        if (model_cc_field(cc, at[cycle][k], 7u) == input) return true;
    return false;
}

// Whether what the material draws depends on the shade alpha: a colour
// multiplier SHADE_ALPHA, or an alpha input SHADE where the alpha is used
// (alpha_used: the material is blended or alpha-compared; in two cycles also
// the first cycle's alpha when the second reads it, as COMBINED_ALPHA or as an
// alpha input). In a fogged pass Tiny3D writes the fog amount into the shade
// alpha instead of the vertex alpha, so the module draws such a material
// without fog there (two textures blended by vertex alpha, a translucency by
// vertex alpha; model_load()). An opaque surface whose alpha nobody reads
// (Fast64's MODULATERGBA without a compare) keeps its fog
static inline bool model_combiner_reads_shade_alpha(uint64_t cc, bool alpha_used) {
    const int last = (cc & MODEL_CC_2PASS) ? 1 : 0;      // a 1-cycle combiner: the two copies are one
    if (model_cc_field(cc, MODEL_CC_RGB_MUL1, 31u) == MODEL_CC_SHADE_ALPHA) return true;
    if (alpha_used && model_cc_alpha_reads(cc, last, MODEL_CC_ALPHA_SHADE, true)) return true;
    if (!last) return false;
    if (model_cc_field(cc, MODEL_CC_RGB_MUL0, 31u) == MODEL_CC_SHADE_ALPHA) return true;
    const bool first_alpha_used = model_cc_field(cc, MODEL_CC_RGB_MUL1, 31u) == MODEL_CC_COMBINED_ALPHA ||
                                  (alpha_used && model_cc_alpha_reads(cc, 1, MODEL_CC_ALPHA_COMBINED, false));
    return first_alpha_used && model_cc_alpha_reads(cc, 0, MODEL_CC_ALPHA_SHADE, true);
}

// --- A model file's header (.t3dm) ---

typedef enum {
    MODEL_FILE_OK,
    MODEL_FILE_SHORT,       // fewer than 4 bytes
    MODEL_FILE_NOT_T3DM,    // no "T3M" magic (another kind of file, or a compressed asset: libdragon's
                            //   asset compression is not supported for models)
    MODEL_FILE_VERSION,     // a .t3dm of another version than `version` (a stale build of the file)
} ModelFileCheck;

// The first `n` bytes of a file against Tiny3D's header: "T3M" and the version byte
static inline ModelFileCheck model_file_check(const uint8_t *head, int n, uint8_t version) {
    if (n < 4) return MODEL_FILE_SHORT;
    if (memcmp(head, "T3M", 3) != 0) return MODEL_FILE_NOT_T3DM;
    return head[3] == version ? MODEL_FILE_OK : MODEL_FILE_VERSION;
}

#endif
