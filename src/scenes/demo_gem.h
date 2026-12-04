#ifndef DEMO_GEM_H
#define DEMO_GEM_H

/*
 * The Legacy scene's animated sprite (ROADMAP_v2 Phase 3 S7b,
 * docs/SPRITE_ANIM.md): a crystal spinning beside the tree, an animated
 * billboard of the gem_spin sheet, and a glint at its top right that plays
 * sparkle's once-clip "twinkle" each time the crystal's clip fires its "turn"
 * event (once per loop, a quarter turn of the four-fold crystal). Both sheets
 * are larger than TMEM (32x32 frames): each frame shown is uploaded on its
 * own (docs/TEXTURES.md, "Sheets and frames").
 */

#include "../scene/scene.h"

// In the scene's init, after the other billboards: loads the two sheets into
// slots of the game's sheet range (game_textures.h) and adds the two
// billboard objects
void demo_gem_init(Scene *scene);
// Every frame in the scene's update: the players, the event, the glint
void demo_gem_update(Scene *scene, float dt);
// In the scene's cleanup: the sheets (the objects go with the scene)
void demo_gem_cleanup(void);

#endif
