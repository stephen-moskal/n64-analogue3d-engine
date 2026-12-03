#ifndef LIGHTING_H
#define LIGHTING_H

#include <libdragon.h>
#include <stdbool.h>
#include <math.h>
#include "../math/vec3.h"
#include "camera.h"

// --- Point Lights ---

#define MAX_POINT_LIGHTS 4

typedef struct {
    vec3_t position;        // World-space position
    float  color[3];        // RGB color [0.0, 1.0]
    float  intensity;       // Brightness multiplier [0.0, 2.0]
    float  radius;          // Falloff distance (world units)
    bool   active;          // Whether this light contributes
} PointLight;

// A light that shines (audit finding F21): white, intensity 1, active, with
// POINT_LIGHT_DEFAULT_RADIUS. A zero-initialised PointLight is off, black and
// has no reach. Name the position and anything else after the defaults:
//   L->point_lights[0] = POINT_LIGHT(.position = {0, 60, 0}, .color = {1.0f, 0.6f, 0.3f});
//   L->point_light_count = 1;                  // a light past the count is not considered
// The radius is in world units: 400 suits a world the size of the engine's
// floor (1,000 across); scale it with yours. Overriding a default (.color
// above) warns under -Wextra (-Woverride-init; not on in this build).
#define POINT_LIGHT_DEFAULT_RADIUS 400.0f
#define POINT_LIGHT_DEFAULT_FIELDS \
    .color = {1.0f, 1.0f, 1.0f}, .intensity = 1.0f, .radius = POINT_LIGHT_DEFAULT_RADIUS, .active = true
#define POINT_LIGHT(...)     ((PointLight){POINT_LIGHT_DEFAULT_FIELDS, __VA_ARGS__})
#define POINT_LIGHT_DEFAULT  POINT_LIGHT()

// --- Shadow Configuration ---

typedef enum {
    SHADOW_OFF,
    SHADOW_BLOB,
    SHADOW_PROJECTED,
} ShadowMode;

// How a shadow meets the surface under it (Phase 3 S8, docs/RENDERING.md,
// "Shadows: offset or decal")
typedef enum {
    SHADOW_DEPTH_OFFSET,    // lifted `offset` above floor_y, standard Z test: shows over whatever is
                            // below it, the floor or nothing (the default, and the only way before S8)
    SHADOW_DEPTH_DECAL,     // in the plane floor_y, the RDP's decal Z mode: shows only where a surface
                            // in that plane, whose depth carries `depth_bias`, was drawn before it
} ShadowDepthMode;

// The OFFSET mode's lift (lighting_init()); the DECAL mode's values are set
// by floor_shadow_decal() (floor.h): no lift, the floor's FLOOR_Z_BIAS
#define SHADOW_OFFSET_DEFAULT     0.01f     // ShadowConfig.offset: world units above floor_y
#define SHADOW_DEPTH_BIAS_DEFAULT 0.0f      // ShadowConfig.depth_bias
// ShadowConfig.blob_radius after lighting_init() (world units; floor_y is the
// floor's plane, FLOOR_Y in floor.h). How a blob scales with its caster:
// SHADOW_BLOB_REFERENCE_BOUND in shadow.h. -D in CFLAGS (lighting.c reads it)
#ifndef SHADOW_BLOB_RADIUS_DEFAULT
#define SHADOW_BLOB_RADIUS_DEFAULT 80.0f
#endif

// ShadowConfig.darkness's range. The frame's copy of the lighting is clamped
// to it (scene_draw(), scene.h): past 1.125 the grey below would go negative
// before its 8-bit cast, and the shadow code is pinned, so it does not check
#define SHADOW_DARKNESS_MIN 0.0f
#define SHADOW_DARKNESS_MAX 1.0f

typedef struct {
    // The two modes are bytes in one word: the LightConfig the frame is drawn
    // with is a pinned copy with no room to spare (see the size assert below)
    uint8_t    mode;        // ShadowMode
    uint8_t    depth_mode;  // ShadowDepthMode (Phase 3 S8): the Z mode, standard (OFFSET) or decal (DECAL)
    float      darkness;    // an opaque grey, not a darkening (shadow.c, shadow_color_from_darkness): RGB
                            // 5 + 40 * (1 - darkness) each, blue 4 more: 45, 45, 49 at 0 (the lightest),
                            // 5, 5, 9 at 1 (the darkest); SHADOW_DARKNESS_MIN..MAX
    float      floor_y;     // Y-plane for projection
    float      blob_radius; // Blob shadow size (world units)
    // Phase 3 S8. The shadow code applies offset and depth_bias as they are
    // set and takes only the Z mode from depth_mode: set all three together
    // (lighting_init() for OFFSET, floor_shadow_decal() for DECAL); a decal
    // with a lift fails the decal test (debug builds say so)
    float      offset;      // the shadow plane's lift above floor_y (OFFSET: SHADOW_OFFSET_DEFAULT; DECAL: 0)
    float      depth_bias;  // added to the shadow's depth (OFFSET: 0; DECAL: the surface's own bias,
                            // FLOOR_Z_BIAS for floor.c's floor)
} ShadowConfig;

// --- Light Configuration ---

typedef struct {
    // Directional light (sun)
    float direction[3];         // Normalized, toward light source
    float sun_color[3];         // RGB color [0.0, 1.0]
    float sun_intensity;        // Brightness multiplier [0.0, 2.0]

    // Ambient
    float ambient[3];           // RGB ambient color [0.0, 1.0]

    // Specular
    float specular_intensity;   // Specular highlight strength [0.0, 1.0]
    uint8_t shininess;          // Specular exponent, a power of two (4, 8, 16, 32, 64; lighting_spec_squarings)

    // Point lights (the count shares shininess's word). The first
    // point_light_count entries are considered, at most MAX_POINT_LIGHTS (the
    // frame's copy is clamped to it, scene.h)
    uint8_t    point_light_count;
    PointLight point_lights[MAX_POINT_LIGHTS];

    // Shadow
    ShadowConfig shadow;
} LightConfig;
// scene_draw() copies the frame's LightConfig to a pinned D-cache colour, just
// below the mesh geometry window (engine/hot_data.ld, the rodata group:
// triangle formats, fog, this copy, the camera's): 216 bytes is what fits
// there. A new field needs a byte freed here or the layout redone
// (tools/hot_data.py fails the build's check otherwise; docs/HARDWARE.md)
_Static_assert(sizeof(LightConfig) == 216, "LightConfig is copied to a pinned colour with no room to spare");

// Initialize with defaults (matches original visual output)
void lighting_init(LightConfig *config);

// Calculate lit color for a surface.
// world_pos: world-space position of surface (for point lights).
//            Pass NULL to skip point light contribution.
color_t lighting_calculate(const LightConfig *config, float normal[3],
                           float view_dir[3], const float *world_pos);

// --- Per-vertex lighting (Gouraud shading, Phase 3 S5) ---
// The terms of lighting_calculate() (ambient, sun diffuse, Blinn-Phong
// specular, point-light diffuse) at each vertex of a smooth material, in a
// "lighting space" chosen once per draw. When the model's 3x3 part is a
// rotation times a uniform scale (mat4_from_srt with equal scales), that is
// object space: the light directions and positions are taken into it once,
// and a vertex's own unit normal and position go in untransformed, so a
// vertex costs a dot product per term and, without point lights, no square
// root or division. Otherwise (non-uniform scale, shear, a mirror) it is
// world space, and each normal must be transformed and normalised and each
// position transformed first, as the flat path does. Results equal
// lighting_calculate()'s before its clamp and 8-bit rounding (host-tested:
// tests/host/test_lighting.c).

// One draw's per-vertex lighting. The caller fills the inputs, which are the
// draw's own data (mesh_draw keeps its normal matrix, view direction and
// bounding sphere here rather than beside it); lighting_vertex_setup() the
// rest. It lives in mesh_draw's stack frame, so it is kept small: colours and
// intensities are read from cfg.
enum { LIGHT_SPACE_NONE, LIGHT_SPACE_OBJECT, LIGHT_SPACE_WORLD };
typedef struct {
    // Inputs
    const LightConfig *cfg;
    const mat4_t *model;                    // the model matrix
    float   cof[3][3];                      // its normal matrix (mesh_normal_matrix())
    float   view_dir[3];                    // the camera's view direction (Camera.view_dir)
    vec3_t  center;                         // the object's world bounding sphere
    float   radius;
    uint8_t space;                          // LIGHT_SPACE_NONE until lighting_vertex_setup()
    // Set up. World space: transform each vertex (model, cof) first
    uint8_t point_count;
    uint8_t point_index[MAX_POINT_LIGHTS];  // which cfg->point_lights entry
    uint8_t spec_squarings;                 // lighting_spec_squarings(cfg->shininess)
    float   sun[3];                         // toward the sun, lighting space
    float   half[3];                        // Blinn-Phong half vector, lighting space (0: none)
    float   point_pos[MAX_POINT_LIGHTS][3]; // the point lights that reach the object, lighting space
    float   point_inv_r2[MAX_POINT_LIGHTS]; // 1 / radius^2, in lighting-space units
} LightVertex;

// Picks the lighting space (sets lv->space) and takes the light directions
// and the point lights that reach the object into it. A point light whose
// sphere misses the bounding sphere is left out: it adds exactly 0 to any
// point inside it, in lighting_calculate() too. allow_object false: world
// space whatever the matrix (the two measured against each other,
// mesh_debug_set_world_light()).
void lighting_vertex_setup(LightVertex *lv, bool allow_object);

// How often lighting_vertex() squares n.h for the specular term: the
// exponent is 2^k, the largest power of two not above the shininess, so a
// power of two is exact (fast_pow_int()'s product) and any other value is
// rounded down (12 is lit as 8; below 2 the term is n.h itself, where
// lighting_calculate() raises to 0 and gives 1). lighting_vertex_setup()
// asserts a power of two in debug builds.
static inline int lighting_spec_squarings(int shininess) {
    int k = 0;
    while (shininess > 1) { shininess >>= 1; k++; }
    return k;
}

// The light at one vertex, unclamped: n a unit normal and p a position, both
// in the lighting space (p is read only when point lights reach)
static inline __attribute__((always_inline)) void lighting_vertex(const LightVertex *lv,
                                                                  const float n[3], const float p[3],
                                                                  float rgb[3]) {
    const LightConfig *cfg = lv->cfg;
    float r = cfg->ambient[0], g = cfg->ambient[1], b = cfg->ambient[2];
    float d = n[0] * lv->sun[0] + n[1] * lv->sun[1] + n[2] * lv->sun[2];
    if (d > 0.0f) {
        d *= cfg->sun_intensity;
        r += cfg->sun_color[0] * d; g += cfg->sun_color[1] * d; b += cfg->sun_color[2] * d;
    }
    float h = n[0] * lv->half[0] + n[1] * lv->half[1] + n[2] * lv->half[2];
    if (h > 0.0f) {
        // h^shininess by squaring (lighting_spec_squarings())
        for (int k = lv->spec_squarings; k > 0; k--) h *= h;
        float s = cfg->specular_intensity * h;
        r += s; g += s; b += s;
    }
    for (int i = 0; i < lv->point_count; i++) {
        float lx = lv->point_pos[i][0] - p[0];
        float ly = lv->point_pos[i][1] - p[1];
        float lz = lv->point_pos[i][2] - p[2];
        float d2 = lx * lx + ly * ly + lz * lz;
        float a = 1.0f - d2 * lv->point_inv_r2[i];       // 1 - (d/r)^2: > 0 inside the radius
        if (a <= 0.0f) continue;
        float nl = n[0] * lx + n[1] * ly + n[2] * lz;
        if (nl <= 0.0f) continue;                        // also d = 0
        const PointLight *pl = &cfg->point_lights[lv->point_index[i]];
        float f = a * a * pl->intensity * nl / sqrtf(d2);   // (1 - (d/r)^2)^2 n.l / d
        r += pl->color[0] * f; g += pl->color[1] * f; b += pl->color[2] * f;
    }
    rgb[0] = r; rgb[1] = g; rgb[2] = b;
}

#endif
