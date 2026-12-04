// The Legacy scene's spinning crystal and its glint (demo_gem.h)

#include "demo_gem.h"
#include "game_textures.h"
#include "../render/anim_texture.h"
#include "../render/billboard.h"
#include "../render/floor.h"

#define GEM_SHEET      "rom:/anim/gem_spin.anim"
#define GLINT_SHEET    "rom:/anim/sparkle.anim"
#define GEM_SIZE       60.0f                // world units, the frame's square aspect
#define GLINT_SIZE     40.0f
// Beside the tree at (350, -20, -150), floating 40 units above the floor
static const vec3_t GEM_POS   = {290.0f, FLOOR_Y + 40.0f + GEM_SIZE * 0.5f, -100.0f};
static const vec3_t GLINT_OFS = {20.0f, 24.0f, 6.0f};   // the crystal's top right

// Static storage: the players point at the sheets, the billboards at both
static AnimTexture   gem_tex, glint_tex;
static AnimSprite    gem, glint;
static BillboardData gem_bb, glint_bb;
static int           glint_obj = -1;
static int           ev_turn = -1, clip_twinkle = -1;

void demo_gem_init(Scene *scene) {
    // A sheet that does not load is logged and draws nothing; its player
    // plays the empty sheet (frame 0, no events): the scene goes on
    anim_texture_load(&gem_tex, GEM_SHEET, GAME_SHEET_SLOT_LO, GAME_SHEET_SLOT_HI);
    anim_texture_load(&glint_tex, GLINT_SHEET, GAME_SHEET_SLOT_LO, GAME_SHEET_SLOT_HI);
    ev_turn = anim_sheet_event_id(&gem_tex.sheet, "turn");          // looked up once
    clip_twinkle = anim_sheet_clip_index(&glint_tex.sheet, "twinkle");

    anim_sprite_init(&gem, &gem_tex.sheet);
    anim_sprite_play_name(&gem, "spin");
    anim_sprite_init(&glint, &glint_tex.sheet);                     // played at each turn

    gem_bb = (BillboardData){
        .mode = BILLBOARD_SPHERICAL, .width = GEM_SIZE, .height = GEM_SIZE,
        .color = {255, 255, 255}, .anim = &gem, .sheet = &gem_tex,
    };
    glint_bb = (BillboardData){
        .mode = BILLBOARD_SPHERICAL, .width = GLINT_SIZE, .height = GLINT_SIZE,
        .color = {255, 255, 255}, .anim = &glint, .sheet = &glint_tex,
    };
    scene_add_object(scene, &SCENE_OBJECT(.position = GEM_POS, .data = &gem_bb, .on_draw = billboard_draw));
    vec3_t at = vec3_add(&GEM_POS, &GLINT_OFS);
    glint_obj = scene_add_object(scene, &SCENE_OBJECT(.position = at, .visible = false, .data = &glint_bb,
                                                      .on_draw = billboard_draw));
}

void demo_gem_update(Scene *scene, float dt) {
    // The event fires on the update that enters the clip's first frame again
    if (anim_sprite_update(&gem, dt) && anim_sprite_fired(&gem, ev_turn) && clip_twinkle >= 0)
        anim_sprite_play(&glint, clip_twinkle);
    anim_sprite_update(&glint, dt);
    SceneObject *obj = scene_get_object(scene, glint_obj);
    if (obj && obj->data != &glint_bb) {                 // an object before it was removed: find it again
        obj = NULL;
        for (int i = 0; i < scene->object_count && !obj; i++)
            if (scene->objects[i].data == &glint_bb) obj = &scene->objects[(glint_obj = i)];
    }
    // Shown while the twinkle plays; a once-clip ends on its last frame
    if (obj) obj->visible = clip_twinkle >= 0 && anim_sprite_clip(&glint) == clip_twinkle &&
                            !anim_sprite_finished(&glint);
}

void demo_gem_cleanup(void) {
    anim_texture_free(&gem_tex);
    anim_texture_free(&glint_tex);
    glint_obj = -1;
}
