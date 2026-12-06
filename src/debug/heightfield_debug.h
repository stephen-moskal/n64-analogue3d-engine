#ifndef HEIGHTFIELD_DEBUG_H
#define HEIGHTFIELD_DEBUG_H

/*
 * Seeing a height field (docs/TERRAIN.md, "Seeing the field"): its grid and
 * normals around a point, drawn over the frame, and a line of text about the
 * ground under a point for a HUD. Debug builds; in release builds
 * heightfield_debug_draw() draws nothing.
 *
 * The drawing is lines of one pixel (two thin triangles each, no Z test: it
 * shows through hills), in the frame's post-draw (the HUD's place): the
 * grid's edges around the point in green, those steeper than max_slope in
 * red, each sample's normal in white, the field's posts and boxes in yellow.
 * Cost: two triangles per line; n cells each way draw (2n+1)^2 normals and
 * 2(2n+1)(2n) grid edges, (2n+1)(6n+1) lines, plus the solids near the point
 * (TERRAIN_DEBUG rows of the terrain example). Each triangle takes about 100
 * bytes of the frame queue, and each queue of the pool keeps its largest
 * frame until a scene switch: n = 4 (the default) is 225 lines, about 45 KB
 * per queue; n = 6 (the cap) 481 lines, about 96 KB.
 */

#include <stdbool.h>
#include "../collision/heightfield.h"
#include "../render/camera.h"

// The most cells drawn each way around the point: a larger opts.cells is
// drawn as this many (logged once). The frame queue's growth sets it (above)
#ifndef HEIGHTFIELD_DEBUG_MAX_CELLS
#define HEIGHTFIELD_DEBUG_MAX_CELLS 6
#endif

typedef struct {
    int cells;                  // the grid this many cells each way around the point (at most
                                // HEIGHTFIELD_DEBUG_MAX_CELLS)
    float max_slope;            // edges steeper than this in red (a walker's limit); 0: all green
    bool normals;               // a line along each sample's normal
    float normal_length;        // its length, world units
    bool solids;                // the field's posts and boxes near the point
} HeightFieldDebugOpts;

#define HEIGHTFIELD_DEBUG_OPTS_DEFAULT_FIELDS \
    .cells = 4, .max_slope = 0.8f, .normals = true, .normal_length = 24.0f, .solids = true
#define HEIGHTFIELD_DEBUG_OPTS(...) ((HeightFieldDebugOpts){HEIGHTFIELD_DEBUG_OPTS_DEFAULT_FIELDS, __VA_ARGS__})

// Draws the field around (x, z) as `cam` sees it (scene_view_camera()); call
// it from on_post_draw. Returns the lines drawn (0 in release builds)
int heightfield_debug_draw(const HeightField *hf, const Camera *cam, float x, float z,
                           const HeightFieldDebugOpts *opts);

// One line about the ground under (x, z), for a HUD: "ground 12.5 slope 0.35
// cell 4,7" or why there is none ("over a hole", "off the field"). Returns
// snprintf's count
int heightfield_debug_describe(const HeightField *hf, float x, float z, char *buf, int size);

#endif
