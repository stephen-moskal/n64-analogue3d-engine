#ifndef WALKER_H
#define WALKER_H

/*
 * The walker: moves something along the ground without a physics body (a
 * walking camera, a character's controller, an NPC on a path; docs/TERRAIN.md
 * "Walking"). Pure, host-tested (tests/host/test_walker.c).
 *
 * walker_move() takes the feet's position and a wanted horizontal step, and
 * returns where the feet end up and what was in the way:
 *   - the ground is the highest surface within reach under the feet: the
 *     height fields of the collision world (collision_add_heightfield), the
 *     tops of its boxes and of the fields' solids (a bridge, a platform, a
 *     step), in def->mask's layers (trigger colliders are neither ground nor in the way);
 *   - on the terrain (from a field's surface to a field's surface) a step is
 *     refused when it climbs or drops more than max_slope x its length +
 *     slope_slack; onto or off a top (a box's, a post's) when it climbs more
 *     than max_slope x its length + step_height (a kerb, a stair, a
 *     platform) or drops more than max_slope x its length + max_drop (a
 *     ledge, unless def->ledges steps off it); and wherever it ends with no
 *     ground (a hole, outside a field); then it slides (def->slide): along
 *     the slope's contour, or along the x and z axes;
 *   - after the step, the body (a vertical cylinder of def->radius from
 *     feet + step_height to feet + height) is pushed out of what stands in
 *     the way: the fields' posts and boxes, and the world's spheres and boxes
 *     in the mask. A box or post whose top is within step_height of the feet
 *     is ground, not an obstacle; one wholly above the head is walked under.
 *     When the passes run out with the body still overlapping something (a
 *     gap narrower than the body), the feet stay where they were
 *     (WALKER_UNRESOLVED | WALKER_BLOCKED);
 *   - a step longer than def->max_step (default: the radius) is taken as
 *     equal sub-steps of at most that length, at most WALKER_MAX_SUBSTEPS of
 *     them, so it cannot pass through a wall or a post thinner than it (the
 *     walker does not sweep: a step longer than WALKER_MAX_SUBSTEPS x
 *     max_step still can).
 * Flying and falling are the caller's: with ledges = WALKER_LEDGE_STEP_OFF a
 * step off a ledge or into a hole is taken and reported (WALKER_LEFT_GROUND);
 * the caller then moves the feet itself (gravity) until walker_ground()
 * finds ground under them again.
 *
 * After a push-out the feet take the ground where it left them. Terrain a
 * little higher than the step allowed is taken when it is ground the walker
 * may stand on (a push is at most the overlap; with WALKER_STEEP_REFUSE the
 * terrain must not be too steep); a top above the reach, terrain too steep, a
 * ledge or a hole make the step blocked instead.
 *
 * Cost: per collider in the world (its layer checked first), and per field
 * per ground query (a bilinear sample and a test per solid). A move with no
 * step makes 1 ground query; otherwise, per sub-step, 1 for the start, 1 for
 * the step, up to 3 for the slides and 1 after a push-out (at most 6), and up
 * to `iterations` push-out passes plus one check pass (the `walker` row of
 * Bench = Terrain, BENCH_TERRAIN, measures it).
 */

#include <stdbool.h>
#include <stdint.h>
#include "../math/vec3.h"
#include "collision.h"

typedef enum {
    WALKER_LEDGE_STOP,          // a drop deeper than max_drop, or no ground, is refused (slid along)
    WALKER_LEDGE_STEP_OFF,      // ... is taken: the walker leaves the ground (the caller falls)
} WalkerLedge;

typedef enum {
    WALKER_SLIDE_CONTOUR,       // a refused step goes on along the slope's contour, then along x or z
    WALKER_SLIDE_AXES,          // ... along x, else along z (a grid game; the same as the contour for axis-aligned walls)
    WALKER_SLIDE_NONE,          // a refused step is not taken at all
} WalkerSlide;

// Terrain steeper than max_slope (its own steepest slope, whatever the step's direction)
typedef enum {
    WALKER_STEEP_REFUSE,        // is never stepped onto (not along its contour, not at a slant, not down
                                // into it); a walker standing on it (put there, pushed there) may only go
                                // down, and any step down is taken until it stands on walkable ground
    WALKER_STEEP_ALONG_STEP,    // only the slope along each step counts: a steep hill is walked across
                                // its contour and climbed at a slant
} WalkerSteep;

typedef struct {
    float radius;               // the body's radius: obstacles are kept this far from the axis
    float height;               // the body's height above the feet: what lies wholly above it is walked under
    float step_height;          // climbed onto a top without a slope: a kerb, a stair, a platform's edge (also
                                // the push-out's lower edge: what lies wholly below it is stepped over)
    float max_slope;            // the steepest slope walked, rise over run (0.8: about 39 degrees), up and down
    float slope_slack;          // on the terrain, what a step may climb or drop beyond max_slope x its length
                                // (a tolerance for the surface's curve between samples: keep it small, it
                                // counts per step, so a large one lets short steps climb anything)
    float max_drop;             // walked down off a top without a slope: deeper is a ledge
    WalkerLedge ledges;
    WalkerSlide slide;
    WalkerSteep steep;
    uint16_t mask;              // the layers of the colliders that are ground or in the way
    uint8_t iterations;         // push-out passes over the obstacles (stops early when nothing moved); 0: none
    float max_step;             // the longest sub-step (0: the radius); see the sub-steps above
} WalkerDef;

// A person-sized walker in engine units (one Blender unit is 64): a radius of
// a third of a unit, nearly two units tall, steps of a quarter unit onto
// tops, slopes up to about 39 degrees, drops of half a unit, on the
// environment layer. Name only what differs:
//   static const WalkerDef npc = WALKER_DEF(.radius = 30.0f, .ledges = WALKER_LEDGE_STEP_OFF);
#define WALKER_DEF_DEFAULT_FIELDS \
    .radius = 20.0f, .height = 112.0f, .step_height = 16.0f, .max_slope = 0.8f, .slope_slack = 0.25f, \
    .max_drop = 32.0f, .ledges = WALKER_LEDGE_STOP, .slide = WALKER_SLIDE_CONTOUR, .steep = WALKER_STEEP_REFUSE, \
    .mask = COLLISION_LAYER_ENV, .iterations = 2, .max_step = 0.0f
#define WALKER_DEF(...) ((WalkerDef){WALKER_DEF_DEFAULT_FIELDS, __VA_ARGS__})
#define WALKER_DEF_DEFAULT WALKER_DEF()

// Steps shorter than this (world units) are no move: the result is the ground under the feet
#define WALKER_MIN_STEP 0.001f
// The most sub-steps a move is cut into (WalkerDef.max_step): a bound on its cost
#ifndef WALKER_MAX_SUBSTEPS
#define WALKER_MAX_SUBSTEPS 8
#endif

// WalkerResult.hits
enum {
    WALKER_HIT_SLOPE    = 1 << 0,   // too steep or too high: part of the move refused
    WALKER_HIT_LEDGE    = 1 << 1,   // too deep a drop: refused (WALKER_LEDGE_STOP)
    WALKER_HIT_EDGE     = 1 << 2,   // no ground (a hole, outside a field): refused (WALKER_LEDGE_STOP)
    WALKER_HIT_OBSTACLE = 1 << 3,   // pushed out of a post, box or sphere (WalkerResult.obstacle)
    WALKER_SLID         = 1 << 4,   // the step was refused as asked and taken along what refused it
    WALKER_BLOCKED      = 1 << 5,   // nothing of the step could be taken: the feet stayed
    WALKER_LEFT_GROUND  = 1 << 6,   // stepped off a ledge or into a hole (WALKER_LEDGE_STEP_OFF)
    WALKER_UNRESOLVED   = 1 << 7,   // the push-out passes ran out still overlapping: the feet stayed where that
                                    // (sub-)step began (with BLOCKED when it was the first)
};

typedef struct {
    vec3_t position;            // the feet where the move ends: at ground_y, or at the start's height
                                // when it left the ground
    bool grounded;              // ground under the end point (false: left the ground, or none at all)
    float ground_y;             // the ground's height there (the start's when there is none)
    vec3_t ground_normal;       // unit, up; (0, 1, 0) on a box or post top
    float ground_slope;         // rise over run there
    uint8_t hits;               // WALKER_HIT_* bits
    int obstacle;               // the collider pushed out of last (a field's handle for its solids); -1 none
    vec3_t wall_normal;         // horizontal unit vector from what refused or pushed, toward the walker; 0 none
} WalkerResult;

// One step of (dx, dz) from `feet` (feet.y: where the walker stands now,
// normally the last result's ground_y). Fills *out; true when the feet moved.
// A step longer than max_step is taken as sub-steps: hits is what all of
// them met (WALKER_BLOCKED only when the feet did not move at all),
// obstacle and wall_normal the last ones'; the sub-steps stop at the first
// that is blocked or leaves the ground, so a walker reaches a ledge, a hole
// or a wall to within one sub-step and one that steps off leaves the ground
// there (the rest of the step is the caller's, in the air).
bool walker_move(const WalkerDef *def, const CollisionWorld *world, vec3_t feet, float dx, float dz,
                 WalkerResult *out);

typedef struct {
    float y;                    // the ground's height
    vec3_t normal;
    float slope;
    int collider;               // the collider it belongs to
} WalkerGround;

// The highest ground at (x, z) at or below `below_y` (height fields, box and
// post tops in def->mask): where to put a walker (below_y = HEIGHTFIELD_FAR),
// a flying camera's floor, a falling character's landing. False: none.
bool walker_ground(const WalkerDef *def, const CollisionWorld *world, float x, float z, float below_y,
                   WalkerGround *out);

#endif
