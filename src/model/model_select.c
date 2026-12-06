// The Tiny3D module's selection arithmetic (model_select.h), its cold part and
// the level choice every per-frame loop calls: levels of detail, the
// scenery's table, the instances' slots and the placement's plan. The
// per-frame loops are files of their own (model_scenery_pick.c,
// model_instances_pick.c), so that a game links only the placed code it
// calls: a marked function's section is its file's ".model_hot", kept or
// dropped whole. No Tiny3D header and no drawing call: the host tests compile
// all three (tests/host/test_model_select.c).

#include "model_select.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

// --- Levels of detail -----------------------------------------------------------

// A first choice climbs the plain switch points from level 0; a later one
// climbs past the upper ones and comes down below the lower ones (the two
// never both move: an upper point is above its lower one)
static inline __attribute__((always_inline)) int pick(const ModelLodBands *b, float m, int prev) {
    const int n = b->levels;
    const bool first = (unsigned)prev >= (unsigned)n;
    const float *up = first ? b->mid : b->up, *down = first ? b->mid : b->down;
    int level = first ? 0 : prev;
    while (level + 1 < n && m > up[level + 1]) level++;
    while (level > 0 && m <= down[level]) level--;
    return level;
}

int model_lod_pick(const ModelLodBands *b, float d2, int prev) {
    return pick(b, d2, prev);
}

MODEL_HOT_SELECT int model_lod_choose(const ModelLodBands *b, const vec3_t *at, ModelLodEye *e, int prev) {
    const float dx = at->x - e->eye.x, dy = at->y - e->eye.y, dz = at->z - e->eye.z;
    const float d2 = dx * dx + dy * dy + dz * dz;
    e->d2 = d2;
    return pick(b, d2 * e->scale, prev);
}

void model_lod_bands_set(ModelLodBands *b, int levels, const float at[MODEL_LOD_MAX_LEVELS - 1], float hysteresis) {
    if (levels < 1) levels = 1;
    if (levels > MODEL_LOD_MAX_LEVELS) levels = MODEL_LOD_MAX_LEVELS;
    if (!(hysteresis >= 0.0f)) hysteresis = 0.0f;           // also NaN
    if (hysteresis > MODEL_LOD_HYSTERESIS_MAX) hysteresis = MODEL_LOD_HYSTERESIS_MAX;
    *b = (ModelLodBands){.levels = (uint8_t)levels};
    float prev = 0.0f;
    for (int k = 1; k < levels; k++) {
        float d = at ? at[k - 1] : 0.0f;
        if (!(d > prev)) d = k == 1 ? MODEL_LOD_DEFAULT_RATIO : 2.0f * prev;
        prev = d;
        const float up = d * (1.0f + hysteresis), down = d * (1.0f - hysteresis);
        b->up[k] = up * up;
        b->down[k] = down * down;
        b->mid[k] = d * d;
    }
}

int model_lod_name_level(const char *name, int *base_len) {
    const int n = name ? (int)strlen(name) : 0, s = (int)sizeof(MODEL_LOD_SUFFIX) - 1;
    int level = 0, base = n;
    // A base of one character at least: "_lod1" alone is a name, not a level
    if (n > s + 1 && memcmp(name + n - s - 1, MODEL_LOD_SUFFIX, (size_t)s) == 0) {
        const char c = name[n - 1];
        if (c >= '1' && c < '0' + MODEL_LOD_MAX_LEVELS) {
            level = c - '0';
            base = n - s - 1;
        }
    }
    if (base_len) *base_len = base;
    return level;
}

bool model_lod_path(char *buf, size_t n, const char *base, int level) {
    const int len = level == 0 ? snprintf(buf, n, "%s.t3dm", base)
                               : snprintf(buf, n, "%s" MODEL_LOD_SUFFIX "%d.t3dm", base, level);
    if (len < 0 || (size_t)len >= n) {
        if (n > 0) buf[0] = '\0';
        return false;
    }
    return true;
}

// --- The scenery's table ------------------------------------------------------------

#define PENDING 0xFFFE                  // ModelSceneryPart.object while the planner has not grouped it

// A name with "_lod" and a digit in it: meant as a level, whether or not it is
// one ("tree_lod1" is; "tree_lod1.001", a Blender duplicate's, "tree_lod1x"
// and "tree_lod4" are not)
static bool lod_like(const char *name) {
    const int s = (int)sizeof(MODEL_LOD_SUFFIX) - 1;
    for (const char *at = name ? strstr(name, MODEL_LOD_SUFFIX) : NULL; at; at = strstr(at + 1, MODEL_LOD_SUFFIX)) {
        if (at[s] >= '0' && at[s] <= '9') return true;
    }
    return false;
}

// Draw order: opaque, the opaque decals, translucent; then by material (none
// first), then file order. A decal draws only where its surface is drawn
// already: its material may come first in the file, so it never orders a
// decal before the other opaque parts
static int order_key(const ModelSceneryIn *p) {
    return (p->translucent ? 0x20000 : p->decal ? 0x10000 : 0) + p->material + 1;
}

static void box_grow(ModelBox *b, const ModelBox *by, bool first) {
    for (int a = 0; a < 3; a++) {
        if (first || by->min[a] < b->min[a]) b->min[a] = by->min[a];
        if (first || by->max[a] > b->max[a]) b->max[a] = by->max[a];
    }
}

static vec3_t box_centre(const ModelBox *b) {
    float c[3];
    model_box_center(b, c);
    return (vec3_t){c[0], c[1], c[2]};
}

// The distances an object switches at: its rule's, else `ratio` times the
// radius of its level-0 box (each further level at twice the one before)
static bool object_distances(const char *base, int base_len, const ModelBox *box, const ModelLodRule *rules,
                             int rule_count, float ratio, float at[MODEL_LOD_MAX_LEVELS - 1]) {
    for (int r = 0; r < rule_count; r++) {
        const char *prefix = rules[r].prefix;
        if (!prefix) continue;                              // no prefix: no rule ("" matches every name)
        const int len = (int)strlen(prefix);
        if (len > base_len || strncmp(base, prefix, (size_t)len) != 0 || !(rules[r].distance[0] > 0.0f)) continue;
        for (int k = 0; k < MODEL_LOD_MAX_LEVELS - 1; k++) at[k] = rules[r].distance[k];
        return true;
    }
    float radius = sqrtf(model_box_radius2(box));
    if (!(radius > 0.0f)) radius = 1.0f;
    if (!(ratio > 0.0f)) ratio = MODEL_LOD_DEFAULT_RATIO;
    at[0] = ratio * radius;
    at[1] = at[2] = 0.0f;                                   // twice the level before (model_lod_bands_set)
    return false;
}

void model_scenery_plan(ModelSceneryTable *t, const ModelSceneryIn *in, int n, const ModelLodRule *rules,
                        int rule_count, float ratio, float hysteresis, ModelSceneryPlan *plan) {
    ModelSceneryPlan p = {0};
    if (n < 0) n = 0;
    // The draw order, into the list (scratch until the first frame): a
    // stable insertion sort, once per load
    uint16_t *ord = t->list;
    for (int i = 0; i < n; i++) {
        const int key = order_key(&in[i]);
        int j = i;
        while (j > 0 && order_key(&in[ord[j - 1]]) > key) {
            ord[j] = ord[j - 1];
            j--;
        }
        ord[j] = (uint16_t)i;
    }
    for (int k = 0; k < n; k++) {
        const ModelSceneryIn *src = &in[ord[k]];
        ModelSceneryPart *q = &t->part[k];
        q->centre = box_centre(&src->box);
        q->radius = sqrtf(model_box_radius2(&src->box));
        q->part = ord[k];
        q->triangles = src->triangles;
        q->object = PENDING;
        q->level = 0;
        q->translucent = src->translucent;
        if (src->translucent) p.translucent++;
        else p.opaque++;
        p.suspect += lod_like(src->name) && model_lod_name_level(src->name, NULL) == 0;
    }
    // Objects: the parts whose names share a base, at every level and in
    // every material. An object has levels when it has a level 0 and a
    // level 1; then every one of its parts goes by one point and one set of
    // distances, so that its materials change level together
    int objects = 0;
    for (int k = 0; k < n; k++) {
        if (t->part[k].object != PENDING) continue;
        int base_len;
        const char *base = in[t->part[k].part].name;
        model_lod_name_level(base, &base_len);
        unsigned present = 0;
        for (int j = k; j < n; j++) {
            int len;
            const char *name = in[t->part[j].part].name;
            const int level = model_lod_name_level(name, &len);
            if (t->part[j].object != PENDING || len != base_len || strncmp(name, base, (size_t)base_len) != 0) continue;
            t->part[j].level = (uint8_t)level;
            t->part[j].object = PENDING - 1;               // this group's, for the pass below
            present |= 1u << level;
        }
        int levels = 0;                                     // the levels present without a gap from 0
        while (levels < MODEL_LOD_MAX_LEVELS && (present & (1u << levels))) levels++;
        const bool with_levels = levels >= 2;
        ModelSceneryObject *ob = with_levels ? &t->object[objects] : NULL;
        ModelBox box = {{0}};
        bool first = true;
        for (int j = k; j < n; j++) {
            ModelSceneryPart *q = &t->part[j];
            if (q->object != PENDING - 1) continue;
            if (!(present & 1u)) {                          // no level 0: drawn always, as named
                q->object = MODEL_SCENERY_ALWAYS;
                q->level = 0;
                p.unpaired++;
            } else if (q->level >= (levels ? levels : 1)) { // a level after a missing one
                q->object = with_levels ? (uint16_t)objects : MODEL_SCENERY_ALWAYS;
                q->level = MODEL_LOD_NONE;
                p.skipped++;
            } else {
                q->object = with_levels ? (uint16_t)objects : MODEL_SCENERY_ALWAYS;
                if (q->level == 0) {
                    box_grow(&box, &in[q->part].box, first);
                    first = false;
                }
            }
        }
        if (!with_levels) continue;
        float at[MODEL_LOD_MAX_LEVELS - 1];
        p.ruled += object_distances(base, base_len, &box, rules, rule_count, ratio, at);
        ob->at = box_centre(&box);
        model_lod_bands_set(&ob->bands, levels, at, hysteresis);
        ob->level = MODEL_LOD_NONE;
        objects++;
    }
    t->parts = (uint16_t)n;
    t->objects = (uint16_t)objects;
    t->opaque_parts = (uint16_t)p.opaque;
    t->translucent_parts = (uint16_t)p.translucent;
    p.objects = objects;
    if (plan) *plan = p;
}

void model_scenery_forget_levels(ModelSceneryTable *t) {
    for (int o = 0; o < t->objects; o++) t->object[o].level = MODEL_LOD_NONE;
}

void model_scenery_far_first(ModelSceneryTable *t, const Camera *cam, int n) {
    uint16_t *list = t->list + t->opaque_parts;
    for (int k = 0; k < n; k++) {
        const vec3_t *c = &t->part[list[k]].centre;
        const float dx = c->x - cam->position.x, dy = c->y - cam->position.y, dz = c->z - cam->position.z;
        t->key[k] = dx * dx + dy * dy + dz * dz;
    }
    model_select_far_first(list, t->key, n);
    for (int k = 0; k < n; k++) list[k] = t->part[list[k]].part;
}

void model_select_far_first(uint16_t *idx, float *key, int n) {
    for (int i = 1; i < n; i++) {
        const float k = key[i];
        const uint16_t v = idx[i];
        int j = i;
        while (j > 0 && key[j - 1] < k) {
            key[j] = key[j - 1];
            idx[j] = idx[j - 1];
            j--;
        }
        key[j] = k;
        idx[j] = v;
    }
}

// --- Instances ------------------------------------------------------------------------

int model_instances_slot_take(ModelInstanceTable *t) {
    int i = 0;
    while (i < t->count && !(t->slot[i].flags & MODEL_SLOT_FREE)) i++;
    if (i == t->count) {
        if (t->count >= t->capacity) return -1;
        t->count++;
    }
    t->slot[i].flags &= MODEL_SLOT_USED;
    t->slot[i].level = MODEL_LOD_NONE;
    model_instances_changed(t);
    return i;
}

void model_instances_slot_release(ModelInstanceTable *t, int i) {
    if (i < 0 || i >= t->count) return;
    t->slot[i].flags = (uint8_t)(MODEL_SLOT_FREE | (t->slot[i].flags & MODEL_SLOT_USED));
    while (t->count > 0 && (t->slot[t->count - 1].flags & MODEL_SLOT_FREE)) t->count--;
    model_instances_changed(t);
}

int model_instances_plan(ModelInstanceTable *t, int n, bool ordered) {
    uint16_t *count = t->group;                 // each group's count at [group + 1]
    t->dropped = 0;
    if (t->ring_n < t->moving) {
        // A short ring: the moving instances past its slots are left out, in
        // one pass here rather than in the placed loop, so that what is drawn
        // keeps its groups (and a group's materials stay set once)
        int kept = 0, ring = 0;
        for (int k = 0; k < n; k++) {
            const uint16_t i = t->visible[k];
            if (model_instances_on_ring(&t->slot[i]) && ring++ >= t->ring_n) {
                // Its group's count less one (never below 0: a slot changed
                // since the choice may name another group)
                uint16_t *c = model_instances_drawable(t, i) ? &count[model_instances_group(t, i) + 1] : NULL;
                if (c && *c) (*c)--;
                t->mat_of[i] = NULL;            // its translucent parts too (the far list's)
                t->dropped++;
                continue;
            }
            t->visible[kept++] = i;
        }
        n = kept;
    }
    t->ordered = ordered;
    if (!ordered) {
        // A run per instance: run k starts at place k
        for (int k = 0; k <= n; k++) t->run_start[k] = (uint16_t)k;
        return n;
    }
    // Each group's start (prefix sums) and the groups with instances as runs
    const int groups = t->kinds * MODEL_LOD_MAX_LEVELS;
    int runs = 0;
    for (int g = 0; g < groups; g++) {
        if (count[g + 1]) {
            t->run_start[runs] = count[g];
            t->run_group[runs++] = (uint8_t)g;
        }
        count[g + 1] = (uint16_t)(count[g + 1] + count[g]);
    }
    t->run_start[runs] = count[groups];
    t->runs = (uint16_t)runs;
    memset(t->mats, 0, sizeof(*t->mats) * (size_t)count[groups]);
    return n;
}
