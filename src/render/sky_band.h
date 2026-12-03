#ifndef SKY_BAND_H
#define SKY_BAND_H

/*
 * The sky panorama's arithmetic (Phase 3 S9, docs/SKY.md), without rendering
 * dependencies so the host tests compile it: where the horizon band sits for
 * a view, how it splits into pieces that fit TMEM (across the 360-degree
 * seam), and the palette tint that fades it into the fog. skybox.c draws
 * what these functions plan.
 */

#include <libdragon.h>
#include <stdbool.h>
#include <stdint.h>

// The image contract (docs/SKY.md, "Panorama contract")
#define SKY_PANO_WIDTH        1280   // texels for 360 degrees: ~2*pi*208, the focal length in pixels at 60 deg FOV
#define SKY_PANO_HEIGHT       64     // texels; rows above and below the horizon
#define SKY_PANO_BELOW        8      // rows under the horizon (the bottom row is ~2.2 degrees below it)
#define SKY_PANO_HAZE_INDEX   1      // palette entry drawn as the sky's horizon colour, whatever the tint

#define SKY_MAX_SPANS         24     // pieces per frame (the worst case planned is RGBA16 at 64 rows: 11)
#define SKY_TMEM_BYTES        4096
#define SKY_TMEM_LINE         8      // bytes per TMEM line: a load's rows are padded to it

// The RDP loads from images at most 1024 texels wide and tall (in the load
// format: a 4-bit image loads as 8-bit, so 2048 4-bit texels), and LOAD_TILE
// takes inclusive ends below 1024: a wider panorama is kept as columns of
// `fold` texels stacked top to bottom, and no piece crosses one
#define SKY_LOAD_MAX_WIDTH    1024
// A piece's limits besides TMEM: tile and texture rectangle coordinates stop
// at 1023 (texels of the drawing format), and SET_TILE's line pitch is 9 bits
#define SKY_TILE_MAX_TEXELS   1024
#define SKY_TILE_MAX_LINES    511

// An image as the planner sees it
typedef struct {
    int width, height;     // texels; width a multiple of the TMEM line (16 texels in CI4)
    int bpp;               // 4, 8 or 16
    bool palette;          // CI4 / CI8: the palette takes TMEM's upper half
    int scale;             // screen pixels per texel, both axes: 1 (copy mode) or more (standard mode)
    int below;             // texel rows under the horizon
    int fold;              // texels per stored column (a multiple of the TMEM line); 0: one column
} SkyImageInfo;

// The view: from the camera (sky_view_from_dir)
typedef struct {
    float yaw;             // radians, 0 looking down -Z, increasing to the right
    float pitch_tan;       // tangent of the view direction's elevation (negative looking down)
    float focal;           // pixels per unit of tangent at the screen centre
    int screen_w, screen_h;
} SkyView;

// One piece: texels [ls0, ls1) of rows [t0, t1) go to TMEM, texels [ds0, ds1)
// are drawn from screen x (x is negative by up to scale-1 for the first piece).
// Texel columns are the panorama's (0..width); sky_fold_column() maps them to
// the stored image.
typedef struct {
    int16_t ls0, ls1;
    int16_t ds0, ds1;
    int16_t x;
} SkySpan;

typedef struct {
    int count;             // pieces, 0 when the band is off screen
    int t0, t1;            // texel rows loaded and drawn
    int y;                 // screen y of row t0 (negative by up to scale-1)
    int ground_y;          // first screen row below the band (0..screen_h): the gradient stops there
    int piece;             // texels per piece for these rows (a multiple of the TMEM line)
    bool copy;             // drawn in copy mode: 1:1 and at least two rows (see sky_band_plan)
    SkySpan span[SKY_MAX_SPANS];
} SkyBandPlan;

// The view of a camera looking along (dx, dy, dz) with vertical field of view
// fov_y on a screen_w x screen_h screen (square pixels)
void sky_view_from_dir(float dx, float dy, float dz, float fov_y, int screen_w, int screen_h, SkyView *out);

// Texels per TMEM load for `rows` rows of the image: the widest multiple of
// the TMEM line that fits (TMEM's lower half with a palette), within the tile
// limits above; 0 if not even one line fits
int sky_piece_width(const SkyImageInfo *img, int rows);

// Where the band goes for the view and its pieces, left to right. ground_y is
// set even when the band is off screen (0 above it, screen_h below it).
// A 1:1 band is drawn in copy mode, except when one row of it is on screen:
// libdragon's RDP validator counts a copy-mode rectangle's height one row
// short (rdpq_debug.c widens only its width for copy mode's inclusive
// bounds), so a one-row rectangle reads as starting at t = -1, an error on
// every piece. The RDP draws it right; the one row goes through 1-cycle
// mode instead, which costs nothing visible and keeps the validator usable.
// Returns the piece count.
int sky_band_plan(const SkyImageInfo *img, const SkyView *view, SkyBandPlan *out);

// Panorama column u (0..width) in the stored image: its stored column index
// (the rows it starts at are index*height); *x gets its stored x
int sky_fold_column(const SkyImageInfo *img, int u, int *x);

// One piece's LOAD_TILE rectangle in the stored image, in load texels (a
// 4-bit image loads as 8-bit: two texels to one); ends exclusive
typedef struct {
    int s0, t0, s1, t1;
} SkyLoad;
void sky_piece_load(const SkyImageInfo *img, const SkyBandPlan *plan, const SkySpan *span, SkyLoad *out);

// The tiles' TMEM bytes per row for a plan (its piece width, whole lines)
int sky_plan_pitch(const SkyImageInfo *img, const SkyBandPlan *plan);

// One piece's drawing: the drawing tile's extent (SET_TILE_SIZE from 0,0 to
// tile_s1,tile_t1, exclusive) and the texture rectangle as
// rdpq_texture_rectangle() / _scaled() take it, screen x0,y0..x1,y1
// (exclusive) showing texels s0,t0..s1,t1 (exclusive) of the tile
typedef struct {
    int tile_s1, tile_t1;
    int x0, y0, x1, y1;
    int s0, t0, s1, t1;
} SkyRect;
void sky_piece_rect(const SkyImageInfo *img, const SkyBandPlan *plan, const SkySpan *span, SkyRect *out);

// --- The gradient behind the band ---

#define SKY_STRIP_H          4       // pixels per gradient strip

// A run of gradient strips filled as one rectangle: rows [y0, y1)
typedef struct {
    int16_t y0, y1;
    color_t c;
} SkyRun;

// The gradient's rectangles from the top of a screen_h-tall screen down to
// stop_y: screen_h / SKY_STRIP_H strips whose colours interpolate the bands
// (evenly spaced stops), neighbours of the same 16-bit colour (what rdpq's
// fill colour keeps: 5 bits per channel) merged into one run. `out` holds
// screen_h / SKY_STRIP_H runs. Returns the run count.
int sky_gradient_runs(const color_t *bands, int band_count, int screen_h, int stop_y, SkyRun *out);

// --- Fog and light on the band ---

// The fog's far distances (world units) at which the band shows its own
// colours and at which it is gone in the horizon colour; linear in between.
// The defaults are Clear Day's fog (the light the image is painted for) and
// Dense Fog's, at the demo's world scale (a floor 1,000 units across): a game
// whose world is larger or smaller sets its own with sky_haze_set_range().
#define SKY_HAZE_CLEAR_FAR_DEFAULT   1400.0f
#define SKY_HAZE_HIDDEN_FAR_DEFAULT  350.0f

// The haze range sky_haze() uses, engine-wide until changed (it is not reset
// by a scene switch). False, and the range unchanged, unless
// clear_far > hidden_far >= 0 (debug builds log why).
bool sky_haze_set_range(float clear_far, float hidden_far);
void sky_haze_get_range(float *clear_far, float *hidden_far);

// How far the band is faded towards the horizon colour: 0 its own colours,
// 255 hidden. Without fog, 0.
int sky_haze(bool fog_on, float fog_far);

// The light on the band per channel (0..1): the scene's sun and ambient
// light against the default daylight the image is painted for (Clear Day)
void sky_light_mul(const float sun_color[3], float sun_intensity, const float ambient[3], float out[3]);

// One RGBA5551 colour: times the light, then `haze`/255 of the way to
// `toward`. The alpha bit is kept.
uint16_t sky_tint_rgba16(uint16_t c, const float mul[3], color_t toward, int haze);

// A palette tinted as above, except the haze entry, which becomes `horizon`
// exactly (the colour the gradient fills below the band); haze_index -1: none
void sky_tint_palette(const uint16_t *src, uint16_t *dst, int n, const float mul[3],
                      color_t horizon, int haze, int haze_index);

// RGBA5551 from 8-bit channels, as rdpq packs a fill colour (truncated)
uint16_t sky_pack_rgba16(color_t c);

#endif
