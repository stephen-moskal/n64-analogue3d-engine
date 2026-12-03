# Animated Point Lights

Point lights that change over time (ROADMAP_v2 Phase 3 S10): a torch's flicker, a slow pulse, a light circling a spot, a light walking a path and back. An animation is a small record (`LightAnim`) that knows its light's base values and its place in its cycle; once per frame the scene's update advances every record and writes the animated fields into `scene->lighting.point_lights[]`. Drawing sees the result through the frame's pinned copy of the lighting (`scene_view_light()`), like any other change to the lights: nothing in the lighting code or the draw loops knows about animation.

## Files

| File | Contents |
|---|---|
| [src/render/light_anim.h](../src/render/light_anim.h) | `LightAnim`, the four constructors, `light_anim_update()`, `light_anim_restore()`, `LightAnimTrack` (animating lights an option owns), the wave and noise helpers |
| [src/render/light_anim.c](../src/render/light_anim.c) | the implementation. No rendering dependencies: compiled into the host tests ([tests/host/test_light_anim.c](../tests/host/test_light_anim.c)) |
| [src/scenes/demo_light_anim.c](../src/scenes/demo_light_anim.c) | the demo's two animated lights and its Light Anim option (a `LightAnimTrack`) |
| [src/scenes/bench_lod.c](../src/scenes/bench_lod.c) | Bench = LOD's light steps: 4 animated lights against the same 4 static |

## Types

| Type | Constructor | What it writes |
|---|---|---|
| `LIGHT_ANIM_FLICKER` | `light_anim_flicker(light, base, min, max, radius_jitter, rate, seed)` | intensity in `[min, max]` from two octaves of value noise (a slow sway and a crackle twice as fast); the radius moves with it by up to ± `radius_jitter` (a fraction, at most 0.5). `rate` is noise points per second: 8–12 looks like fire. `seed` decorrelates flames side by side |
| `LIGHT_ANIM_PULSE` | `light_anim_pulse(light, base, min, max, period)` | intensity from `min` up to `max` and back, a cosine wave, `period` seconds per cycle |
| `LIGHT_ANIM_ORBIT` | `light_anim_orbit(light, base, center, radius, period, start)` | the position on a circle in the XZ plane around `center` (its y is the light's height), `period` seconds per turn, starting `start` turns from +Z (0.25 is +X). `light_anim_turn_of(dx, dz)` gives the start that keeps a light where it is (atan2f: call it when building the record, not per frame) |
| `LIGHT_ANIM_PATH` | `light_anim_path(light, base, point_b, period)` | the position from the base position to `point_b` and back, easing at both ends, `period` seconds per round trip |
| `LIGHT_ANIM_NONE` | (zero record) | the base position, intensity and radius |

Every type leaves the colour and `active` alone, and flicker and pulse leave the position alone: an option that recolours a light or switches it off still works on an animated one. `base` is copied (position, intensity, radius) when the record is built; to rebase an animation on new values, build a new record and copy the old `phase` into it so the motion does not restart (`LightAnimTrack` below does this).

A torch that flickers and a light that circles a point, in a scene's callbacks:

```c
#include "../scene/scene.h"
#include "../render/light_anim.h"

static LightAnim anims[2];

static void my_init(Scene *scene) {
    LightConfig *lc = &scene->lighting;           // scene_init() has reset it: no point lights
    PointLight *lights = lc->point_lights;
    lights[0] = (PointLight){.position = {-250.0f, 120.0f, 0.0f}, .color = {1.0f, 0.6f, 0.25f},
                             .intensity = 1.5f, .radius = 300.0f, .active = true};
    lights[1] = (PointLight){.position = {250.0f, 130.0f, 0.0f}, .color = {0.5f, 0.7f, 1.0f},
                             .intensity = 1.2f, .radius = 260.0f, .active = true};
    lc->point_light_count = 2;

    const float i0 = lights[0].intensity;
    const vec3_t centre = {0.0f, 130.0f, 0.0f};   // the circle's centre; its y is the light's height
    anims[0] = light_anim_flicker(0, &lights[0], 0.6f * i0, 1.15f * i0, 0.06f, 10.0f, 0x70C4u);
    anims[1] = light_anim_orbit(1, &lights[1], centre, 180.0f, 6.0f,
                                light_anim_turn_of(lights[1].position.x - centre.x,
                                                   lights[1].position.z - centre.z));   // start where it is
}

static void my_update(Scene *scene, float dt) {
    LightConfig *lc = &scene->lighting;
    light_anim_update(anims, 2, lc->point_lights, lc->point_light_count, dt);
}

static void my_stop_animation(Scene *scene) {     // e.g. when an option turns the animation off
    LightConfig *lc = &scene->lighting;
    light_anim_restore(anims, 2, lc->point_lights, lc->point_light_count);   // the base values back
}
```

`light_anim_update()` skips a record whose `light` index is outside `[0, light_count)`, and a `dt` of 0, below 0 or NaN advances nothing (the lights are still written). Nothing needs freeing: the records are the scene's, and `scene_init()` resets the lighting at the next init.

## Lights an option owns

A game's options often rewrite the point lights when they change (the demo's `apply_point_lights()` rebuilds both lights from Pt Lights, Pt Color, Pt Intensity and Pt Radius). `LightAnimTrack` animates lights 0..count−1 on top of such an owner:

```c
static LightAnimTrack track;                      // light_anim_track_reset() in init and cleanup
...
light_anim_track_update(&track, lc->point_lights, lc->point_light_count, anim_on, dt, make_anim, NULL);  // after the options
```

It remembers what it last wrote into each light. A light that holds something else was set by its owner since: its values become the base of a new record from `make(i, &light, ctx)`, which keeps the old record's phase, so the motion goes on from where it was. Switched off (or with fewer lights), it puts the base position, intensity and radius back into the lights that still hold what it wrote, and leaves a light its owner rewrote as the owner set it: Off is exactly the options' lights. The owner should rewrite a light whole, as `apply_point_lights()` does: a light with only some fields rewritten takes its other fields as they are, the animated values included, for its new base. Host-tested (`test_track`): Off after On restores the options' lights field by field, an option changing while the lights animate rebases without restarting the motion, an option changing in the frame the animation goes off wins, and the lights going away (count 0) restores what was animated.

## Determinism and frame rate

Each record keeps its place in its cycle as a 32-bit fraction (`phase`, 2^32 = one cycle). A frame advances it by `dt × rate` cycles converted to that fixed point: the float product scaled by 2^32 is exact, so two frames of dt/2 land within one unit (2^-32 of a cycle) of one frame of dt, and the error does not grow, because the place is an integer and the light is a pure function of it. The host test runs two minutes at 60 and at 30 FPS side by side: the phases never differ by more than one unit per 30 FPS frame, the intensities by less than 2·10^-4, the positions by less than 0.01 world units. Uneven frames (10 ms + 23.3 ms against 33.3 ms) agree to 10^-3 in intensity.

There is no `rand()` and no table: the noise is an integer hash of each lattice point (lowbias32), blended with a smoothstep, on a loop of 256 points that wraps with the flicker's cycle without a seam; the waves are a 9th-order polynomial sine on a folded quarter turn (within 4·10^-6 of `sinf`). The same records at the same frame give the same lights on every run and every machine, so a benchmark step or a captured frame can be repeated.

## Cost

The update runs once per frame between the render passes, so its code (~1.1 KB: the update loop with every type in it, one sine, one noise function) is fetched cold from RDRAM every frame and most of its cost is cache misses, not arithmetic. It is written for that: one loop rather than a function per type, shared tails, no libm in the frame path (no `floorf`, `sinf`, `atan2f`). Bench = LOD's last step (variant 8) times it a second time right after the first with no time passing (`anim_warm_us`, the same work with the code and the records in the caches): the difference is the misses. That second call is only in that step, so the animated/static pairs compare a game's frame.

First results, debug ROM in ares (2026-12-02), the four types on four lights: 46–47 µs per frame as it runs (`anim_us`, 40–48 over five runs), 21 µs warm (`anim_warm_us`, step 16; 7–20 in earlier runs); the code is 1,152 B (`light_anim_update` 760, `light_anim_noise` 268, `light_anim_sin` 124). The whole frame: 8.99 against 8.92 ms of CPU for 16 pillars with the lights animated and static (+0.8 %), 16.50 against 16.41 ms for 32 (+0.5 %), within the ±5 % the stage asked for.

**The 20 µs target was missed: 25.4 µs per frame on the Analogue 3D** for the four lights of four types ([BENCHMARKS.md](BENCHMARKS.md), "Phase 3 · S10"; a second call in the same frame takes 7.4 µs, so the rest is cache misses on the cold code). Before the console run it was estimated at 25–28 µs from the ares figure, since cold per-frame code runs about 1.7 times faster on the Analogue 3D than in ares (the update phase of Bench = Mesh: 106 µs against 176). Fewer types cost less: the code of a type that does not run is not fetched (the demo's flicker and orbit skip the pulse and path code). Where the 5 µs matter, the cheaper options are fewer types in a scene or a one-octave flicker.

## Limits

| Limit | Value | What it means |
|---|---|---|
| Point lights | `MAX_POINT_LIGHTS` = 4 (`src/render/lighting.h:12`), per scene | an animation writes one of them ([LIGHTING.md](LIGHTING.md)); any number of `LightAnim` records may exist, but only four lights. The limit is compile-time and sizes the frame's pinned lighting copy: changing it is a cache-layout change ([CONFIG.md](CONFIG.md#lighting-shadows-floor-srcrender)) |
| A record | `LightAnim`, 48 bytes, 16-byte aligned | an array of records on the heap needs `memalign(16, ...)`: newlib's `malloc` aligns to 8 |
| A track | `LightAnimTrack`, 352 bytes | animates lights 0 to `count` − 1 of one `LightConfig`, at most `MAX_POINT_LIGHTS` |
| Types | `LIGHT_ANIM_FLICKER`, `_PULSE`, `_ORBIT`, `_PATH` | a closed list (`LightAnimType`); a new kind of motion is a change to `light_anim.c` |
| What moves | intensity and radius (flicker, pulse), position (orbit, path) | never the colour or `active`; an orbit is a circle in the XZ plane, a path a straight line from the base position to `point_b` and back |
| Flicker | `NOISE_POINTS` = 256 per cycle (`src/render/light_anim.c:12`), two octaves | compile-time; the rate (noise points per second), the range and the seed are per record. The radius jitter is clamped to 0.5 |
| Timing | rates and periods per record, at run time | a period of 0 or below stands still; frame-rate independent (above) |
| Cost | 25.4 µs per frame on the Analogue 3D for four lights of four types (~46 µs in ares) | [Cost](#cost) |

## The demo

With Pt Lights on and **Start → Lighting → Light Anim = On** (default Off), the left pillar's light (the one under the fire and its torch flame) flickers between 0.6 and 1.15 of its intensity with its radius ±6 %, and the right pillar's light circles the cube at radius 180, 10 units above its own height, once every 6 s, starting at its own side. Light Anim = Off puts back exactly what the point-light options made (position, intensity and radius; the colour is never touched).

`demo_light_anim_update()` runs in the demo's update after the options applied the point lights, through a `LightAnimTrack` (above): when Pt Color, Pt Intensity or Pt Radius changes while the lights animate, `apply_point_lights()` rewrites both lights and the animations go on from their new values. The Light Anim row is greyed out while Pt Lights is Off, like the other point-light rows.

## Bench = LOD's light steps

Steps 12–16 of Bench = LOD ([LOD.md](LOD.md#bench--lod)): 16 and 32 pillars under 4 point lights at (±200, 120, ±200), intensity 4, radius 900 (every pillar in range of every light), sun 0.3, ambient 0.1; animated (light 0 flicker 3–5, light 1 pulse 2–6 over 2 s, light 2 orbit of radius 50 over 4 s, light 3 path to (100, 120, 100) over 5 s) and static at the same base values, interleaved (steps 12–15, variants 3 and 4); then the animated lights over 16 pillars with the update timed a second time (step 16, variant 8: `anim_warm_us`). Animation is frame-locked like the camera path (dt = 1/60 per frame). The `BENCH_LOD` row's `anim_us` / `anim_max_us` are the update's time per frame; the `BENCH` rows of the animated and static step at the same count give the whole frame's cost.
