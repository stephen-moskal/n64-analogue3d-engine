#ifndef LIGHT_PROBE_H
#define LIGHT_PROBE_H

/*
 * Light probes (Phase 4 L1, docs/LIGHTING.md "Light probes"): samples of a
 * scene's static light at points in space, so that what moves through a scene
 * whose scenery carries baked light is lit as the place it stands in is lit.
 *
 * A probe is an ambient colour plus one directional term, a colour and the
 * direction it comes from: what the engine's lighting takes on both render
 * paths (ambient + colour * max(0, n . direction)). A set is a regular grid of
 * probes over a box (trilinear lookup, a fixed cost) or a list of loose points
 * (every point within the set's reach blended by distance; the cost grows with
 * the count). Baked in Blender with the scenery's light (tools/blender_bake_light.py
 * --probes) into <assets>/probes/<name>.json, built by tools/probe_build.py
 * into rom:/probes/<name>.lpb (LPB1, version LIGHT_PROBE_FILE_VERSION) and
 * loaded as one allocation of the file's size. A failed load leaves an empty
 * set, which samples to its fallback (the engine's default light) and logs why.
 *
 * Between probes, and over time (light_probe_smooth), samples are blended in
 * the form that is linear in the light: the mean of the irradiance over all
 * directions and its first moment per colour channel (L1 spherical
 * harmonics), fitted back afterwards to an ambient and one directional term.
 * One probe comes back as it was; probes lit from opposite sides blend into
 * more ambient and less direction, never into a light from a direction none
 * of them has.
 *
 * Pure: no rendering, no libm call, no allocation outside a load; host-tested
 * (tests/host/test_light_probe.c). Drawing with a sample: light_probe_to_light()
 * (the CPU path: the scene's light as a whole) and model_light_set()
 * (src/model/model_light.h: Tiny3D, per object).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../math/vec3.h"
#include "lighting.h"

// Limits. tools/probe_build.py reads them from this header (the "#define NAME
// number" lines), so the tool and the loader cannot drift.
#define LIGHT_PROBE_MAX_SIDE      64      // probes along one axis of a grid
#define LIGHT_PROBE_MAX_PROBES    8192    // probes in one grid (9 bytes each: 72 KB)
#define LIGHT_PROBE_MAX_POINTS    256     // loose points in one set: every sample reads each of them
#define LIGHT_PROBE_COLOR_ONE     128     // a stored colour byte per 1.0: colours run 0 .. 255/128 (1.99)
#define LIGHT_PROBE_DIR_ONE       127     // a stored direction component per 1.0 (a signed byte)
#define LIGHT_PROBE_RECORD_BYTES  9       // a probe in the file and in memory: ambient, colour, direction
#define LIGHT_PROBE_POINT_BYTES   12      // a loose point's position: three floats
#define LIGHT_PROBE_HEADER_BYTES  48
#define LIGHT_PROBE_FILE_VERSION  2       // 2: a set of points carries its reach
// A set of points whose source gives no "reach" gets this many times its
// widest spacing (the largest distance from a point to its nearest one)
#define LIGHT_PROBE_REACH_SPACINGS 2

// Tunables (-D in CFLAGS and a clean build; docs/CONFIG.md)
// light_probe_smooth()'s time constant when a caller passes none of its own
// (seconds: the time to cover 63 % of a change)
#ifndef LIGHT_PROBE_SMOOTH_SECONDS
#define LIGHT_PROBE_SMOOTH_SECONDS 0.15f
#endif
// The weight of each colour channel in the dominant direction (luminance):
// a probe's direction is that of its brightest light, not of its reddest
#ifndef LIGHT_PROBE_LUMA_R
#define LIGHT_PROBE_LUMA_R 0.30f
#define LIGHT_PROBE_LUMA_G 0.59f
#define LIGHT_PROBE_LUMA_B 0.11f
#endif
// Loose points: a point nearer than this (world units) counts as this near,
// so a sample on a point is finite
#ifndef LIGHT_PROBE_POINT_NEAR
#define LIGHT_PROBE_POINT_NEAR 1.0f
#endif

// What a surface at a probe is lit with: ambient on every side, plus color
// on the side facing `direction` (times n . direction). Colours are the
// values a white surface shows (0..1 is black to full; the stored range ends
// at 1.99), the engine's lighting space, which is also the space the bake
// tool writes vertex colours in.
typedef struct {
    float ambient[3];
    float color[3];
    float direction[3];     // unit, toward the light (LightConfig.direction's convention)
} LightProbeSample;

// The engine's default light (lighting_init()): what an empty set samples to
#define LIGHT_PROBE_FALLBACK_FIELDS \
    .ambient = {0.15f, 0.15f, 0.20f}, .color = {0.85f, 0.80f, 0.70f}, \
    .direction = {0.57735027f, 0.57735027f, 0.57735027f}

typedef enum {
    LIGHT_PROBE_EMPTY,      // nothing loaded: every sample is the fallback
    LIGHT_PROBE_GRID,       // nx * ny * nz probes over a box, x fastest
    LIGHT_PROBE_POINTS,     // loose points
} LightProbeKind;

typedef enum {
    LIGHT_PROBE_OK,
    LIGHT_PROBE_IO,         // no such file, or not read whole
    LIGHT_PROBE_FORMAT,     // not an LPB1 file, or a field out of its range
    LIGHT_PROBE_VERSION,    // an LPB1 of another version: rebuild it (tools/probe_build.py)
    LIGHT_PROBE_CRC,        // its checksum does not match: a damaged file
    LIGHT_PROBE_LIMIT,      // more probes than LIGHT_PROBE_MAX_*
    LIGHT_PROBE_NOMEM,      // no heap for it
} LightProbeStatus;

// A set. Hold it by value (static storage or the scene's memory) and start it
// with light_probe_set_empty() or LIGHT_PROBE_SET_EMPTY: a zeroed set samples
// to black. Read the fields; change only `fallback`.
typedef struct {
    const uint8_t *records;     // probes * LIGHT_PROBE_RECORD_BYTES, inside data
    const float   *points;      // LIGHT_PROBE_POINTS: x, y, z per probe, inside data
    void          *data;        // the file's allocation (NULL: an empty set)
    uint32_t       bytes;       // its size: the set's heap
    uint16_t       count[3];    // a grid's probes along x, y, z
    uint16_t       probes;      // probes in the set
    uint8_t        kind;        // LightProbeKind
    float          origin[3];   // a grid's first probe (its minimum corner), world units
    float          cell[3];     // the distance between neighbouring probes along x, y, z
    float          inv_cell[3];
    float          reach;       // LIGHT_PROBE_POINTS: how far a point's light reaches (world units)
    LightProbeSample fallback;  // what an empty set samples to: LIGHT_PROBE_FALLBACK_FIELDS
} LightProbeSet;

#define LIGHT_PROBE_SET_EMPTY ((LightProbeSet){.kind = LIGHT_PROBE_EMPTY, .fallback = {LIGHT_PROBE_FALLBACK_FIELDS}})

// --- Loading ---

// An empty set with the default fallback
void light_probe_set_empty(LightProbeSet *set);

// rom:/probes/<name>.lpb into `set`: one allocation of the file's size (the
// set's `bytes`), every field checked before it is used. Update code (it
// reads the cartridge). Anything else than LIGHT_PROBE_OK leaves the set
// empty and logs the path and the reason (debug builds). `set` is
// overwritten: free a loaded set first.
LightProbeStatus light_probe_load(LightProbeSet *set, const char *path);

// The same from a file already in memory (copied: `data` stays the caller's)
LightProbeStatus light_probe_parse(LightProbeSet *set, const void *data, size_t size);

// Gives a loaded set's memory back; the set is empty afterwards. An empty set is fine.
// Nothing is deferred: a sample is a copy, so frames still queued do not read the set.
void light_probe_free(LightProbeSet *set);

const char *light_probe_status_name(LightProbeStatus status);

// --- Sampling ---

// The light at `position` (world units): trilinear between a grid's eight
// nearest probes, clamped to the grid's box outside it (a position beyond an
// edge takes the edge's light); for loose points, every point within the
// set's `reach` weighted 1/d^2 - 1/reach^2, normalised: each weight reaches 0
// at the reach, so the light changes without a step wherever a mover goes,
// equally far points included; outside every point's reach the nearest
// point's light. Near a point (within LIGHT_PROBE_POINT_NEAR) the light is
// mostly that point's, not exactly. An empty set gives its fallback. No
// allocation; a fixed cost for a grid, one division per point in reach for
// points. A position that is not finite (judged by its bits) samples at the
// grid's origin or on the first point; the result is always finite.
void light_probe_sample(const LightProbeSet *set, const vec3_t *position, LightProbeSample *out);

// Probe `index` (0 .. probes - 1) as stored, and where it stands (either may
// be NULL); false out of range. For drawing the probes (debug) and checks
bool light_probe_get(const LightProbeSet *set, int index, LightProbeSample *out, vec3_t *position);

// The box the probes stand in (a grid's, or around the points); false when empty
bool light_probe_bounds(const LightProbeSet *set, vec3_t *min, vec3_t *max);

// --- Blending ---

// A blend of two samples (t 0: a, 1: b), in the linear form above: two bakes
// of one place (two times of day) blended by an hour, say
void light_probe_mix(const LightProbeSample *a, const LightProbeSample *b, float t, LightProbeSample *out);

// Smoothing over time for something that moves, so that its light follows
// the probes without popping where they change fast. The caller owns the
// state, one per moving object (52 bytes); a fresh or reset state takes the
// first target at once. Each update moves the state toward `target` by
// 1 - e^(-dt / seconds) (seconds <= 0: at once; LIGHT_PROBE_SMOOTH_SECONDS is
// a default), the same at any frame rate to about 0.1 %, and writes the
// state's light to out.
typedef struct {
    float m[3];             // the mean irradiance
    float u[3][3];          // per channel: colour times direction (the first moment)
    bool  primed;           // false: the next update starts from its target
} LightProbeSmooth;

void light_probe_smooth_reset(LightProbeSmooth *state);
void light_probe_smooth(LightProbeSmooth *state, const LightProbeSample *target, float dt, float seconds,
                        LightProbeSample *out);

// --- Applying a sample ---

// The CPU path: a sample as the scene's light (light->ambient, sun_color,
// sun_intensity, direction; point lights, specular and shadow settings left
// as they are). Call it in on_update on scene->lighting with the sample at
// the player or the camera's target: the CPU path lights everything of the
// frame with one LightConfig, so every CPU-path object is lit as that place
// is. A colour above 1 goes into sun_intensity (the colour scaled to its
// largest channel). The projected shadows follow `direction` too, and turn
// off when the dominant light is near the horizon or below it
// (direction[1] < 0.05, docs/LIGHTING.md). A sample without a key (colour 0,
// direction straight up: no light dominates there) gives a black sun
// overhead, and the projected shadows then fall straight down at the scene's
// full darkness, which this call leaves alone: fade shadow.darkness with the
// key's strength, or set SHADOW_OFF, where that matters. A number of the
// sample that is not finite is taken as 0 (a direction as up), here and in
// light_probe_mix() and light_probe_smooth().
void light_probe_to_light(const LightProbeSample *s, LightConfig *light);

// The other way: a LightConfig's ambient and sun (colour times intensity) as
// a sample, its point lights left out. The light a probe-lit object gets
// with the probes switched off, say
void light_probe_from_light(const LightConfig *light, LightProbeSample *out);

// --- Telemetry ---

// One line for a HUD or the log: "amb R G B key R G B dir X Y Z", colours as
// the 0..255 a white surface shows (above 255: brighter than full), the
// direction in hundredths. Returns the length written (at most size - 1);
// no libc formatting is used.
int light_probe_describe(const LightProbeSample *s, char *buf, int size);

#endif
