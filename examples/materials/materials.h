#ifndef MATERIALS_H
#define MATERIALS_H

// What the materials example's files share (docs/MATERIALS.md): the classes
// of the gallery, its scene (gallery.c) and what the unattended tour
// (tour.c) drives in it

#include <stdbool.h>
#include "scene/scene.h"
#include "input/action.h"
#include "model/model.h"

#define GALLERY_PATH "rom:/models/gallery.t3dm"
#define LAYERS_PATH  "rom:/models/layers.t3dm"

enum { ACT_PREV = ACTION_GAME_FIRST, ACT_NEXT, ACT_OVERVIEW, ACT_FOG, ACT_ZOOM_IN, ACT_ZOOM_OUT,
       ACT_ORBIT_X, ACT_ORBIT_Y };

// The material classes, in the order the camera steps through them
typedef enum {
    CLS_OPAQUE, CLS_VCOL, CLS_CUTOUT, CLS_DECAL, CLS_TRANSLUCENT, CLS_ADDITIVE, CLS_DETAIL, CLS_BLEND_ALPHA,
    CLS_BLEND_COLOR, CLS_MIPMAP, CLS_ENVMAP, CLS_CEL, CLS_OUTLINE, CLS_SCROLL, CLS_TINT, CLS_COUNT
} MaterialClass;

typedef struct {
    const char *id;         // the gallery object the camera looks at (its Blender name), the log's name
    const char *title;      // on screen
    const char *how;        // on screen: how it is made
} ClassInfo;
extern const ClassInfo material_classes[CLS_COUNT];

Scene *gallery_scene_get(void);

// The scene's state the tour sets (it survives a scene reset: the tour sets it again)
#define GALLERY_OVERVIEW (-1)
void gallery_set_stop(int cls);                 // the camera at a class, or GALLERY_OVERVIEW
void gallery_set_fog(bool on);
// Measuring: instead of the gallery, `count` full-screen layers of one class
// (layers.glb's part "L_<name>", far to near) with the camera fixed; a name
// without a layer ("none") draws an empty frame; NULL: the gallery again.
// "decal" draws each layer on its surface ("decal_base"), "outline" a
// screen-sized sphere with its outline and "outline_off" the sphere alone.
// Checks: "pairs" draws materials that follow each other in one part list (a
// 2-cycle one before a mipmapped one and after it), "batch" every opaque
// layer through an instance table's batch draw
void gallery_set_layers(const char *name, int count);
int  gallery_layers_drawn(void);                // how many layers a frame draws now
void gallery_hud(bool on);

// Debug builds with make TOUR=1: the unattended tour (pictures, the RDP
// validator, the measurements, a Reset Soak, MATERIALS,END); nothing in others
void materials_tour_frame(float dt);

#endif
