// The Legacy scene's pond and ground path (demo_water.h)

#include "demo_water.h"
#include "game_settings.h"
#include "game_textures.h"
#include "../scene/scene.h"
#include "../render/floor.h"
#include "../render/material_fx.h"
#include "../render/mesh_load.h"
#include "../render/mesh_textures.h"
#include "../ui/settings.h"

#define POND_MESH "rom:/meshes/fx_pond.mesh"
#define PATH_MESH "rom:/meshes/fx_ground.mesh"
// The pond in the front left, clear of the pillar and the tree; the path
// along the floor's left edge, from the near corner into the distance, just
// above the floor (its own triangles: no decal Z mode over a floor of others)
static const vec3_t POND_POS = {-200.0f, FLOOR_Y, 215.0f};
static const vec3_t PATH_POS = {-400.0f, FLOOR_Y + 1.5f, 0.0f};

static MeshTextures fx_tex;                 // the meshes' sprites, in the game's sheet slots
static Mesh         pond, path;
static int          pond_obj = -1, path_obj = -1;

void demo_water_init(Scene *scene) {
    // A mesh that does not load is empty and draws nothing: the scene goes on
    mesh_textures_init(&fx_tex, &MESH_TEXTURES_CONFIG(.slot_lo = GAME_SHEET_SLOT_LO, .slot_hi = GAME_SHEET_SLOT_HI,
                                                      .log_row = "DEMO_FX_TEX"));
    mesh_load(&pond, POND_MESH, mesh_textures_resolve, &fx_tex);
    mesh_load(&path, PATH_MESH, mesh_textures_resolve, &fx_tex);
    // Drawn by the engine (.mesh, no on_draw); the pond, translucent, after
    // every opaque object
    pond_obj = scene_add_object(scene, &SCENE_OBJECT(.position = POND_POS, .mesh = &pond));
    path_obj = scene_add_object(scene, &SCENE_OBJECT(.position = PATH_POS, .mesh = &path));
}

// The object of this file's mesh: its index may have moved (objects removed before it)
static SceneObject *object_of(Scene *scene, int *index, const Mesh *mesh) {
    SceneObject *obj = scene_get_object(scene, *index);
    if (obj && obj->mesh == mesh) return obj;
    for (int i = 0; i < scene->object_count; i++)
        if (scene->objects[i].mesh == mesh) return &scene->objects[(*index = i)];
    return NULL;
}

void demo_water_apply(Scene *scene) {
    const DemoWaterMode mode = (DemoWaterMode)settings_int(SETTING_MATERIAL_FX);
    SceneObject *p = object_of(scene, &pond_obj, &pond), *g = object_of(scene, &path_obj, &path);
    if (p) p->visible = mode != DEMO_WATER_OFF;
    if (g) g->visible = mode != DEMO_WATER_OFF;
    // The path's mipmaps on or off: its material's record changed in place
    const MaterialFx *fx = mesh_material_fx(&path, 0);
    if (fx) {
        MaterialFx changed = *fx;
        changed.flags = mode == DEMO_WATER_NO_MIPMAPS ? 0 : MATERIAL_FX_MIPMAP;
        Material mat = path.materials[0];
        mat.flags &= (uint8_t)~MATERIAL_FX;
        mesh_set_material_fx(&path, 0, mat, &changed);
    }
    // Still: the scrolls stand (the clock the engine advances, paused)
    material_fx_time_pause(mode == DEMO_WATER_STILL);
}

void demo_water_update(Scene *scene) {
    if (settings_take(SETTING_MATERIAL_FX)) demo_water_apply(scene);
}

// Frames still queued may load the sprites: mesh_textures_free() hands them
// back once the RDP is past them (D43)
void demo_water_cleanup(void) {
    mesh_cleanup(&pond);
    mesh_cleanup(&path);
    mesh_textures_free(&fx_tex);
    pond_obj = path_obj = -1;
}
