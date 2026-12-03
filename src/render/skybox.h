#ifndef SKYBOX_H
#define SKYBOX_H

/*
 * The sky panorama (Phase 3 S9, docs/SKY.md): a 360-degree horizon band
 * blitted over the gradient sky, scrolled with the camera's yaw and moved
 * with its pitch, faded towards the fog by tinting its palette. sky_draw()
 * (atmosphere.c) draws it while the sky is on; the arithmetic is in
 * sky_band.c.
 *
 * The blit is a TMEM client: after sky_draw() TMEM holds the band's last
 * piece in its lower half and the tinted palette in its upper half
 * (docs/TEXTURES.md). Nothing that keeps textures resident may assume they
 * survived it.
 */

#include <libdragon.h>
#include <stdbool.h>
#include "sky_band.h"
#include "camera.h"
#include "lighting.h"

// The panorama: a CI4 sprite under the contract (rom:/<name>.sprite),
// replacing the current one. false (and no panorama) for a file of another
// format or one past the RDP's limits (a missing file stops at libdragon's
// assertion).
bool skybox_load(const char *path);

// A surface the caller owns (Bench = Sky's format variants): CI4, CI8 (with
// `colors` palette entries) or RGBA16 (palette NULL), drawn at `scale` screen
// pixels per texel with `below` rows under the horizon. An image wider than
// the RDP can load from (sky_band.h, SKY_LOAD_MAX_WIDTH) is stored as
// `columns` columns stacked top to bottom: the panorama is
// surf->width*columns by surf->height/columns texels. The caller frees the
// surface after skybox_unload(), once the RDP is done with it
// (engine_call_after_rdp).
void skybox_set_surface(const surface_t *surf, const uint16_t *palette, int colors, int scale, int below,
                        int columns);

// No panorama. What skybox_load() loaded is freed once the RDP is done with it.
void skybox_unload(void);

bool skybox_active(void);
int  skybox_heap_bytes(void);   // what skybox_load() allocated (sprite and tinted palettes)

// sky_draw()'s halves: the band's plan for this frame's camera and light
// (no pieces while it is off screen or hidden in fog), then the blit. The
// gradient stops at the returned row and fills below it with the horizon
// colour; without a panorama that row is the screen's bottom.
int  skybox_begin(const Camera *cam, const LightConfig *light, color_t horizon, SkyBandPlan *plan);
void skybox_draw(const SkyBandPlan *plan);

// The sky's work in the last frame it was drawn (sky_draw)
typedef struct {
    int      fills;      // gradient rectangles
    int      uploads;    // texture loads (panorama pieces)
    int      blits;      // texture rectangles
    int      tluts;      // palette loads
    uint32_t texels;     // texels loaded
    uint32_t bytes;      // bytes loaded into TMEM (pieces and palette)
    int      haze;       // 0..255 (sky_haze)
} SkyStats;
const SkyStats *sky_stats(void);
void sky_stats_begin(void);         // sky_draw(), each frame
void sky_stats_add_fills(int n);

#endif
