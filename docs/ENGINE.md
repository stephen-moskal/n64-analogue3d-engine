# Engine Core

`src/engine/` holds what every game built on the engine shares: the build constants, hardware bring-up and the frame loop. The game (the demo in `src/main.c`, or a game in a directory of its own such as `examples/minimal/`) only builds its menus and scenes and hands them over.

| File | Role |
|---|---|
| `engine_config.h` | build constants: screen size, framebuffer count, max dt, guard band |
| `engine.c/h` | `engine_init()` / `engine_init_ex()` (hardware and subsystems), `engine_run()` (the frame loop), frame-rate cap, frame pacing (throughput or low latency), display options (VI filter and gamma), shared Z-buffer, presented-frame and input-lag tracking |
| `engine_setup.c/h` | `EngineConfig`: what `engine_init_ex()` sets up, its defaults (`ENGINE_CONFIG(...)`) and range checks (pure, host-tested; [Configuration](#configuration-engineconfig)) |
| `engine_options.c/h` | `engine_options_apply()`: a game's menu options handed to the engine's setters ([MENU_SYSTEM.md](MENU_SYSTEM.md#system-options)) |
| `display_opts.c/h` | the display options' choices, the libdragon preset and VI_CTRL bits of each, and the tracker that follows a change to the VI (pure, host-tested; [DISPLAY.md](DISPLAY.md)) |
| `frame_rate.h` | which frame-rate caps a display rate allows, the frame budget they give, the vblanks a frame should stay on screen (pure, host-tested; [Pacing and time](#pacing-and-time-s62)) |
| `hot.h`, `hot_text.ld` | I-cache placement of the render hot path (`ENGINE_HOT`, `ENGINE_HOT_LOOP` / `_LOOP_ALT` / `_HEAD` / `_FLOOR`) and of the per-draw cold helpers (the warm block), `ENGINE_NOINIT`, and the D-cache colour window for mesh geometry (`ENGINE_GEOMETRY_COLOUR_*`) ([HARDWARE.md](HARDWARE.md)) |
| `hot_data.ld` | D-cache placement of the render path's static data: fixed colours away from the stack (D34) |
| `instance_table.c/h` | the running scene's per-object draw table, 2 KB at a fixed D-cache colour: the block the engine's instance tables (`src/render/instance.h`) lay their entries over ([RENDERING.md](RENDERING.md#drawing-many-objects)) |
| `engine_ld.awk` | builds `build/<variant>/engine.ld` from libdragon's `n64.ld` with both fragments |
| `engine.c` (frame queue) | `engine_set_frame_queue()`, `engine_call_after_rdp()`: each frame recorded into an rspq queue from a pool of up to four (below) |
| `frame_queue.h` | `engine_frame_queue_release()`: frees the frame queues (the scene manager calls it on a scene switch; its wait runs the deferred frees); `engine_frame_serial()` / `engine_frames_ran()`: which frames the RSP has run (debug checks, D43) |
| `util.h` | `ARRAY_LEN()`: an array's element count as an int; does not compile for a pointer |
| `layout_pad.c` | `make LAYOUT_PAD=<bytes>`: unused code that shifts all data, for layout-stability tests. Its counterpart for the heap, `make HEAP_PAD=<bytes>`, is in `engine.c` ([HARDWARE.md](HARDWARE.md)) |

## Using it

The demo's `main()` (`src/main.c`), shortened:

```c
int main(void) {
    snd_set_bank(game_sounds, SOUND_COUNT);  // the game's sounds: engine_init() opens them
    engine_init();                       // display, rdpq, DFS, input, text, audio, atmosphere, Z-buffer

    // the game's own setup: the Start menu, the scene manager, the first scene
    game_menu_init(&start_menu);         // the demo's: options, Debug tab, menu driver (MENU_SYSTEM.md)
    scene_manager_init(&scene_mgr);
    testbed_init(&scene_mgr, &start_menu);
    scene_manager_switch(&scene_mgr, showcase_scene_get(), TRANSITION_CUT, 0);

    engine_run(&(EngineApp){ .scenes = &scene_mgr, .menu = &start_menu, .on_frame = app_frame });
}
```

`EngineApp`:

| Field | Meaning |
|---|---|
| `scenes` | the scene manager the loop updates and draws |
| `menu` | the Start menu; the debug overlay hides while it is open (NULL: never hidden) |
| `on_frame(dt)` | the game's per-frame logic outside scenes, called after the scene update and the debug tooling, before rendering. The game switches scenes there (Debug → Scene, and back to its home scene, the valley or in a `T3D=0` build the Showcase, when a benchmark ends) |

A game of its own starts from the minimal example (`examples/minimal/main.c`, built with `make GAME=examples/minimal`): [GETTING_STARTED.md](GETTING_STARTED.md) reads it with you.

## Configuration (`EngineConfig`)

`engine_init()` brings up everything: audio, the engine's four fonts, the display Bilinear without gamma, no frame-rate cap. A game that wants less, or another state at boot, calls `engine_init_ex()` with an `EngineConfig` (`src/engine/engine_setup.h`, included by `engine.h`) instead. `engine_init()` is `engine_init_ex(&ENGINE_CONFIG_DEFAULT)`: the demo calls it, and its log and memory are what they were before the config existed (Wave 5 WC6, F3).

```c
#include "engine/engine.h"

Scene *my_scene_get(void);                      // your first scene (SCENE_SYSTEM.md)
static SceneManager scenes;

int main(void) {
    engine_init_ex(&ENGINE_CONFIG(.title = "My Game", .audio = false, .fps_limit = 30));
    scene_manager_init(&scenes);
    scene_manager_switch(&scenes, my_scene_get(), TRANSITION_CUT, 0);
    engine_run(&(EngineApp){ .scenes = &scenes });
    return 0;
}
```

`ENGINE_CONFIG(...)` is the default with the fields you name changed (a compound literal, like `SCENE_OBJECT(...)`); for a static config, `static const EngineConfig cfg = { ENGINE_CONFIG_DEFAULT_FIELDS, .audio = false };`. Do not fill an `EngineConfig` field by field from zero: zero is no audio, no fonts and VI filter Off.

| Field | Default | What it sets up | Cost or saving (measured in ares, debug build, the minimal example) |
|---|---|---|---|
| `title` | `NULL` | one log line with the game's name when the engine starts (debug builds); the engine's own banner at the top of `engine_run()` names the engine and the build either way | none |
| `audio` | `true` | libdragon's audio and mixer (`snd_init()`): the output buffers, the mixer's channels, and the registered bank's effects opened. `false`: none of it; `snd_update()` returns at once and every `snd_play()`, `snd_music_play()`, volume and stop call is a silent no-op; `snd_set_bank()` registers without loading | off saves 14.5 KB of heap (no bank; a bank adds its open effects) and the mix's RSP time (0.08 ms of `audio` per frame in ares with nothing playing). The audio code stays linked: it saves no ROM |
| `sound_bank`, `sound_count` | `NULL`, 0 | registers a bank before the audio starts, as `snd_set_bank()` before `engine_init_ex()` does ([AUDIO.md](AUDIO.md#the-sound-bank)); the table must have static storage. `NULL` leaves the registration as it is | the bank's effects, opened at boot |
| `fonts` | `ENGINE_FONTS_ALL` | `ENGINE_FONTS_DEBUG`: `FONT_DEBUG_MONO` and `FONT_DEBUG_VAR`, libdragon's built-in outlined fonts (no ROM file), for text drawn straight to the screen. `ENGINE_FONTS_UI`: `FONT_UI_MONO` and `FONT_UI_VAR` from `rom:/fonts/monogram.font64` and `at01.font64`, which the menu, HUD panels, the text box and the debug overlay draw with. `ENGINE_FONTS_NONE`: neither | leaving out the debug pair saves 2.1 KB of heap, the UI pair 5.1 KB; the UI pair's two files (about 2 KB) stay in every game's ROM either way. Text in a font that is not loaded is not drawn (debug builds log it once); the debug overlay draws nothing without `FONT_UI_MONO`; the text box falls back to `FONT_UI_VAR` and draws nothing without it. A UI font file missing from the ROM is logged and left out, never an assert |
| `vi_filter`, `gamma` | `DISPLAY_FILTER_DEFAULT` (Bilinear), `DISPLAY_GAMMA_DEFAULT` (Off) | the display's state at boot, handed to `display_init()`; `engine_set_vi_filter()` and `engine_set_gamma()` change it later ([DISPLAY.md](DISPLAY.md)) | none |
| `fps_limit` | 0 | the frame-rate cap at boot, as `engine_set_fps_limit()` takes it: 0 (the display's rate) or a divisor of the display's rate; another value is refused and logged, and the game runs uncapped | none |

**Boot values and a game's options.** `vi_filter`, `gamma` and `fps_limit` hold until something changes them. A game whose Start menu offers these settings changes them at its first scene update: `menu_driver_begin()` marks every option changed and `engine_options_apply()` applies the table's defaults. Keep each option's default equal to the boot value in the config (the minimal example's Frame Rate starts on 60, its config sets no cap), or use the config fields only in a game without those options.

**Checks.** `engine_config_check()` brings every field into range before anything starts, and `engine_init_ex()` logs each correction (debug builds): a filter or gamma that is not one of the enums becomes the default, font bits beyond `ENGINE_FONTS_ALL` are dropped, a bank without rows or rows without a bank register nothing, a negative cap is 0. `engine_config()` returns the config the engine runs with.

**Not configurable, and why.** The resolution, colour depth and framebuffer count stay build constants (`engine_config.h`): the pinned render code folds them into its per-vertex arithmetic, and much of the UI is laid out in 320×240 pixels ([CONFIG.md](CONFIG.md#the-screen-resolution)). The number of players polled is not offered: libdragon's joypad module reads all four ports at every vblank whatever the engine does with them, and the engine's per-port work is a few microseconds. Frame pacing, the controller read's sync, rumble and the frame queue have setters that cost nothing to call after `engine_init_ex()` (`engine_set_pacing()`, `input_set_sync()`, `input_rumble_enable()`, [CONFIG.md](CONFIG.md#runtime-options)). The engine's debug tooling (the Debug tab's code, the overlay pages, the testbed) is linked into every ROM, release builds included, because the frame loop calls it; a game that never calls `debug_menu_init()` never shows it (a release build compiles out its asserts, logs, the profiler and the RDP validator).

**What a game's ROM holds** (`make GAME=examples/minimal`, release): 400 KB of ROM and 596 KB of static RAM, against the demo's 976 KB and 988 KB with Tiny3D (its default) and 704 KB and 868 KB without it (`T3D=0`) (`tools/rom_budget.py` in CI, 2026-12-06). Heap after boot, measured in ares with 8 MB of RDRAM (the Expansion Pak; the Analogue 3D reports 8 MB too): with the example's config (no audio, every font) 773,904 B in use and 6,739 KB free, 429 KB more than the demo with its Showcase loaded (913,920 B in use, 6,310 KB free). On a 4 MB console the heap is 4,096 KB smaller, the static RAM and the heap in use the same: about 2,644 KB free for the example and 2,214 KB for the demo (derived: the measured heap total minus 4,194,304 B, minus the measured use; not run on a 4 MB machine).

## Build constants (`engine_config.h`)

| Constant | Value | Used by |
|---|---|---|
| `ENGINE_SCREEN_W`, `ENGINE_SCREEN_H` | 320, 240 | display, Z-buffer, viewport maps in mesh/floor/shadow/particle, sky strips, camera aspect, full-screen fades |
| `ENGINE_FB_COUNT` | 3 | display (triple buffering), memory stats |
| `ENGINE_RDP_SETTLE` | 1 | `engine_rdp_settle()`: the RSP's wait after a `SYNC_FULL` inside a frame (below, D48). 0 only in the control build of the tour's Dialog Soak (`make TOUR=1 RDP_SETTLE=0`) |
| `ENGINE_MAX_DT` | 0.1 s | the loop caps dt so a stall never becomes one huge physics step |
| `ENGINE_GUARD_MARGIN` and `ENGINE_GUARD_X/Y_MIN/MAX` | 1024 px beyond each screen edge | triangles with a vertex outside are dropped or clipped: further out the RDP's fixed-point edge maths overflows |

They are compile-time constants, so the render loops fold them exactly like the literals they replaced (S6.1 left the hot-text block byte-for-byte the same size). Before S6.1 (defect D9) they were copied as literals into nine files.

## The frame

```
engine_run():
  dt = display_get_delta_time() (capped at ENGINE_MAX_DT)
  publish last frame's profiler / frame-time / stats, start this frame's
  pacing: LOW_LATENCY waits until the last frame is on screen (profiler: pace)
  audio (poll point: before display_get)
  display options: a change goes to display_change(); a pending one is checked in VI_CTRL
  display_get()                             wait for a free framebuffer (profiler: wait_display)
  audio (default poll point: right after display_get; AUDIO.md)
  input_poll(dt)                            the controllers as of this vblank (profiler: wait_input, input)
  scene_manager_update(dt)                  scene on_update: logic on this frame's actions, camera, collision
  debug_menu_update(), testbed_update()     Debug tab, Reset Soak, Menu Sweep
  CSV dump if requested
  app->on_frame(dt)                         game logic (scene switches)
  reset peaks if requested
  input_end_frame(dt)                       rumble changes out to the pads
  rdpq_attach(fb, zbuf)                     (a requested one-frame RDP capture starts just before)
  frame queue: start recording              in a queue the RSP has finished (waits only if all four are in flight)
  scene_manager_draw(); overlay; testbed status
  frame queue: stop, run it, syncpoint      calls deferred with engine_call_after_rdp go out here;
                                            libdragon's deferred calls are polled
  rdpq_detach_show()
  audio (poll point: after present)
```

## Frame queue (Phase 3 S2, D38)

The frame's drawing is recorded into an rspq queue (libdragon's `rspq_queue_*`, preview API) and handed to the RSP in one command at the end of the frame, so the CPU records frame N+1 while the RSP and RDP finish frame N. The queues come from a pool of four: each frame takes the lowest-numbered queue the RSP has finished (a syncpoint follows every run), or creates the next one, so only as many queues grow as there are frames in flight, usually two. With all four in flight it waits for the oldest.

- **Why:** after a `SYNC_FULL` the RSP keeps running and keeps writing RDP commands into the RDP's buffer, but it no longer tells the RDP where the buffer ends, so the RDP sees none of them, until the RSP's next RDP buffer switch (the 64 KB buffer is full, or a block with RDP commands of its own runs) or the next `SYNC_FULL`; `rdpq_fence()`, which every `rdpq_clear_z()` and `rspq_wait()` uses, is such a `SYNC_FULL` plus a wait for the RDP to go idle (a libdragon workaround for an RDP hardware bug; [HARDWARE.md](HARDWARE.md), [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md) finding 11). A scene frame starts with the Z clear, so its first command waits until the RDP has finished the frame before. Without the queue the CPU writes into libdragon's ring of two 2 KB buffers and stalls as soon as the ring is full, so at 48–64 pillars it waited 6–9.5 ms per frame for the previous frame's RDP work.
- **Measured (A3D, Bench = All vs S1):** `rsp_wait` 0 in every step; objects 48 40.6 → 60 FPS (CPU 24.6 → 15.4 ms), objects 64 30.6 → 40 FPS, objects 32 CPU −15 %, every mesh and particle step −11 to −26 % (`mesh_tris` per triangle −18 %: no ring-buffer switches, which cleared 2 KB of uncached memory every 20–30 triangles).
- **Memory:** each queue keeps the size of the largest frame it has recorded (about 100 bytes per triangle: ~128 KB at 1,000 triangles). `engine_frame_queue_release()` (`frame_queue.h`) destroys them; the scene manager calls it when it switches to another scene (not on a soft reset), so a heavy scene's queues do not stay allocated. The demo carries ~61 KB of queues (S2b).
- **Latency:** where the CPU now keeps up with the display, frames queue ahead in the triple buffer and each adds a vblank of input lag (Bench = Latency: Classic and Low with a 4–8 ms burn 2.2–2.4 → 2.9–3.0 vblanks; objects 48 2.6 → 2.8–2.9 at 60 instead of 41 FPS), while other steps gain (Bench = UI 2.8–2.9 → 2.0). Latency = Lowest (low-latency pacing: no frame ahead) is unchanged at 1.0 / 2.0 / 2.0. Submitting the frame in segments (every 8 mesh draws, S2b) did not shorten it and cost 3 % CPU, because the RSP cannot forward frame N+1 before the RDP finishes frame N anyway; it was dropped.
- **Rules:** while the queue records (the whole scene draw and the overlay), drawing code must not wait for the RSP: `rspq_wait()` and libdragon's deferred calls assert inside a queue. To free a surface the RDP may still use, call `engine_call_after_rdp(fn, arg)`: it runs `fn` once the RDP is past that point, without waiting (`ui_layer_free()` does). Waits belong in the update (the validator toggle, scene switches) or at frame boundaries (the RDP capture).
- **Freeing what the RDP reads (D43, Phase 3 S12c).** One or two recorded frames are usually still waiting for the RDP when the update runs, and they read texels, palettes and surfaces straight from RDRAM. The rule for scene code: memory the RDP may read goes back through `engine_call_after_rdp()`, never `free()` / `sprite_free()` directly. The engine's own owners already do it, so a scene gets it for free: texture slots (`texture_free_slot()`, `texture_load_slot()` over a loaded slot, `texture_cleanup()`, the textures a scene declares; [TEXTURES.md](TEXTURES.md#freeing-while-frames-are-in-flight-d43-phase-3-s12c)), `UiLayer` surfaces (`ui_layer_free()`, so HUD panels, the menu's view and the text box), the sky panorama (`skybox_unload()`). For a buffer of your own:

  ```c
  static void free_my_sprite(void *p) { sprite_free(p); }
  ...
  engine_call_after_rdp(free_my_sprite, my_sprite);   // in update, cleanup or draw code: no wait
  my_sprite = NULL;
  ```

  Outside drawing there is no limit. While a frame records (draw code), the engine keeps at most `ENGINE_AFTER_RDP_PER_FRAME` (32, `engine.h`) of these calls per frame until the frame is submitted, enough for a `texture_cleanup()` of all 16 slots plus 16 surfaces. A call past that cannot go to libdragon (its deferred calls assert inside a queue) and must not run now, so it is dropped: the memory stays allocated, a leak but never a use after free, counted by `engine_after_rdp_dropped()`; debug builds assert. Free many things in update or cleanup code.

  Mesh geometry is not on this list: the CPU transforms it and the frame copies what it needs into the queue, so `mesh_cleanup()` frees at once. A switch to another scene releases the frame queues (`engine_frame_queue_release()`), and its wait runs every deferred free first, so the next scene's loads reuse the memory; a soft reset does not wait, and the frees follow within a frame or two. In debug builds texture frees are checked: see `SCENE` rows in [DEBUGGING.md](DEBUGGING.md).
- `engine_frame_recording()` (`frame_queue.h`, Wave 5) tells whether a frame is being recorded now, that is, whether the caller runs inside the scene's draw or the overlay. Loaders that build rspq blocks check it and refuse rather than assert: `text_load_font()` returns false there.
- `engine_set_frame_queue(false)` draws straight into the ring again (Bench = RSP compares both in one ROM; `engine_frame_queue()` reads the switch). The engine polls libdragon's deferred calls once per frame, because with the queue its own polling points (ring-buffer switches) become rare.

Until S9 the update ran before `display_get()`, so a frame acted on input read before a 10–15 ms wait for a framebuffer; now everything the frame shows reacts to input read after it (next section).

### After a SYNC_FULL inside a frame (D48)

**The rule.** A frame may send the RDP a `SYNC_FULL` in its middle: libdragon sends one in `rdpq_detach()` (the end of a nested render target), in `rdpq_fence()` and so in `rdpq_clear_z()`. After every one of them the RSP must wait until the CPU has acknowledged it before the RDP gets anything more. libdragon does not wait there, and without the wait the RDP can stop for good on the Analogue 3D: the picture freezes and 200 ms later the crash screen reads "RDP CRASHED" ([LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), finding 13). The engine's wrappers wait for you:

| Call | Instead of | When |
|---|---|---|
| `engine_detach()` | `rdpq_detach()` | after drawing into an offscreen surface that you attached during the frame |
| `engine_clear_z(z)` | `rdpq_clear_z(z)` | the frame's Z clear, in a game that draws a frame without a `Scene` (`scene_draw()` calls it) |
| `engine_rdp_settle()` | | after your own `rdpq_fence()` or `rdpq_sync_full()` in the middle of a frame |

```c
// A picture drawn into a surface during the frame, then used as a texture
rdpq_attach(&my_surface, NULL);             // nested: the frame's framebuffer stays attached below it
rdpq_set_mode_fill(RGBA32(0, 0, 0, 0));
rdpq_fill_rectangle(0, 0, my_surface.width, my_surface.height);
// ... draw ...
engine_detach();                            // never rdpq_detach()
rdpq_set_scissor(0, 0, display_get_width(), display_get_height());   // the detach restores the target, not the scissor
```

- **Where it is not needed.** The frame's own end (`rdpq_detach_show()`) is the engine's, and the next frame's Z clear waits for it. Text, blits and the UI layers call the wrappers themselves.
- **CI holds you to it.** `tools/check_rdp_sync.sh` fails on a bare `rdpq_detach()`, `rdpq_fence()` or `rdpq_sync_full()` in `src/` or `examples/`; a file that really must call one goes into the script's `ALLOW` list with its reason, and follows the call with `engine_rdp_settle()`.
- **Cost.** None that the benchmark shows: with the wait and without it, no step's CPU time differs by more than 0.02 ms and the RSP's time per frame by 0.4 µs on average ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · D48"). A nested render target itself is not free: its `SYNC_FULL` makes the RSP wait until the RDP has drawn everything sent so far, so render into a surface when its content changes (as the UI layers do), not every frame.
- **How it is tested.** The tour ROM's Dialog Soak stop opens the dialog 60 times with the text box reset before each open, the frame in which the defect was found; `make TOUR=1 RDP_SETTLE=0` builds the control without the wait, which stops within the first opens (`ENGINE_RDP_SETTLE`, [CONFIG.md](CONFIG.md): never 0 in a game). The emulator cannot show the defect.

### The hold released (experimental, off by default)

Under the frame queue the CPU no longer waits, but the RDP still starts late: libdragon hands it a frame's commands only when the RSP switches RDP buffers or reaches the frame's end ([LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), finding 11). On the console the RDP idles through the first 2.3 to 5.4 ms of the RSP's work on every frame, so a frame costs "the RSP's time before the first release, plus the RDP's time" where it could cost little more than the larger of the two ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T2").

`engine_clear_z(z)` is the frame's Z clear (`scene_draw()` calls it; in a normal build it is `rdpq_clear_z()` and the wait of the section above). A build made with `make HOLD_RELEASE=1` (`ENGINE_HOLD_RELEASE` in `engine_config.h`) adds the experiment: after the clear it runs a block that holds three RDP sync commands, which makes the RSP switch buffers at once and so ends the hold; `engine_set_hold_release(false)` switches it off at run time, and benchmark logs name the mode (`hold_release=` in `BENCH_META`).

| Measured on the console with the release on | Before | With it |
|---|---|---|
| RSP span, 64 pillars on the CPU path | 13.68 ms | 8.77 ms |
| RSP span, 64 Tiny3D pillars | 11.02 ms | 8.76 ms |
| 128 Tiny3D pillars | 53.1 FPS, 31 late frames of 240 | 60.0 FPS, 0 late |
| 64 Tiny3D pillars, four point lights, RDP anti-aliasing | 55.4 FPS, 20 late | 60.0 FPS, 0 late |
| Bench = All, Audio, UI: CPU time | | within 0 to +2 %, 0 audio gaps |

**Why it is still off.** In the same sitting, after four benchmark ROMs (about 18 minutes) without a fault, the tour ROM hung the RDP 41 s in, in the Legacy scene's dialog, and the release was switched off as the suspect. It was not the cause: the hang is D48 (the section above), which a build without the release has too, and it is fixed. With the fix two tours with the release on ran through, each with the 60 dialog opens of the Dialog Soak, where the unfixed build stopped within four. A soak followed the same day: ten ROMs with the release on, about 35 minutes of running (six tours, each with the Dialog Soak, two benchmark playlists of All, Audio and UI, the Tiny3D benchmark and the Showcase tour), all to their end and no fault ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · D48"). What is left before it could become the default is the owner's decision, the golden RDP capture with it on, and a look at input lag. Note what it does not do: a frame drawn from a model's recorded block ends the hold by itself, so the release changes nothing there (the second showcase's valley measures the same with and without it); its gain is for scenes the CPU path draws. Until the decision, budget a scene without it; a normal build contains none of its code.

## Pacing and time (S6.2)

- **Frame-rate cap.** `engine_set_fps_limit(30)` (or 0 for the display's rate) calls libdragon's `display_set_fps_limit()`: the display module shows a new frame only every other vblank and `display_get()` waits for a free buffer, so the CPU sleeps in `wait_display` instead of spinning. The demo's Settings → Frame Rate sets it. (The old busy-wait's `limiter` profiler slot became `pace` in S9.) What is supported (Wave 5, F33):
  - **0**, the display's rate: 60 FPS on NTSC and MPAL, 50 on PAL. The rate is libdragon's `display_get_refresh_rate()` (59.83 Hz measured on NTSC) rounded to a whole number, as libdragon rounds it for its own cap.
  - **A divisor of that rate**, so that every frame stays on screen for the same number of vblanks: on NTSC 60, 30, 20, 15, 12, 10, 6, 5, 4, 3, 2, 1; on PAL 50, 25, 10, 5, 2, 1. The cap is one frame every rate / cap vblanks.
  - **Anything else is refused**: `engine_set_fps_limit()` returns false, debug builds log `engine_set_fps_limit(45): not 0 or a divisor of the display's 60 Hz: the cap stays 0`, and the cap stays what it was. libdragon itself would accept 45 and alternate frames of one and two vblanks: uneven motion, and no single budget to judge a frame against. Note that 30 is refused on PAL (50 Hz).
  - **Reading it back.** `engine_fps_limit()` returns the cap in force (0: none).
  - **What a game should offer.** Derive the menu's choices from the display's rate rather than writing 30 and 60: the rate itself (0) and its divisors a game can hold, for example rate / 2 (30 on NTSC, 25 on PAL). A fixed list of 30 and 60 shows 30 on a PAL console while the game runs at 50, because the cap is refused (the demo's Frame Rate option does exactly that today). `frame_rate_cap_valid(fps, hz)` in `src/engine/frame_rate.h` is the rule the engine applies.

  `engine_frame_budget_ms()` is 1000 / cap, or 1000 / the display's rate without one: 16.67 ms at 60, 33.33 at 30, 50 at 20, 20 on PAL. The engine keeps it in a variable, updated by `engine_init()` once the display's rate is known and by every accepted cap, so reading it is a load. `INPUT_SYNC_AUTO` compares the CPU's work against it, and the frame-time window, the overlay's gauges, CSV dumps and the benchmark judge frames by it. Before Wave 5 it knew only 30 and 60: a cap of 20 was accepted with a 16.67 ms budget, so `INPUT_SYNC_AUTO` stopped waiting for fresh input at a third of the real budget. The arithmetic (the accepted caps, the budget, a budget in vblanks) is `src/engine/frame_rate.h`, host-tested.
- **dt** is `display_get_delta_time()`: libdragon's filtered time between presented frames, a whole number of vblanks. With triple buffering the loop runs up to two frames ahead of the screen, and its own iterations alternate ~12.5 / ~21 ms at a steady 60 FPS (D19); the old dt copied that jitter into every animation and physics step. The loop's wall time still feeds the profiler and the frame-time window. Above `ENGINE_MAX_DT` (0.1 s) it is clamped; a dt of 0 or less, which libdragon never reports after `display_init()`, becomes 1/60 s.
- **Z-buffer** from `display_get_zbuf()`: allocated from the top of RDRAM, in a different memory bank from the framebuffers (libdragon notes a speed gain for the RDP).
- **Presented frames.** A vblank handler (`on_vblank`, installed after the display's own) watches the VI origin and reports how many vblanks each frame stayed on screen (`frametime_record_present`). It reads the origin with `vi_read(VI_ORIGIN)`: libdragon writes the VI registers only after every vblank handler has run, so the hardware register still holds the old framebuffer when the handlers run, and until S9 each flip was seen one vblank late (the counts were right, the timing and the torn half-line were a vblank off). At a steady 60 every frame shows for 1 vblank; a frame shown longer than the target is **late**, a hitch the player can see. The target is the frame budget in vblanks at the display's rate (`frame_rate_target_vblanks()`: 1 at 60, 2 at 30, 3 at 20, 5 at 12 on NTSC; 2 at 25 on PAL); `engine_init()` gives the frame-time module the rate (`frametime_set_refresh_hz()`). Until Wave 5 it knew 30 and 60 only, so under a cap of 20, 15 or 12 every frame counted as late. The handler also reads the VI's current half-line: a flip after the start of the active picture (`VI_V_VIDEO`) is **torn**, the lines below it from the new frame (D18: only with the RDP validator on, see DEBUGGING.md). Frame overlay page: "Shown late N of M" and the 1/2/3+ vblank counts; CSV: `FTP` rows with the dump, `BENCH_PRESENT` rows per benchmark step.
- **Boot log** (D32): debug builds print a `BOOT` row per second for the first 20 s (frame, wait_display, update, draw, audio and RDP busy ms, averaged over that second). It showed that on the A3D every reset is followed by ~7.5 s of slower CPU, RSP and RDP (HARDWARE.md), so boot-to-benchmark ROMs wait 15 s before their first step.
- **Display options** (Phase 3 S11a, [DISPLAY.md](DISPLAY.md)): `engine_set_vi_filter()` (Off, Bilinear, AA, AA+Dedither) and `engine_set_gamma()` (Off, On, On+Dither) choose the VI's output processing; the boot default is Bilinear without gamma, what `display_init()` always set. A change is handed to libdragon's `display_change()` at the top of the next frame, before `display_get()`, with the same resolution, depth and buffers: the display is never closed, so the vblank handlers keep their order (D36) and the frame queue its framebuffers. The first frame drawn after it shows in the new mode; the engine prints `DISPLAY` rows when it requests a change and when VI_CTRL shows it (2–3 frames later), and `engine_display_status()` reads the VI registers back (`engine_vi_filter()` and `engine_gamma()` return what was last set). Idle, it costs three compares per frame. The Settings tab's VI Filter and Gamma rows set them (system options, `game_menu_apply_system()`); Bench = Display measures every combination.

The display and VI APIs above are still marked preview in libdragon (`display_change` and `vi_read` among them); `engine.c` is the only file that uses them, with the deprecation warning silenced there.

## Input and latency (S9)

Input lag here is the time from the controller read a frame used to the vblank that frame reaches the screen. The engine measures it for every presented frame, in vblanks (16.7 ms each at 60 Hz). Scanout then adds the time down to a given line, and the read waits on average half a frame for the button press.

**Where the time goes.** libdragon reads all four ports at every vblank; the read travels over the SI and the PIF and is complete 0.69 ms later on the A3D, 1.76 ms in ares (BENCHMARKS.md, S9). A frame is drawn after `display_get()` returns, and under triple buffering it can queue behind a frame that is already waiting for the next vblank.

**What the engine does.**

- **Poll point.** `input_poll()` runs after `display_get()` and the audio mix (at its default poll point), right before the game update (the frame above).
- **Input sync** (`input_set_sync`, read with `input_sync()`, input.h). `INPUT_SYNC_AUTO` (default) waits for the read that started at the latest vblank, at most 3 ms, while the frame has room: the average CPU work is under 70 % of the budget. Near the budget it skips the wait, because frames no longer queue there, so a fresher read buys little, and a later start can push the frame past its vblank (S9.1). `INPUT_SYNC_FRESH` always waits. The wait is exact: the engine's vblank handler runs before libdragon's joypad handler and notes whether the SI is idle, and if it is, the read is the first joybus message and is in after two SI interrupts, so libdragon's once-a-second port identification queued behind it is not waited for. In a light scene the wait overlaps the audio mix and costs 0.4–0.6 ms of idle time on the A3D (~1.5 ms in ares); when the CPU is late the read is already in and there is no wait. `INPUT_SYNC_LATEST` never waits and takes the newest complete read, a vblank older.
- **Pacing** (`engine_set_pacing`, read with `engine_pacing()`). `ENGINE_PACING_THROUGHPUT` (default) renders ahead into the free framebuffer. `ENGINE_PACING_LOW_LATENCY` starts a frame only once the previous one is on screen (the `pace` wait), so a frame shows at the vblank after its read. That holds as long as the frame (CPU and RDP) fits the budget; a frame that does not waits for the next vblank, like double buffering (30 FPS steps instead of 45–55).
- **Taps.** The vblank handler samples every completed read the frame loop did not take (below 60 FPS, reads outnumber frames), so a press and release between two frames still arrives as pressed and released.

| Demo setting (Settings → Latency) | Sync | Pacing | Lag, light scene (ares and A3D) |
|---|---|---|---|
| Classic (the engine before S9) | latest | throughput | 3 vblanks |
| Low (default) | auto | throughput | 2 vblanks |
| Lowest | fresh | low latency | 1 vblank |

**Measuring it.** Each framebuffer is tagged with its frame's read vblank (`input_timing()->vblank`) and matched when the VI flips to it. Input overlay page: `Lag` and the read timing; Frame page: "Input lag"; CSV: `FTP` rows (`lag_avg_vblanks,lag_min,lag_max`), and per benchmark step `BENCH_PRESENT` (the same columns) and `BENCH_INPUT` (fresh reads, read arrival, wait, AUTO's skipped waits). `Bench = Latency` measures the three settings at three CPU loads (BENCHMARKS.md).


## Source files

| File | Purpose |
|---|---|
| [src/engine/engine_config.h](../src/engine/engine_config.h) | build constants |
| [src/engine/engine.h](../src/engine/engine.h), [src/engine/engine.c](../src/engine/engine.c) | init, the frame loop and the frame queue |
| [src/engine/engine_setup.h](../src/engine/engine_setup.h), [src/engine/engine_setup.c](../src/engine/engine_setup.c) | `EngineConfig`, `ENGINE_CONFIG(...)`, the config's range checks ([Configuration](#configuration-engineconfig)) |
| [src/engine/engine_options.h](../src/engine/engine_options.h), [src/engine/engine_options.c](../src/engine/engine_options.c) | `engine_options_apply()`: the system options of a game's table ([MENU_SYSTEM.md](MENU_SYSTEM.md#system-options)) |
| [src/engine/frame_queue.h](../src/engine/frame_queue.h) | `engine_frame_queue_release()`, `engine_frame_recording()`, the frame serial for checks |
| [src/engine/frame_rate.h](../src/engine/frame_rate.h) | the caps a display rate allows, the frame budget |
| [src/engine/instance_table.h](../src/engine/instance_table.h) | the pinned per-object table under `src/render/instance.h` |
| [src/engine/util.h](../src/engine/util.h) | `ARRAY_LEN()` |
| [src/engine/display_opts.h](../src/engine/display_opts.h), [src/engine/display_opts.c](../src/engine/display_opts.c) | display options: mapping to libdragon and VI_CTRL, change tracker ([DISPLAY.md](DISPLAY.md)) |
| [src/engine/hot.h](../src/engine/hot.h), [src/engine/hot_text.ld](../src/engine/hot_text.ld), [src/engine/hot_data.ld](../src/engine/hot_data.ld) | cache placement of the render path ([HARDWARE.md](HARDWARE.md)) |
| [src/main.c](../src/main.c) | the demo game: Start menu, scenes, scene switches |
