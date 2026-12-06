// The walker (walker.h; docs/TERRAIN.md "Walking"): steps along the ground of
// a collision world's height fields and box tops, refused by slopes, ledges
// and holes, pushed out of posts, boxes and spheres. Pure: host-tested in
// tests/host/test_walker.c.

#include "walker.h"
#include "heightfield.h"
#include <math.h>

// A gradient shorter than this (rise over run) gives no contour to slide along
#define WALKER_FLAT_GRADIENT 1e-4f
// Squared distance below which a push-out has no direction
#define WALKER_PUSH_EPS2 1e-4f
// An overlap left after the push-out passes smaller than this (world units)
// is the float's rounding, not an obstacle the body is in
#define WALKER_OVERLAP_EPS 0.01f

typedef enum { STEP_OK, STEP_HIGH, STEP_DEEP, STEP_NONE } StepStatus;

// A surface found under a point: a field's (the terrain, continuous with the
// field's next one) or a top (a box's, a post's: a step onto or off it is a
// kerb, a stair, a platform's edge)
typedef struct {
    float y;
    vec3_t normal;
    float slope;
    int collider;
    bool top;
} Surface;

// What a ground probe found at one point
typedef struct {
    bool found;                 // ground within the limits
    bool above;                 // ground above them
    Surface at;                 // the highest within its limit
    Surface over;               // the lowest above its limit (when `above`)
    bool has_grad;              // a field's gradient there (found or not): what a refused step slides along
    float gx, gz;
} Probe;

// The reach of a probe: how high above a step's start each kind of surface may be
typedef struct {
    float terrain, top;
} Limits;

static void consider(Probe *p, const Limits *lim, float y, vec3_t normal, float slope, int collider, bool top) {
    const Surface s = {.y = y, .normal = normal, .slope = slope, .collider = collider, .top = top};
    if (y > (top ? lim->top : lim->terrain)) {
        if (!p->above || y < p->over.y) p->over = s;
        p->above = true;
        return;
    }
    if (p->found && y <= p->at.y) return;
    p->found = true;
    p->at = s;
}

// The highest ground at (x, z) within the limits
static void probe_ground(const WalkerDef *def, const CollisionWorld *w, float x, float z, const Limits *lim,
                         Probe *p) {
    const vec3_t up = {0.0f, 1.0f, 0.0f};
    const Surface none = {.y = 0.0f, .normal = up, .slope = 0.0f, .collider = -1, .top = false};
    p->found = p->above = p->has_grad = false;
    p->at = p->over = none;
    p->gx = p->gz = 0.0f;
    for (int i = 0; i < w->high; i++) {
        const Collider *c = &w->colliders[i];
        // Triggers report overlaps and have no physical response: no ground, no wall
        if (!c->active || c->is_trigger || !(c->layer & def->mask)) continue;
        if (c->type == COLLIDER_HEIGHTFIELD) {
            const HeightField *hf = c->shape.external.data;
            HeightFieldSample s;
            if (heightfield_sample(hf, x, z, &s)) {
                consider(p, lim, s.height, s.normal, s.slope, i, false);
                if (!p->has_grad) {
                    p->has_grad = true;
                    p->gx = s.grad_x;
                    p->gz = s.grad_z;
                }
            }
            for (int k = 0; k < hf->post_count; k++) {
                const HeightFieldPost *q = &hf->posts[k];
                const float ex = x - q->x, ez = z - q->z;
                if (fabsf(ex) > q->radius || fabsf(ez) > q->radius) continue;
                if (ex * ex + ez * ez <= q->radius * q->radius) consider(p, lim, q->y1, up, 0.0f, i, true);
            }
            for (int k = 0; k < hf->box_count; k++) {
                const ColliderAABB *b = &hf->boxes[k];
                if (x >= b->min.x && x <= b->max.x && z >= b->min.z && z <= b->max.z)
                    consider(p, lim, b->max.y, up, 0.0f, i, true);
            }
        } else if (c->type == COLLIDER_AABB) {
            const ColliderAABB *b = &c->shape.aabb;
            if (x >= b->min.x && x <= b->max.x && z >= b->min.z && z <= b->max.z)
                consider(p, lim, b->max.y, up, 0.0f, i, true);
        }
    }
}

// Where a step starts: its height, whether on a top, whether on terrain too
// steep to stand on (WALKER_STEEP_REFUSE)
typedef struct {
    float y;
    bool top, steep;
} From;

// The ground a step of `len` reaches at (x, z), and whether it may be walked
// to. From terrain to terrain the slope and its slack decide (step_height is
// no help: granted on every step, it would let short steps climb any hill);
// onto or off a top the step height and the drop do. With
// WALKER_STEEP_REFUSE, terrain steeper than max_slope is never stepped onto,
// and off it every step down is taken
static StepStatus step_ground(const WalkerDef *def, const CollisionWorld *w, const From *from, float x, float z,
                              float len, Probe *p) {
    const float slope = def->max_slope * len, y0 = from->y;
    const float terrain_up = from->steep ? 0.0f : slope + (from->top ? def->step_height : def->slope_slack);
    const Limits lim = {.terrain = y0 + terrain_up, .top = y0 + slope + def->step_height};
    probe_ground(def, w, x, z, &lim, p);
    if (!p->found) return p->above ? STEP_HIGH : STEP_NONE;
    if (def->steep == WALKER_STEEP_REFUSE && !p->at.top) {
        const bool steep_end = p->at.slope > def->max_slope;
        if (from->steep) {
            if (p->at.y < y0) return STEP_OK;           // down, whatever the slope
            if (steep_end) return STEP_HIGH;
        } else if (steep_end) {
            return p->at.y >= y0 ? STEP_HIGH : STEP_DEEP;
        }
    }
    const float drop = (from->top || p->at.top) ? def->max_drop : def->slope_slack;
    if (y0 - p->at.y > slope + drop) return STEP_DEEP;
    return STEP_OK;
}

static bool step_taken(const WalkerDef *def, StepStatus st) {
    return st == STEP_OK || (def->ledges == WALKER_LEDGE_STEP_OFF && (st == STEP_DEEP || st == STEP_NONE));
}

static uint8_t step_hit(StepStatus st) {
    return st == STEP_HIGH ? WALKER_HIT_SLOPE : st == STEP_DEEP ? WALKER_HIT_LEDGE : WALKER_HIT_EDGE;
}

// --- Obstacles ---

// The part of a vertical span [y0, y1] that blocks a body standing at foot:
// what lies wholly below foot + step_height is stepped over, what lies wholly
// above foot + height is walked under
static inline bool in_body(const WalkerDef *def, float foot, float y0, float y1) {
    return y1 > foot + def->step_height && y0 < foot + def->height;
}

// Out of a circle of radius r around (cx, cz), along the line from its centre
static bool push_circle(float *x, float *z, float cx, float cz, float r) {
    const float dx = *x - cx, dz = *z - cz, d2 = dx * dx + dz * dz;
    if (d2 >= r * r || d2 <= WALKER_PUSH_EPS2) return false;
    const float k = r / sqrtf(d2);
    *x = cx + dx * k;
    *z = cz + dz * k;
    return true;
}

// Out of a box grown by the radius, through its nearest side
static bool push_box(float *x, float *z, const ColliderAABB *b, float radius) {
    const float x0 = b->min.x - radius, x1 = b->max.x + radius, z0 = b->min.z - radius, z1 = b->max.z + radius;
    if (*x <= x0 || *x >= x1 || *z <= z0 || *z >= z1) return false;
    const float left = *x - x0, right = x1 - *x, near = *z - z0, far = z1 - *z;
    if (left <= right && left <= near && left <= far) *x = x0;
    else if (right <= near && right <= far)           *x = x1;
    else if (near <= far)                             *z = z0;
    else                                              *z = z1;
    return true;
}

// One pass over the obstacles; true when anything pushed
static bool push_pass(const WalkerDef *def, const CollisionWorld *w, float foot, float *x, float *z, int *last) {
    bool moved = false;
    for (int i = 0; i < w->high; i++) {
        const Collider *c = &w->colliders[i];
        if (!c->active || c->is_trigger || !(c->layer & def->mask)) continue;
        if (c->type == COLLIDER_HEIGHTFIELD) {
            const HeightField *hf = c->shape.external.data;
            for (int k = 0; k < hf->post_count; k++) {
                const HeightFieldPost *q = &hf->posts[k];
                if (!in_body(def, foot, q->y0, q->y1)) continue;
                if (push_circle(x, z, q->x, q->z, q->radius + def->radius)) {
                    moved = true;
                    *last = i;
                }
            }
            for (int k = 0; k < hf->box_count; k++) {
                const ColliderAABB *b = &hf->boxes[k];
                if (in_body(def, foot, b->min.y, b->max.y) && push_box(x, z, b, def->radius)) {
                    moved = true;
                    *last = i;
                }
            }
        } else if (c->type == COLLIDER_AABB) {
            const ColliderAABB *b = &c->shape.aabb;
            if (in_body(def, foot, b->min.y, b->max.y) && push_box(x, z, b, def->radius)) {
                moved = true;
                *last = i;
            }
        } else if (c->type == COLLIDER_SPHERE) {
            // The sphere's horizontal circle at the body's nearest height
            const ColliderSphere *s = &c->shape.sphere;
            const float lo = foot + def->step_height, hi = foot + def->height;
            const float yc = s->center.y < lo ? lo : s->center.y > hi ? hi : s->center.y;
            const float dy = s->center.y - yc, r2 = s->radius * s->radius - dy * dy;
            if (r2 <= 0.0f) continue;
            if (push_circle(x, z, s->center.x, s->center.z, sqrtf(r2) + def->radius)) {
                moved = true;
                *last = i;
            }
        }
    }
    return moved;
}

// --- Moves ---

static void take_ground(WalkerResult *r, const Surface *s) {
    r->grounded = true;
    r->ground_y = s->y;
    r->ground_normal = s->normal;
    r->ground_slope = s->slope;
}

static vec3_t flat_unit(float x, float z) {
    const float len = sqrtf(x * x + z * z);
    return len > 0.0f ? (vec3_t){x / len, 0.0f, z / len} : (vec3_t){0.0f, 0.0f, 0.0f};
}

// Whether the body at (x, z), standing at foot, still overlaps an obstacle
// by more than WALKER_OVERLAP_EPS (a push leaves the feet exactly on an
// obstacle's edge, give or take the float's rounding)
static bool still_inside(const WalkerDef *def, const CollisionWorld *w, float foot, float x, float z) {
    const float e = WALKER_OVERLAP_EPS;
    for (int i = 0; i < w->high; i++) {
        const Collider *c = &w->colliders[i];
        if (!c->active || c->is_trigger || !(c->layer & def->mask)) continue;
        if (c->type == COLLIDER_HEIGHTFIELD) {
            const HeightField *hf = c->shape.external.data;
            for (int k = 0; k < hf->post_count; k++) {
                const HeightFieldPost *q = &hf->posts[k];
                const float r = q->radius + def->radius - e, dx = x - q->x, dz = z - q->z;
                if (in_body(def, foot, q->y0, q->y1) && r > 0.0f && dx * dx + dz * dz < r * r) return true;
            }
            for (int k = 0; k < hf->box_count; k++) {
                const ColliderAABB *b = &hf->boxes[k];
                if (in_body(def, foot, b->min.y, b->max.y) && x > b->min.x - def->radius + e &&
                    x < b->max.x + def->radius - e && z > b->min.z - def->radius + e && z < b->max.z + def->radius - e)
                    return true;
            }
        } else if (c->type == COLLIDER_AABB) {
            const ColliderAABB *b = &c->shape.aabb;
            if (in_body(def, foot, b->min.y, b->max.y) && x > b->min.x - def->radius + e &&
                x < b->max.x + def->radius - e && z > b->min.z - def->radius + e && z < b->max.z + def->radius - e)
                return true;
        } else if (c->type == COLLIDER_SPHERE) {
            const ColliderSphere *s = &c->shape.sphere;
            const float lo = foot + def->step_height, hi = foot + def->height;
            const float yc = s->center.y < lo ? lo : s->center.y > hi ? hi : s->center.y;
            const float dy = s->center.y - yc, r2 = s->radius * s->radius - dy * dy;
            if (r2 <= 0.0f) continue;
            const float r = sqrtf(r2) + def->radius - e, dx = x - s->center.x, dz = z - s->center.z;
            if (r > 0.0f && dx * dx + dz * dz < r * r) return true;
        }
    }
    return false;
}

// One step (at most max_step long; walker_move() cuts longer ones)
static bool walker_step(const WalkerDef *def, const CollisionWorld *world, vec3_t feet, float dx, float dz,
                        WalkerResult *out) {
    WalkerResult r = {.position = feet, .grounded = false, .ground_y = feet.y, .ground_normal = {0.0f, 1.0f, 0.0f},
                      .ground_slope = 0.0f, .hits = 0, .obstacle = -1, .wall_normal = {0.0f, 0.0f, 0.0f}};
    // What the feet stand on: a top or the terrain
    Probe start;
    const float reach = feet.y + (def->step_height > def->slope_slack ? def->step_height : def->slope_slack);
    probe_ground(def, world, feet.x, feet.z, &(Limits){.terrain = reach, .top = reach}, &start);
    if (start.found) take_ground(&r, &start.at);
    const From from = {.y = feet.y, .top = start.found && start.at.top,
                       .steep = def->steep == WALKER_STEEP_REFUSE && start.found && !start.at.top &&
                                start.at.slope > def->max_slope};
    const float len = sqrtf(dx * dx + dz * dz);
    if (len < WALKER_MIN_STEP) {
        *out = r;
        return false;
    }

    // The step as asked, then the slides
    Probe g;
    float px = feet.x + dx, pz = feet.z + dz;
    StepStatus st = step_ground(def, world, &from, px, pz, len, &g);
    if (!step_taken(def, st)) {
        r.hits |= step_hit(st);
        // What refused it faces the walker: uphill for a slope, back up for a ledge
        if (g.has_grad && (fabsf(g.gx) > WALKER_FLAT_GRADIENT || fabsf(g.gz) > WALKER_FLAT_GRADIENT)) {
            const vec3_t n = flat_unit(g.gx, g.gz);
            r.wall_normal = st == STEP_HIGH ? vec3_negate(&n) : n;
        } else {
            r.wall_normal = flat_unit(-dx, -dz);
        }
        // The slides in order: along the contour (the step less its part up or
        // down the slope), then along x, then along z
        float t[3][2] = {{0.0f, 0.0f}, {dx, 0.0f}, {0.0f, dz}};
        int first = 1;
        if (def->slide == WALKER_SLIDE_CONTOUR && g.has_grad &&
            (fabsf(g.gx) > WALKER_FLAT_GRADIENT || fabsf(g.gz) > WALKER_FLAT_GRADIENT)) {
            const vec3_t n = flat_unit(g.gx, g.gz);
            const float along = dx * n.x + dz * n.z;
            t[0][0] = dx - along * n.x;
            t[0][1] = dz - along * n.z;
            first = 0;
        }
        const int last = def->slide == WALKER_SLIDE_NONE ? 0 : 3;
        bool taken = false;
        for (int k = first; k < last && !taken; k++) {
            const float sl = sqrtf(t[k][0] * t[k][0] + t[k][1] * t[k][1]);
            if (sl < WALKER_MIN_STEP) continue;
            px = feet.x + t[k][0];
            pz = feet.z + t[k][1];
            st = step_ground(def, world, &from, px, pz, sl, &g);
            taken = step_taken(def, st);
        }
        if (!taken) {
            r.hits |= WALKER_BLOCKED;
            *out = r;
            return false;
        }
        r.hits |= WALKER_SLID;
    }

    // Out of what stands in the way, at the height the step reached
    const float foot = st == STEP_OK ? g.at.y : feet.y;
    const float ax = px, az = pz;
    int last = -1;
    for (int pass = 0; pass < def->iterations; pass++)
        if (!push_pass(def, world, foot, &px, &pz, &last)) break;
    if (last >= 0) {
        r.hits |= WALKER_HIT_OBSTACLE;
        r.obstacle = last;
        const vec3_t n = flat_unit(px - ax, pz - az);
        if (n.x != 0.0f || n.z != 0.0f) r.wall_normal = n;
        // Still overlapping when the passes ran out (a gap narrower than the
        // body): the feet stay where they were, which is outside everything,
        // rather than inside an obstacle the next step would push out of in
        // any direction
        if (still_inside(def, world, foot, px, pz)) {
            r.hits |= WALKER_UNRESOLVED | WALKER_BLOCKED;
            *out = r;
            return false;
        }
        // The ground where the push left the feet. Terrain a little higher
        // than the step allowed is taken when it may be stood on (a push is
        // at most the overlap); a top above the reach, terrain too steep
        // (WALKER_STEEP_REFUSE), a ledge or a hole block the step
        const float mx = px - feet.x, mz = pz - feet.z;
        st = step_ground(def, world, &from, px, pz, sqrtf(mx * mx + mz * mz), &g);
        if (st == STEP_HIGH) {
            const bool walkable = def->steep != WALKER_STEEP_REFUSE || g.over.slope <= def->max_slope;
            if (!g.found && g.above && !g.over.top && walkable) {
                g.found = true;
                g.at = g.over;
                st = STEP_OK;
            }
        }
        if (!step_taken(def, st)) {
            r.hits |= step_hit(st) | WALKER_BLOCKED;
            *out = r;
            return false;
        }
    }

    r.position = (vec3_t){px, feet.y, pz};
    if (st == STEP_OK) {
        take_ground(&r, &g.at);
        r.position.y = g.at.y;
    } else {                                                // stepped off (WALKER_LEDGE_STEP_OFF)
        r.grounded = false;
        r.hits |= WALKER_LEFT_GROUND;
        if (g.found) {
            r.ground_y = g.at.y;
            r.ground_normal = g.at.normal;
            r.ground_slope = g.at.slope;
        }
    }
    *out = r;
    return true;
}

bool walker_move(const WalkerDef *def, const CollisionWorld *world, vec3_t feet, float dx, float dz,
                 WalkerResult *out) {
    // Cut a long step so that no sub-step passes through a wall or a post
    // thinner than it (the walker tests where a step ends, it does not sweep)
    const float len = sqrtf(dx * dx + dz * dz);
    const float max_step = def->max_step > 0.0f ? def->max_step : def->radius;
    int n = 1;
    if (max_step > 0.0f && len > max_step) {
        // As few as keep each within max_step (rounded up); the cap is tested
        // before converting, as a float past an int's range traps
        const float parts = len / max_step;
        if (parts >= (float)WALKER_MAX_SUBSTEPS) {
            n = WALKER_MAX_SUBSTEPS;
        } else {
            n = (int)parts;
            if ((float)n < parts) n++;
        }
    }
    if (n == 1) return walker_step(def, world, feet, dx, dz, out);
    const float sx = dx / (float)n, sz = dz / (float)n;
    WalkerResult r;
    uint8_t hits = 0;
    int obstacle = -1;
    vec3_t wall = {0.0f, 0.0f, 0.0f};
    bool moved = false;
    for (int k = 0; k < n; k++) {
        const bool step_moved = walker_step(def, world, feet, sx, sz, &r);
        moved |= step_moved;
        hits |= r.hits;
        if (r.obstacle >= 0) obstacle = r.obstacle;
        if (r.wall_normal.x != 0.0f || r.wall_normal.z != 0.0f) wall = r.wall_normal;
        feet = r.position;
        if (!step_moved || (r.hits & WALKER_LEFT_GROUND)) break;
    }
    // BLOCKED says the feet did not move at all; a later sub-step's refusal
    // keeps its own bits (HIT_*, UNRESOLVED)
    r.hits = moved ? (uint8_t)(hits & ~WALKER_BLOCKED) : hits;
    r.obstacle = obstacle;
    r.wall_normal = wall;
    *out = r;
    return moved;
}

bool walker_ground(const WalkerDef *def, const CollisionWorld *world, float x, float z, float below_y,
                   WalkerGround *out) {
    Probe p;
    probe_ground(def, world, x, z, &(Limits){.terrain = below_y, .top = below_y}, &p);
    if (!p.found) return false;
    if (out) *out = (WalkerGround){.y = p.at.y, .normal = p.at.normal, .slope = p.at.slope, .collider = p.at.collider};
    return true;
}
