#ifndef LIGHT_PROBE_VIEW_H
#define LIGHT_PROBE_VIEW_H

// Light probes on screen, for tuning a bake (Phase 4 L1; docs/LIGHTING.md,
// "Light probes"): each probe of a set as a small square of its light, the
// left half its ambient, the right half its ambient plus its key (what a face
// turned to the key shows), and a dot of the key's colour a little way
// toward where the key comes from. 2-D rectangles over the frame, no depth
// test: draw in on_post_draw, after the 3-D picture and before the HUD. Any
// build; a game usually offers it in debug builds only.
//
//   static void my_post_draw(Scene *scene) {
//       if (show_probes) light_probe_view_draw(&probes, scene_view_camera(), 1);
//       ... HUD
//   }

#include "../render/light_probe.h"
#include "../render/camera.h"

// The probe's square, in pixels, and how far toward its key the dot is drawn
// (a fraction of the grid's smallest spacing; world units for loose points)
#ifndef LIGHT_PROBE_VIEW_SIZE
#define LIGHT_PROBE_VIEW_SIZE 4
#endif
#ifndef LIGHT_PROBE_VIEW_KEY_REACH
#define LIGHT_PROBE_VIEW_KEY_REACH 0.35f
#endif
#ifndef LIGHT_PROBE_VIEW_POINT_REACH
#define LIGHT_PROBE_VIEW_POINT_REACH 24.0f
#endif

// Draws the probes in front of the camera (every `stride`-th along each axis
// of a grid, every `stride`-th loose point; stride < 1 is 1). Returns how many
// it drew. Three fill rectangles per probe (about 1,300 RDP commands for the
// example's 432, about 10 ms of CPU in ares): a tool, not something to leave
// on in a measurement. Its memory stays after it is switched off: each frame
// queue keeps the largest frame it held until the next scene switch
// (docs/ENGINE.md), 114 bytes of heap per probe drawn in all
// of them together (measured in ares, the lighting example's LIGHTING_VIEW row).
int light_probe_view_draw(const LightProbeSet *set, const Camera *cam, int stride);

#endif
