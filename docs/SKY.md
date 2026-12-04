# Sky, Panorama and Post-Effects

The frame's background and its full-screen passes (ROADMAP_v2 Phase 3 S9): the gradient sky, a 360-degree panorama band over it that turns with the camera, a colour grade over the 3-D picture, and the scene fade. A bloom pass was looked into and not built (verdict below).

Sources:

| File | What |
|---|---|
| `src/render/atmosphere.c` | `sky_draw()`: the gradient, the ground fill under the band, then the band; the presets' default grade |
| `src/render/skybox.c/.h` | the panorama: loading, the palette tint, the blit; `sky_stats()` |
| `src/render/sky_band.c/.h` | its arithmetic, without rendering dependencies: where the band sits, how it splits into TMEM loads, the fog and light tint (host-tested) |
| `src/render/postfx.c/.h` | the full-screen blended rectangle the grade and the scene fade share |
| `src/render/postfx_grade.c/.h` | the grade presets and the frame's grade (host-tested) |
| `src/scenes/demo_sky.c/.h` | the demo's Panorama and Grade options |
| `src/scenes/bench_sky.c` | Bench = Sky |
| `assets/sky_panorama.png` (+ `.mksprite`) | the panorama, a Blender render (source `assets/blender/sky_panorama.blend`) |
| `tests/host/test_sky.c` | scroll and wrap, piece splitting for every visible row count, the RDP's load and tile limits, folding, haze, tint, the gradient's runs, grade table |

## The frame

```
scene_draw()
  sky_draw(view camera, view light)    PROF_SKY; instead of the colour clear while the sky is on
    gradient strips down to the band's bottom row (all of the screen without a panorama)
    the horizon colour below it
    the panorama band (copy mode)
  rdpq_clear_z()
  on_draw, objects
  postfx_scene_grade()                 the grade, unless the scene draws it itself (deferred)
  on_post_draw                         the demo: particles, then demo_sky_post_draw() = the grade, then the HUD
scene_manager_draw()
  postfx_draw_fade()                   the transition fade, over everything
```

`sky_draw()` takes the pinned per-frame copies of the camera and the light (`scene_view_camera()` / `scene_view_light()`, D35), like every renderer. None of the sky or post-effect code is in the hot text or the hot data: it draws once per frame, outside the render path's loops, and `sky_draw()` is timed as a whole by `PROF_SKY`.

## Use it in your scene

The sky, the fog, the panorama and the grade are global engine state, not a scene's: the atmosphere module holds the gradient and the fog ([LIGHTING.md](LIGHTING.md)), the skybox module the panorama, `postfx_grade.c` the grade. A scene does not draw the sky itself: `scene_draw()` draws it as the frame's background whenever the sky is on (`sky_covers_screen()`), with the panorama over the gradient when one is loaded, and draws the grade after the scene's objects. A scene turns what it wants on in `on_init` and leaves it: since Wave 5 every `scene_init()` puts the gradient, the fog, the grade and its deferral back to the game's defaults before the next scene starts, unless that scene inherits them ([SCENE_SYSTEM.md](SCENE_SYSTEM.md#what-a-scene-starts-from)). The panorama: leave it loaded: the scene manager unloads it after the scene's `on_cleanup` and, on a switch to another scene, the memory is back before the next scene's `on_init` (on a soft reset or a switch of a scene to itself, a frame or two later); a next scene that sets `SCENE_INHERIT_PANORAMA` keeps it instead. Calling `skybox_unload()` yourself in `on_cleanup` is allowed (the Showcase does, so its `SHOW_HEAP` row counts the image) and changes nothing for the memory; a next scene cannot inherit an image unloaded that way.

```c
#include <libdragon.h>
#include "../scene/scene.h"
#include "../render/atmosphere.h"
#include "../render/skybox.h"
#include "../render/postfx.h"
#include "../render/particle.h"

static void my_init(Scene *scene) {
    atmosphere_apply_preset(ATMOSPHERE_SUNSET);              // the sky's gradient and the fog, both on
    const AtmospherePreset *ap = atmosphere_get_preset(ATMOSPHERE_SUNSET);
    scene->bg_color = ap->bg_color;                          // the clear colour, should the sky go off
    if (!skybox_load("rom:/sky_panorama.sprite"))            // ~40 KB of heap; a missing file asserts
        debugf("panorama: not CI4, or past the RDP's limits\n");
    grade_set((GradeId)ap->grade);                           // Warm for Sunset: ~1.6 ms of RDP per frame
    grade_set_deferred(true);                                // this scene draws particles in its post-draw
}

static void my_post_draw(Scene *scene) {
    (void)scene;
    particle_draw(scene_view_camera());
    postfx_draw_grade();                                     // over the particles, under the HUD and menus
}

static void my_cleanup(Scene *scene) {
    (void)scene;
    // nothing: the scene manager unloads the panorama after this cleanup, and
    // the next scene_init() puts the sky, the fog and the grade back (F23)
}
```

- **Draw order.** The frame is the table above: the sky first (it replaces the colour clear), the scene's `on_draw` and objects, the grade, then `on_post_draw`. A scene whose post-draw draws no 3-D content leaves the grade to `scene_draw()`: no `grade_set_deferred()`, no `postfx_draw_grade()`.
- **The panorama needs the sky on.** `skybox_load()` alone draws nothing while the sky is off; every preset turns the sky on. The band follows the frame's camera, fades into the fog by the fog's far distance and is tinted by the scene's sun and ambient light (below): nothing to call per frame.
- **A gradient of your own** instead of a preset's: up to `SKY_MAX_BANDS` (5) colours, top to bottom; the last is the horizon colour, which the ground fill and the panorama's haze entry take.

  ```c
  static const SkyConfig my_sky = {
      .enabled = true, .band_count = 3,
      .band_colors = { {0x30, 0x50, 0xA0, 0xFF}, {0x80, 0xA0, 0xD0, 0xFF}, {0xD0, 0xD8, 0xE0, 0xFF} },
  };
  // on_init: atmosphere_set_sky_config(&my_sky);
  ```
- **Any grade colour**: `grade_set_color(RGBA32(r, g, b, strength))` instead of a preset; alpha 0 draws no pass at all.
- **Memory and time.** The panorama holds ~40 KB of heap while loaded and, on the Analogue 3D, raises `sky_draw()` from 198 µs (the gradient alone) to 230 µs, 255 µs since one-row frames are drawn in 1-cycle mode, and the RDP's time by 0.27 ms ([BENCHMARKS.md](BENCHMARKS.md), "Phase 3 · S9"); each grade or fade pass costs ~1.6 ms of RDP time. The limits and the presets' values are in [CONFIG.md](CONFIG.md#atmosphere-sky-colour-grade-srcrender).

## The gradient

Unchanged in look: 4-pixel strips whose colours interpolate the `SkyConfig` bands. Strips whose colours are the same once truncated to the 16-bit framebuffer's 5 bits per channel (what rdpq's `SET_FILL_COLOR` does) are now one rectangle, which gives the same pixels from fewer commands (Clear Day: 28 rectangles instead of 60; `sky_gradient_runs()` in `sky_band.c`, host-tested). With a panorama the strips stop at the band's bottom row and one rectangle in the horizon colour (the gradient's last band) fills the rest.

## The panorama band

A strip of scenery (mountains, clouds, trees) 1280 texels round, drawn 1:1 in copy mode, its horizon on the camera's horizon:

- **Yaw.** The screen's centre column shows texel `yaw / 2π × 1280` (yaw 0 looking down −Z, increasing to the right, `atan2(dx, −dz)` of the view direction). 1280 texels for 360 degrees is 2π × 204: at the engine's 60-degree field of view (a focal length of 207.8 pixels) the band turns 2 % slower than the scenery in front of it, which reads as distance, and 1280 is a multiple of every piece width.
- **Pitch.** The horizon is at `y = 120 + 207.8 × tan(elevation)`; the band hangs from it, its bottom 8 rows below. Looking down far enough puts the band above the screen (the whole screen is then ground colour); looking up, below it (all gradient). Roll does not exist in the engine's cameras.
- **Pieces.** TMEM holds 2 KB of a CI4 image beside its palette: 64 rows × 64 texels. The visible 320+ texels are loaded and drawn in pieces at most that wide. Pieces end at multiples of the piece width (and at the 360-degree seam), so every load fits whatever the scroll, and each loads only the TMEM lines it shows: 6 pieces for the full 64 rows, fewer when the band is partly off the screen. With few rows visible TMEM would take wider pieces than the RDP can address, so a piece is also at most 1024 texels (tile and texture rectangle coordinates stop at 1023) and 511 TMEM lines per row (`SET_TILE`'s 9-bit pitch: one RGBA16 row of 2048 texels would wrap it to 0).
- **Loads by hand.** `skybox_draw()` sets the texture image and both tiles once and then issues one `LOAD_TILE`, one `SET_TILE_SIZE` and one texture rectangle per piece, instead of `rdpq_tex_upload_sub()` per piece. That is fewer commands and less CPU per piece, and it keeps the drawing tile's coordinates at 0..piece width: `rdpq_tex_upload_sub()` keeps them in the whole image's space, and tile coordinates stop at 1023 (a 1280-texel image asserts). A 4-bit image loads as 8-bit (`LOAD_TILE` has no 4-bit mode), as libdragon does. The loads go through `rdpq_load_tile_fx()`: the hardware takes inclusive ends up to 1023, while `rdpq_load_tile()` asserts on an exclusive end of 1024, which the last piece of a 1024-wide stored image has. The loads, the tiles and the rectangles come from `sky_piece_load()`, `sky_plan_pitch()` and `sky_piece_rect()` (`sky_band.c`), which the host tests check against these limits, and every texel each rectangle addresses against its tile, for every visible row count at both screen edges.
- **Folding.** The RDP's texture image is at most 1024 texels wide (and tall) in the load format. A CI4 image loads as 8-bit, so 1280 CI4 texels are 640 and fit; a 1280-texel CI8 or RGBA16 image does not, and is stored as columns stacked top to bottom (`skybox_set_surface(..., columns)`; Bench = Sky's CI8 and RGBA16 copies are two 640-texel columns). No piece crosses a column.
- **Transparency.** Copy mode with the alpha compare skips texels whose alpha bit is clear: palette entry 0 is transparent, so the gradient shows through above the scenery.
- **One row on screen.** When the horizon crosses the top or bottom edge so that exactly one row of the band is visible, that frame draws the band in 1-cycle mode (point-sampled, undithered: the same pixels) instead of copy mode. The RDP draws a one-row copy-mode rectangle correctly, but libdragon's validator counts a copy-mode rectangle's height one row short (`rdpq_debug.c` widens only its width for copy mode's inclusive bounds) and reported every piece as reading texel row −1, hundreds of errors in a showcase run. The host tests model each rectangle both as the RDP reads it and as the validator computes it (`rect_texels()` in `tests/host/test_sky.c`), for every visible row count at both edges.

### Fog: the band fades into the horizon colour

A fog-coloured sky with sharp mountains in it looks wrong, so the band is faded towards the horizon colour (the gradient's last band, which the presets set to their fog colour) as the fog gets denser. The fog's far distance says how dense:

| Fog | Band |
|---|---|
| off, or far ≥ 1400 (Clear Day's) | its own colours |
| far between 1400 and 350 | linearly faded: haze = (1400 − far) / 1050 |
| far ≤ 350 (Dense Fog's) | not drawn: the ground fill alone |

1400 and 350 are the defaults (`SKY_HAZE_CLEAR_FAR_DEFAULT`, `SKY_HAZE_HIDDEN_FAR_DEFAULT`), sized for the demo's world; a game with a larger or smaller world sets its own range once with `sky_haze_set_range(clear_far, hidden_far)`, in `main()` before its first scene so that every scene starts from it (each `scene_init()` puts the range back to that default; [LIGHTING.md](LIGHTING.md#the-panoramas-haze-range)).

The fade is a palette rewrite, not a pass: each palette entry is multiplied by the light (the scene's sun and ambient against Clear Day's, at most 1: a Night band is dark) and moved `haze` of the way to the horizon colour. Entry 1 is the **haze entry**: it is always exactly the horizon colour, so the band's bottom rows meet the ground fill and the far floor without a seam in any atmosphere. The palette is rewritten only when the fog, the light or the horizon colour changes, into the next slot of a ring of `ENGINE_FB_COUNT + 1` (four: a frame still queued for the RDP keeps reading the palette it was recorded with, and each such frame holds a framebuffer), and loaded with the band each frame. Every preset has fog, so the presets show the band: Clear Day in its own colours, Sunset 19 % faded, Overcast and Night 38 %, Dusk 48 %, Foggy 76 %, Dense Fog not at all; each under its own light (Night's band is dark blue).

The panorama does not use the RDP's fog (it is drawn in copy mode, which has no fog, and is at infinity anyway).

### Memory and the TMEM

The demo loads the panorama only while the sky is on and the Panorama option is On, and frees it as soon as either goes off: 40,960 bytes of pixels, the sprite header and a 128-byte palette ring (the exact figure is in the `skybox:` log line at load). The sprite file is ~3.5 KB in the ROM (mksprite compresses it).

The blit is a TMEM client: after `sky_draw()` TMEM holds the last piece and the tinted palette ([TEXTURES.md](TEXTURES.md), "Other TMEM clients").

## Panorama contract

What an artist's panorama must be. `skybox_load()` returns false for a file that is not CI4, and for one that does not fit the RDP's limits (a debug build asserts on those first; a missing file stops at libdragon's own assertion); the rest of the table is for the picture to look right:

| Rule | Value | Why |
|---|---|---|
| Size | **1280 × 64** texels | 1280 = 360 degrees at the engine's field of view (above); 64 rows is what one piece of TMEM holds at 64 texels wide (any height from 1 to 64 loads; the format table below has the costs) |
| Format | **CI4**: a 4-bit indexed PNG with a 16-entry palette, and `assets/<name>.mksprite` = `--format CI4` | 40 KB of RAM, half the pieces of CI8 or RGBA16 (decision table below) |
| Palette entry 0 | transparent (the PNG's tRNS for entry 0) | the gradient shows through; copy mode skips texels with the alpha bit clear |
| Palette entry 1 | the horizon haze: any colour in the PNG, replaced at run time by the sky's horizon colour | the band's bottom meets the ground fill in every atmosphere |
| Other entries | opaque, painted for daylight (Clear Day's light) | the tint dims them for darker presets; partial transparency does not exist in copy mode |
| Seam | column 1279 continues into column 0 | the band wraps; paint with periodic shapes or check a wrapped preview |
| Horizon | **row 56**: the bottom 8 rows are below the horizon (the last row is ~2.2 degrees under it) | when the camera looks slightly down, the ground fill starts under the band instead of a gap |
| Bottom rows | rows 60–63 all haze (entry 1); the rows above them either end the scenery as a silhouette at the horizon row (the demo's panorama) or dither it into haze, getting hazier row by row (no scenery texels under an all-haze row; a regular two-colour dither shows as dots) | the band ends in the exact ground colour; scenery under a haze row shows as a line of dots on the ground fill |
| Top rows | entry 0 (transparent) above the scenery and clouds | the gradient is the sky |

`assets/sky_panorama.png` is a Blender render made to the contract (source `assets/blender/sky_panorama.blend`): an equirectangular render of a ring of mountains, hills, a tree line and clouds around the camera, quantized to 16 colours with all of them used, entry 0 transparent and entry 1 the haze (192, 216, 232). It is seamless by construction (a ring has no ends: columns 1279 and 0 differ in 9 of 64 rows, neighbouring columns anywhere in 8 on average); the clouds start at row 9, the scenery stands on the ground as a clean silhouette down to the horizon row (56), and rows 57–63 are haze. An earlier version dithered the scenery into the haze over the last rows: with two colours that reads as a row of dots on the console, so the render does not dither. To make another: render a 360-degree equirectangular strip at 1280 × 64 around the horizon with the horizon at row 56, quantize to 16 colours with entries 0 and 1 reserved, and check it in the demo (Environ → Sky On or a preset, Panorama On) turning a full circle and under each fog preset. A first placeholder made by a script (periodic functions) was replaced by this render.

## Format and size decision

Bench = Sky draws the same panorama in five forms (below). CPU is `PROF_SKY` (all of `sky_draw()`) **in ares** (debug build with the Blender panorama, 2026-12-02, `build/wt/s9-ares/sky4.log` of the stage's run), on the empty scene / over 16 pillars; ares runs this engine's CPU work ~1.8× slower than the A3D (the same build's update and draw times against the Phase 3 start reference), so expect roughly half on the console. ares does not time the RDP: the RDP column is an estimate from the RDP's rates (copy mode 4 pixels per clock, `LOAD_TILE` ~8 bytes per clock, a sync per piece), to be replaced by the A3D's `rdp_busy_ms` against the gradient step.

| Variant | Pieces per frame | TMEM bytes per frame | Image RAM | `sky_us` ares (0 / 16 pillars) | Over the gradient | RDP over the gradient (estimate) | Look |
|---|---|---|---|---|---|---|---|
| gradient alone | 0 | 0 | 0 | 311 / 310 | — | — | 28 fill rectangles (60 before merging) |
| **CI4 1:1, 64 rows** | 6 | 10,753 | 40,960 | 378 / 379 | **+68 µs** | ~0.1–0.15 ms | clouds, peaks, trees; tinted by fog and light |
| CI8 1:1 (two columns) | 11 | 20,961 | 81,920 | 429 / 434 | +121 µs | ~0.15–0.2 ms | the same with 16 colours; room for 256 |
| RGBA16 1:1 (two columns) | 11 | 41,347 | 163,840 | 403 / 409 | +96 µs | ~0.2–0.25 ms | no palette: no fog fade, no light tint |
| CI4 1:1, bottom 32 rows | 3.5 | 5,393 | 20,480 | 343 / 351 | +37 µs | ~0.05–0.1 ms | mountains without clouds |
| CI4 640 × 32 at 2× (1-cycle) | 2.3 | 2,839 | 10,240 | 344 / 353 | +38 µs | ~0.35 ms (1 pixel per clock) | blocky, half the detail |

**Chosen: CI4, 1:1 in copy mode, 1280 × 64.** It is the only form with full detail, a palette (so the fog fade and the light tint are free), and half the pieces and RAM of CI8. The 32-row band costs about half the CPU but loses the clouds; the 2× band saves RAM but looks blocky and costs RDP time copy mode does not. CI8 and RGBA16 buy nothing for a 16-colour image. The panorama's cost over the gradient is ~68 µs of CPU in ares and was estimated at 0.1–0.15 ms of RDP time; with the gradient, `sky_draw()` is ~0.38 ms in ares. **On the Analogue 3D** (BENCHMARKS.md, "Phase 3 · S9"): `sky_draw()` 230 µs with the panorama against 198 µs for the gradient (+32 µs; 255 µs since one-row frames are drawn in 1-cycle mode, "One row on screen" above), and +0.27 ms of RDP time; the target was 0.3 ms of CPU. (The first run, with the script placeholder and the loads before the RDP-limit fixes, measured 326 µs for the gradient and +54 µs for the band; the pieces and texels are the same, the difference is within what ares moves between builds.)

Before the loads were done by hand, `rdpq_tex_upload()` of a sub-surface per piece cost +180 µs (ares) for the same six pieces; merging the gradient's strips (60 → 28 rectangles) did not move `sky_us` measurably in ares.

## Colour grade

One full-screen rectangle in 1-cycle mode with the blender's lerp, `pixel × (1 − a) + tint × a`, after the 3-D picture and before the HUD. The RDP blender cannot multiply by a colour per channel in one pass, so a grade is a pull towards a colour, kept weak: the lerp lifts the blacks towards the tint as much as it moves the whites.

| Grade | Tint (RGB) | Strength (a) | Auto picks it for |
|---|---|---|---|
| Off | — | 0 (no pass) | Clear Day, Foggy, Dense Fog, Custom |
| Warm | FF 90 30 | 0x28 (16 %) | Sunset |
| Cool | 30 70 FF | 0x28 (16 %) | Overcast |
| Dusk | A0 40 90 | 0x38 (22 %) | Dusk |
| Night | 20 30 70 | 0x30 (19 %) | Night |

Environ → **Grade**: Auto (the atmosphere preset's, `AtmospherePreset.grade`), Off, Warm, Cool, Dusk, Night. **The default is Off**: a grade is opt-in, because it costs a fill layer of RDP time (below); Auto is the choice that follows the presets.

**Who draws it.** `scene_draw()` draws the grade after the objects, before `on_post_draw`, unless the scene has 3-D content in its post-draw and draws the grade itself (`grade_set_deferred(true)`): the demo draws its particles there, so `demo_sky_post_draw()` grades after them. The benchmark draws none (its grade is Off; Bench = Sky sets one per step).

**The scene fade** is the same rectangle (`postfx_draw_fade()`, black or white at the transition's alpha) instead of two full-screen triangles: the same pixels, less CPU (no triangle set-up), and one `fill_rects` instead of two `tris_ui`.

**Cost.** RDP: the rectangle reads and writes every pixel, which is exactly one layer of Bench = Fillrate: **1.63 ms of RDP time on the A3D** (Phase 3 start reference: 1 layer 2.07 ms, 2 layers 3.69 ms, 4 layers 6.95 ms; the same commands). The stage's target was 1 ms for each; no one-pass blended rectangle can meet it at 320 × 240 (76,800 read-modify-write pixels at the RDP's one pixel per clock in 1-cycle mode are 1.23 ms before any overhead), so **~1.6 ms per pass is the accepted cost** of the grade and of the fade, and why the grade is off by default. The fade only runs during scene transitions (it did before, with the same cost). For the grade, the options are: keep it (it costs what a fill layer costs; the engine is CPU-bound, so most scenes have the RDP time), or grade for free by tinting what is drawn instead of the picture: the light colours, the fog colour, the sky bands and the panorama's palette are each one colour the CPU already passes to the RDP, so a grade applied to them costs nothing per pixel (a follow-up; it cannot grade textures or the HUD differently). CPU: 8–15 µs per pass in ares (Bench = Sky's `postfx_us`).

## Bloom: no-go (spike)

Bloom on the N64 means: copy the bright parts of the finished frame into a small surface, blur it, and add it back over the frame. Each part was costed against measured numbers:

| Step | How | Cost (A3D, estimated from measured rates) |
|---|---|---|
| Downsample the frame to 80 × 60 | the framebuffer as a texture (it is in RDRAM once the 3-D is drawn), 1-cycle scaled rectangles with bilinear filtering; 320 × 6 rows of RGBA16 per load: 40 loads | ~0.6 ms RDP (153 KB through `LOAD_TILE`), ~0.2 ms CPU (40 loads + rectangles at ~5 µs) |
| Bright pass | the combiner, `(TEX − threshold) × gain` in 2-cycle mode | free in the same pass, but the combiner's intermediate wraps rather than clamps for some inputs: needs tuning on hardware |
| Blur | two offset bilinear passes over 80 × 60 | ~0.1 ms RDP |
| Add back | a full-screen scaled rectangle from the 80 × 60 surface (3 loads) | one fill layer: **~1.6–2 ms RDP** |
| **Total** | | **~2.5–3 ms RDP, ~0.3–0.5 ms CPU, 19 KB of surfaces** |

Why no-go rather than "expensive":

1. **The add does not saturate.** The RDP blender's additive mode wraps above 1.0 (libdragon's `rdpq_mode.h`; [PARTICLES.md](PARTICLES.md) shows it as dark pixels in bright clusters). Bloom adds light exactly where the picture is already brightest, so the wrap would show on every highlight. The one blend that is safe is the lerp the grade uses, which mixes the blur in rather than adding it: a soft "glow haze" that also dims the highlights, not bloom.
2. **16-bit colour.** A blurred 5-bit-per-channel image bands visibly, and the VI's dither adds noise on top.
3. **The budget.** ~3 ms of RDP is 18 % of a 60 FPS frame for an effect that would look like haze; the grade alone is 1.6 ms.

The effect players read as bloom on this hardware is **glow sprites**: an additive soft disc billboarded at each light source, the sun or a torch, faded with distance and occluded by a Z-read. One sprite is a textured rectangle the size of the glow (~20–30 µs CPU, RDP proportional to its area, a few hundred µs for a large one), and the wrap is under control because the sprite's own alpha scales what it adds. That is a particle/billboard feature (Phase 3 S7's territory), not a post-effect: **go there, no-go here**.

## Bench = Sky

`make BENCH=1 BENCH_KIND=SKY` (Debug → Bench = Sky). Not in All: the benchmark's own sky stays off, so no other kind draws the panorama or a grade. 16 steps: 8 variants on an empty scene, then the same 8 over 16 pillars. The camera is lowered (elevation 0.14) so the band is on screen, from y ≈ 34 to 98; the sky has Clear Day's gradient without fog.

| Variant | param | What it draws |
|---|---|---|
| gradient | 0, 16 | the gradient alone (the baseline) |
| ci4 | 1000, 1016 | + the panorama, CI4 1:1 in copy mode (the demo's) |
| ci4+grade | 2000, 2016 | + the Dusk grade |
| fade50 | 3000, 3016 | the gradient and the scene fade's rectangle at 50 % |
| ci8 | 4000, 4016 | the panorama as CI8 (two columns) |
| rgba16 | 5000, 5016 | as RGBA16 (two columns, no palette, no tint) |
| ci4_rows32 | 6000, 6016 | its bottom 32 rows only |
| ci4_x2 | 7000, 7016 | a 640 × 32 copy drawn at 2× in 1-cycle mode |

Each step prints the usual `BENCH` rows (the RDP time is `rdp_busy_ms`: compare a variant with the gradient step of the same object count) and one `BENCH_SKY` row:

```
BENCH_SKY,kind,step,param,variant,sky_us,sky_peak_us,fills,uploads,blits,tluts,texels,tmem_bytes,haze,postfx_passes,postfx_us,image_bytes
```

`sky_us` / `sky_peak_us` are `PROF_SKY` (all of `sky_draw()`: gradient, ground fill, band), the counts are per frame (`sky_stats()`), `postfx_*` the grade or fade rectangles, `image_bytes` the pixels of the image drawn.

## Demo

Environ tab, after Sky: **Panorama** (On/Off, default On; greyed out while the sky is off) and **Grade** (Auto/Off/Warm/Cool/Dusk/Night, default Off). The default demo has the sky off and the grade off, so it draws neither and holds no panorama in memory; choosing a preset turns the sky on, and with it the panorama. `demo_sky.c` keeps the calls in `demo_scene.c` to one per callback (and `demo_sky_apply()` at the end of `demo_init()`, so the first frame already shows both options); the scene manager unloads the panorama after `demo_cleanup` and the next `scene_init()` turns the grade off (F23), so no other scene inherits them.

## API

```c
// skybox.h
bool skybox_load(const char *path);          // CI4 under the contract; replaces the current one
void skybox_set_surface(const surface_t *surf, const uint16_t *palette, int colors,
                        int scale, int below, int columns);   // a caller-owned image (benchmarks)
void skybox_unload(void);                    // freed once the RDP is done with it
bool skybox_active(void);
int  skybox_heap_bytes(void);
const SkyStats *sky_stats(void);             // the last drawn frame: fills, uploads, blits, tluts, texels, bytes, haze

// postfx_grade.h / postfx.h
void grade_set(GradeId id);  void grade_set_color(color_t tint);   // alpha 0: no pass
GradeId grade_resolve(int choice, int preset_grade);               // Auto -> the preset's
void grade_set_deferred(bool deferred);      // the scene draws the grade itself
void postfx_draw_grade(void);  void postfx_draw_fade(color_t c);
PostfxStats postfx_stats_take(void);         // passes and CPU time since the last take
```

## Limits

- One panorama at a time, CI4 from a file. A sky with two layers (clouds scrolling over mountains) would be a second band and a second set of loads.
- The band is a cylinder: it does not follow a camera rolling or looking straight up (the gradient covers those).
- `skybox_load()` reads 16 palette entries: a PNG with a shorter palette makes mksprite write fewer, and the rest are read past the sprite (garbage colours for indices the image does not use). The contract asks for 16.
- The grade and the fade are 1.6 ms of RDP each (above): the accepted cost of a full-screen blended pass.
- The copy-mode blit needs the scissor's left edge at x = 0. That is true today because the sky draws right after the frame's attach, with the full-screen scissor; a scene drawing into a viewport (split screen) would need the band drawn in 1-cycle mode (the scaled path).
- The benchmark scene draws the grade in `scene_draw()`, before its post-draw particles: no benchmark kind combines a grade with particles today. A kind that does should defer the grade as the demo does.
