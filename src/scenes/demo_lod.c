#include "demo_lod.h"
#include <libdragon.h>
#include <math.h>
#include "../render/mesh_lod.h"
#include "../render/mesh_defs.h"
#include "../render/floor.h"
#include "../ui/settings.h"
#include "../debug/engine_debug.h"

// The demo's levels of detail (demo_lod.h, docs/LOD.md)

#define LOD_DIR "rom:/meshes"

enum { CHAIN_BOULDER, CHAIN_SPHERE, CHAIN_COUNT };

static MeshLodChain *chains;        // [CHAIN_COUNT] on the heap while the demo runs (~7.8 KB)
// Each level's materials as loaded, for the Tint choice to put back
static Material     own_materials[CHAIN_COUNT][MESH_LOD_MAX_LEVELS][MESH_MAX_MATERIALS];
static bool         tinted;

// Tint: level 1 green, 2 blue, 3 magenta; level 0 keeps its own colours (the
// sphere's level 0 is mesh_defs.c's shared shape)
static const uint8_t tint[MESH_LOD_MAX_LEVELS][3] = {
    {0, 0, 0}, {60, 200, 70}, {60, 110, 235}, {220, 60, 200},
};

// The boulders: the floor's corners, partly sunk (the mesh reaches 0.67 of
// its radius below its origin), turned so they do not look stamped
static const struct { vec3_t xz; float scale, yaw; } boulders[] = {
    {{-430.0f, 0, -420.0f}, 70.0f, 0.4f},
    {{ 440.0f, 0, -400.0f}, 55.0f, 2.1f},
    {{-420.0f, 0,  430.0f}, 60.0f, 4.0f},
    {{ 450.0f, 0,  440.0f}, 80.0f, 5.3f},
};

static int heap_used(void) {
    heap_stats_t hs;
    sys_get_heap_stats(&hs);
    return hs.used;
}

static void load_chain(int c, const char *name, const Mesh *base) {
    MeshLodChain *ch = &chains[c];
    mesh_lod_chain_begin(ch, name, base);
    MeshLoadStatus st;
    for (;;) {
        int k = ch->lod.count;
        int heap0 = heap_used();
        if (!mesh_lod_chain_load_next(ch, LOD_DIR, NULL, NULL, &st)) break;
        int heap = heap_used() - heap0;
        const Mesh *m = k < ch->lod.count ? ch->lod.level[k] : NULL;
        (void)heap; (void)m;                    // debugf is compiled out in release
        debugf("DEMO_LOD,%s,%d,%s,tris=%d,heap=%d\n", name, k, mesh_load_status_name(st),
               mesh_lod_triangles(m), heap);
    }
    for (int k = 0; k < ch->lod.count; k++) {
        if (!ch->owned[k]) continue;
        for (int i = 0; i < ch->mesh[k].material_count; i++) own_materials[c][k][i] = ch->mesh[k].materials[i];
    }
}

void demo_lod_init(Scene *scene, DemoSpawnFn spawn) {
    tinted = false;
    chains = malloc(sizeof(*chains) * CHAIN_COUNT);
    if (!chains) return;                                        // no LOD, no boulders
    load_chain(CHAIN_BOULDER, "boulder", NULL);
    load_chain(CHAIN_SPHERE, "sphere", mesh_defs_get_sphere());

    const MeshLOD *rock = &chains[CHAIN_BOULDER].lod;
    if (rock->count == 0 || !rock->level[0]->draw) return;    // not in the ROM or broken: no boulders
    // A sphere collider on the default layer like the demo's other mesh
    // objects (the ball bounces off it, the camera stops at it), centred on
    // the object: level 0's bounding sphere grown by its centre's offset, so
    // it holds the rock at any turn. The scene moves it with the object and
    // removes it with the object.
    vec3_t c = rock->center;
    float r = rock->radius + sqrtf(c.x * c.x + c.y * c.y + c.z * c.z);
    for (unsigned i = 0; i < sizeof(boulders) / sizeof(boulders[0]); i++) {
        float s = boulders[i].scale;
        vec3_t pos = {boulders[i].xz.x, FLOOR_Y + 0.55f * s, boulders[i].xz.z};
        int idx = spawn(scene, "Boulder", rock->level[0], pos, (vec3_t){s, s, s}, false, 0.0f, 0.0f);
        SceneObject *obj = scene_get_object(scene, idx);
        if (!obj) continue;
        obj->rotation.y = boulders[i].yaw;
        scene_object_set_collider(scene, idx, collision_add_sphere(&scene->collision, pos, r * s,
            COLLISION_LAYER_DEFAULT, COLLISION_LAYER_DEFAULT, NULL));
    }
}

// Tint every loaded level past 0 in its level's colour, or put the loaded
// colours back
static void apply_tint(bool on) {
    for (int c = 0; c < CHAIN_COUNT; c++) {
        MeshLodChain *ch = &chains[c];
        for (int k = 1; k < ch->lod.count; k++) {
            if (!ch->owned[k]) continue;
            for (int i = 0; i < ch->mesh[k].material_count; i++) {
                Material m = own_materials[c][k][i];
                if (on) {
                    m.base_color[0] = tint[k][0];
                    m.base_color[1] = tint[k][1];
                    m.base_color[2] = tint[k][2];
                }
                mesh_set_material(&ch->mesh[k], i, m);
            }
        }
    }
    tinted = on;
}

void demo_lod_update(Scene *scene) {
    bool changed = settings_take(SETTING_LOD);
    if (!chains) return;
    int mode = settings_int(SETTING_LOD);
    if (changed || tinted != (mode == DEMO_LOD_TINT)) apply_tint(mode == DEMO_LOD_TINT);

    MeshLodEye eye = mesh_lod_eye(scene->camera.position, 1.0f);
    for (int i = 0; i < scene->object_count; i++) {
        SceneObject *obj = &scene->objects[i];
        if (!(obj->flags & SCENE_OBJ_CASTS_SHADOW) || !obj->data) continue;
        // A mesh object's ObjectData starts with the mesh pointer object_draw reads
        const Mesh **slot = (const Mesh **)obj->data;
        for (int c = 0; c < CHAIN_COUNT; c++) {
            const MeshLOD *lod = &chains[c].lod;
            int level = mesh_lod_level_of(lod, *slot);
            if (level < 0) continue;
            int next = mode == DEMO_LOD_OFF ? 0 : mesh_lod_pick(lod, &eye, &obj->position, &obj->scale, level);
            *slot = lod->level[next];
            break;
        }
    }
}

void demo_lod_cleanup(void) {
    if (chains) {
        for (int c = 0; c < CHAIN_COUNT; c++) mesh_lod_chain_free(&chains[c]);
        free(chains);
        chains = NULL;
    }
    tinted = false;
}
