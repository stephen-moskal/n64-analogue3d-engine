# libdragon Findings

What this project found in libdragon itself while building the engine: behaviour of the library that differs from what its API or its comments say, each with the evidence, the place in libdragon's source, and how the engine lives with it.

- **Version.** Everything here was read and reproduced at the pin, libdragon `preview` commit `39d0d6096` (2026-09-15), the `libdragon/` submodule. File and line references are to that commit. After a libdragon upgrade, go through [the checklist](#after-a-libdragon-upgrade) at the end.
- **Nothing here has been reported upstream.** The owner's decision (2026-12-04) is to keep the findings documented here. Each entry is written so that it can be pasted into a report later: what happens, how to reproduce it, the cause in the source, and a suggested fix. The suggested fixes are untested: the engine works around every finding without patching libdragon.
- **What this is not.** Engine defects are in the register of [ROADMAP_v2.md](ROADMAP_v2.md) §2 (`D1`–`D48`; the ids below point there). libdragon behaviour that is by design but easy to trip over is listed [further down](#by-design-but-worth-knowing).

| # | Finding | Where in libdragon | What you see | How the engine lives with it | Id |
|---|---|---|---|---|---|
| 1 | The RDP validator runs inside interrupt handlers with interrupts off | `src/rdpq/rdpq_debug.c:212-293` | The picture tears while the validator is on (console only) | The validator is off at boot; tearing while it is on is expected | D18 |
| 2 | A mixer channel's sample ring is resized with the previous waveform's margin | `src/audio/mixer.c:1154-1161` | `samplebuffer too small` assert when VADPCM follows Opus or ULC on a channel | A fresh ring per music track; effects share one encoding | D31 |
| 3 | An Opus `.wav64` is read as one stream through one file position | `src/audio/wav64_opus.c:76-126` | `opus decode error` assert when one Opus sound plays on two channels | Effects stay VADPCM; Opus for music only | D46 |
| 4 | `GAMMA_CORRECT` sets the gamma-dither bit, not the gamma bit | `include/vi.h:415`, `include/display.h:209` | `GAMMA_CORRECT` changes nothing visible | The engine passes bit 3 itself; a static assert watches the constant | (S11a) |
| 5 | The 320-pixel workaround for the unfiltered mode (`X_SCALE` `0x201`) moves the picture | `src/display.c:244`, `266-276`, `423-431` | With `FILTERS_DISABLED` the pixels shift sideways against the filtered modes, with a seam at x ≈ 256 | Documented; Bilinear is the default | D44 |
| 6 | The validator counts a one-row copy-mode strip one row short | `src/rdpq/rdpq_debug.c` (the copy-mode texel check) | "draw primitive accesses texel … outside of the tile in COPY mode" on a correct blit | Layer blits are split so no one-row last strip is sent | D42 |
| 7 | A font's render mode is set inside a recorded block the CPU-side mode tracking does not see | `src/rdpq/rdpq_font.c`, `rdpq_mode.c` | Text printed after fill- or copy-mode drawing is invisible | `text_draw()` sets standard mode before every print | (S5) |
| 8 | `RSP_WAIT_LOOP` checks the clock before it checks the RSP | `include/rsp.h:554-557` | "wait loop timed out" reported for an idle RSP after a long interrupt | The RDP capture waits without a time limit before `rspq_wait()` | (P3 S1) |
| 9 | A triangle marks only its one tile as in use | `src/rdpq/rdpq_tri.c:426-434` | The validator reports "tile 1 might be busy, SYNC_TILE is missing" when a detail or mipmap tile is changed | The effects' bind marks the other tiles itself | (S11b) |
| 10 | A deferred call's flags are never initialised | `src/rspq/rspq.c:1767-1774` | `rspq_call_deferred()` may wait for the RDP or not, by what the heap held | Not affected: the engine only defers with the RDP wait | (S11b review) |
| 11 | The SYNC_FULL hold ends at the RSP's next buffer switch or SYNC_FULL, not when the RDP has finished | `include/rsp_queue.inc:856`, `:895-900`; `src/rdpq/rsp_rdpq.S:553-601` | The RDP can sit idle with a frame's commands held back; a frame's first command (the Z clear's fence) waits out the RDP's work on the frame before | The frame queue; the RSP span and the three-clock budget account for it | (P4 T2) |
| 12 | Registering an interrupt handler is not safe against that interrupt | `src/interrupt.c:146-157`, `:476-479` | A handler registered while its interrupt can fire may run a broken list once | The engine registers its SP handler with interrupts off | (P4 T2 review) |
| 13 | After a SYNC_FULL the RSP hands the RDP its next buffer without waiting for the CPU to acknowledge the RDP's interrupt | `include/rsp_queue.inc:843-880`, `include/rsp_rdpq.inc:98-107`; `src/rdpq/rsp_rdpq.S:553-554`; `src/interrupt.c:274`, `src/rdpq/rdpq.c:443` | On the Analogue 3D the RDP can stop for good in a frame with a SYNC_FULL in its middle: "RDP CRASHED" after 200 ms | `engine_rdp_settle()` after every SYNC_FULL inside a frame (`engine_detach()`, `engine_clear_z()`) | D48 |

## 1. The RDP validator tears the picture (D18)

**What happens.** With `rdpq_debug_start()` active on the console, the lower part of the screen tears whenever the picture changes: the lines below some row show the new frame, the lines above it the old one. libdragon logs `VI WARNING: __vblank_interrupt outside of vblank period` for each late vblank. A release build, or a debug build with the validator off, never shows it. ares has the late interrupts but draws no tear.

**Reproduce.** `libdragon make BENCH=1 BENCH_KIND=UI BENCH_VALIDATOR=1` on the console against the same ROM without `BENCH_VALIDATOR=1`. Measured on the Analogue 3D (2026-09-24, [BENCHMARKS.md](BENCHMARKS.md), "S6.4"): 952 `VI WARNING` lines and 12–46 torn flips per 240 frames with the validator, 0 and 0 without; no run without the validator has ever logged a late vblank.

**Cause.** The validator is fed from interrupt context: the SP interrupt handler calls `rdpq_trace_fetch(true)` (`src/rspq/rspq.c:524`) and the DP interrupt handler calls `rdpq_trace_fetch(false)` (`src/rdpq/rdpq.c:429`). `__rdpq_trace_fetch()` disables interrupts and then calls `__rdpq_trace_flush()`, which disassembles and validates the whole buffer (`rdpq_debug.c:272` and `:291`, both marked `// FIXME: remove this (see __rdpq_trace)`). Validating a command-heavy buffer (text above all) takes milliseconds, so the vblank interrupt is served up to about 400 half-lines late and `VI_ORIGIN` changes while the picture is being scanned.

**It is not frame overrun.** Under the validator the cached-menu steps run at about 60 FPS with 0–5 late frames and still tear; a deliberate overload down to 26 FPS without the validator never tears.

**In the engine.** The validator is off at boot and toggled from the Debug tab at a frame boundary. The Frame overlay page counts torn frames. Judge visuals and timing with it off ([DEBUGGING.md](DEBUGGING.md), [HARDWARE.md](HARDWARE.md)).

**Suggested fix (untested).** What the `FIXME` asks for: only record the buffer's bounds in the interrupt handlers and validate from the main thread (`__rdpq_trace()` already does a fetch and a flush from `rspq_wait()` and friends).

## 2. A reused sample ring is resized with the old codec's margin (D31)

**What happens.** A mixer channel that last played an Opus or ULC waveform asserts `samplebuffer too small` (`src/audio/samplebuffer.c:122` or `:135`) when it starts a waveform with another sample unit, such as VADPCM.

**Reproduce.** Play an Opus `.wav64` on a channel, stop it, play a VADPCM `.wav64` on the same channel. In this engine: `libdragon make BENCH=1 BENCH_KIND=AUDIO SND_OPUS=1` with `fresh_ring()` in `src/audio/audio.c` disabled (the Opus steps run first so that the VADPCM steps reuse their channel). Found in ares when the demo's VADPCM track followed an Opus benchmark step.

**Cause.** In `mixer_ch_play()` (`src/audio/mixer.c:1154-1161`) the ring's unit size is set first, `samplebuffer_set_unit_bytes()`, which recomputes the ring's size from `buf->append_units` (`samplebuffer_recalc_size()`, `samplebuffer.c:114-135`). At that moment `append_units` is still the previous waveform's: `samplebuffer_set_waveform()` copies the new waveform's value only afterwards (`samplebuffer.c:182`). Opus declares a large append margin (a whole frame, in 2-byte units); multiplied by VADPCM's larger unit it no longer fits the ring.

**In the engine.** A music slot gets a new ring whenever a different track starts on it, so music can mix encodings at the cost of one reallocation per track change; sound effects keep their rings, so all effects of a bank share one encoding ([AUDIO.md](AUDIO.md)). Bench = Audio keeps the Opus-then-VADPCM order as a regression test.

**Suggested fix (untested).** Give the ring the new waveform's `append_units` before its unit size is changed (set the waveform first, or pass the margin to `samplebuffer_set_unit_bytes()`).

## 3. One Opus sound cannot play on two channels at once (D46)

**What happens.** The same Opus-encoded `.wav64` started on a second channel while the first still plays asserts in the decoder: `opus decode error: invalid argument` (`src/audio/wav64_opus.c:130`), reached from `mixer_try_play()` / `mixer_poll()`.

**Reproduce.** `wav64_play(&opus_sound, 0)`, a few frames later `wav64_play(&opus_sound, 2)`. Found in ares with an Opus effect in a sound bank (a bank-switch probe, 2026-12-03).

**Cause.** The decoder state is per channel (it lives in the sample ring's state), but the compressed stream is read through the waveform's single file descriptor, `wav->st->current_fd`, and only sequentially: `waveform_opus_read()` seeks when a play starts or loops (`seeking`, lines 82-91) and otherwise reads "the next frame" (lines 116 and 126). Two channels therefore take turns at one file position and each gets the other's frames. The other codecs seek before every read (raw PCM `wav64.c:72`, VADPCM `wav64_vadpcm.c:272`, ULC from its own per-channel `stream_offset`, `wav64_ulc.c:491`) and overlap freely.

**In the engine.** Effects stay VADPCM (the default encoding); Opus is for music, where each track is its own file. The sound module cannot guard against it: the codec of a `wav64_t` is not part of libdragon's public API ([AUDIO.md](AUDIO.md#setup-and-channels)).

**Suggested fix (untested).** Keep the stream's file offset in the per-channel state, as ULC does, and seek to it before each read.

## 4. `GAMMA_CORRECT` sets the dither bit only

**What happens.** `display_init(..., GAMMA_CORRECT, ...)` or `display_change()` with it shows no gamma correction (in ares: no visible change). `GAMMA_CORRECT_DITHER` works.

**Cause.** In `VI_CTRL`, bit 3 (`0x8`) enables gamma correction and bit 2 (`0x4`) the gamma dither (libultra's `VI_CTRL_GAMMA_ON 0x8`, `VI_CTRL_GAMMA_DITHER_ON 0x4`; libdragon itself used `0x8` and `0xC` until 2025). Since commit `ce46e61e0` ("display: refactor to work on top of vi.h", 2025-04-30) `include/vi.h:415` defines `VI_GAMMA_ENABLE = (1<<2)` and `display.h:209` `GAMMA_CORRECT = VI_GAMMA_ENABLE`: the dither without the correction. `VI_GAMMA_DITHER_ENABLE = (1<<2) | (1<<3)` is right.

**In the engine.** Gamma = On passes bit 3 itself (`display_gamma_bits()`, `src/engine/display_opts.c`; `vi_set_gamma()` writes it under its `0xC` mask), On+Dither passes `GAMMA_CORRECT_DITHER`. A static assert in `engine.c` fails when libdragon changes `GAMMA_CORRECT`, so the engine's own constant is looked at again then ([DISPLAY.md](DISPLAY.md#limits-at-this-libdragon-version)).

**Suggested fix.** `VI_GAMMA_ENABLE = (1<<3)`.

## 5. The unfiltered mode at 320 pixels moves the picture (D44)

**What happens.** With `FILTERS_DISABLED` on a 320-pixel 16-bit display the picture does not sit where it does with `FILTERS_RESAMPLE` and the anti-aliased presets. The owner saw it on the Analogue 3D over HDMI on 2026-12-03 ("the whole picture shifts about one pixel horizontally" on switching the filter off) and confirmed it on 2026-12-04 (the pixels shift when the VI filter is off). The filtered modes agree with one another.

**Reproduce.** In this engine: Start → Settings → VI Filter, switch between Bilinear and Off with something sharp near both screen edges on screen (the mesh viewer's bottom HUD line). With bare libdragon: `display_change()` between `FILTERS_RESAMPLE` and `FILTERS_DISABLED` at `RESOLUTION_320x240`, `DEPTH_16_BPP`.

**Cause.** Without resampling, a 16-bit framebuffer of 320 pixels or fewer hits a VI hardware bug on NTSC consoles (libdragon issue #66). libdragon avoids it at exactly 320 pixels by writing `X_SCALE = 0x201` instead of `0x200` at every vblank (`display.c:244`, `:431`), and its comment says the value "will behave exactly like 0x200 would if it worked, and introduce zero rendering artifacts". It is close to that, not equal. `X_SCALE` is the step through the framebuffer per output dot in 1/1024 of a pixel, so output dot *j* (0–639) shows:

- with resampling (`0x200`): position *j* / 2, pixel *p* centred on dot 2*p*;
- without (`0x201`, nearest pixel): pixel ⌊*j* × 513 / 1024⌋. Pixels 0–255 are on dots 2*p* and 2*p* + 1, centred **half a dot right** of the resampled picture. The extra 1/1024 per dot adds up to one whole dot at dot 512: pixel 256 is one dot wide, and every pixel from 257 on is centred **half a dot left**. The last dot reads position 320.1, the pixel after the end of the line.

So against the filtered modes four fifths of the picture move one way by half a dot, the right fifth the other way, and there is a one-dot seam at x ≈ 256. The half dot to the right is point sampling against interpolation and would be there with `0x200` as well; the seam, the left shift past it and the stray last dot come from `0x201`.

**Evidence.** The registers logged in both modes differ in `X_SCALE` only (`H_VIDEO`, `V_VIDEO`, `Y_SCALE`, the width and the offset field are equal). In ares the shift fitted over the HUD text is +0.50 window pixels for every word left of the seam and −0.50 for every word right of it, with the seam between x 258 and 263 (the arithmetic says 256.5). On the console the shift is confirmed by eye at the TV; its size and its direction on each side of the seam were not measured there (pictures sent from the console are read from RDRAM before the VI and cannot show it), so whether the Analogue 3D's scaler adds to it is not known. The two-photo check that would say is in [DISPLAY.md](DISPLAY.md#off-and-the-pictures-position-d44).

**In the engine.** No correction exists: `H_VIDEO` moves the whole picture by whole dots, twice the error and the wrong way for one side, and libdragon rewrites `X_SCALE` at every vblank. Bilinear is the default filter; Off is offered and documented as the sharpest mode whose picture is not aligned with the others ([DISPLAY.md](DISPLAY.md#off-and-the-pictures-position-d44), "Choosing a default filter").

**Suggested change.** Correct the comment in `display.c` (the workaround has a visible cost: a one-dot seam at x = 256 and an over-read at the line's end), or document it at `FILTERS_DISABLED` in `display.h`.

## 6. The validator miscounts a one-row copy-mode strip (D42)

**What happens.** `rdpq_tex_blit()` draws a surface in strips of `4096 / pitch` rows. When the blit's rows are one more than a multiple of that, the last strip is a single row, and the validator reports "draw primitive accesses texel … outside of the tile in COPY mode" for it. The RDP draws it correctly; nothing is wrong on screen.

**Reproduce.** With the validator on, blit a 16-bit surface region whose height is `k × (4096 / pitch) + 1` rows in copy mode, for example 14 rows of a region 145–156 pixels wide (strips of 13 + 1). In this engine before Phase 3 S12c: Bench = UI step 50 under the validator, 9 errors.

**In the engine.** `ui_layer_draw()` and `ui_layer_draw_part()` split such a blit into two so that no one-row last strip is sent (`src/ui/ui_blit.c`, host-tested with a model of the RDP and of the validator); the sky's panorama draws a one-row piece in 1-cycle mode ([UI.md](UI.md#blits-and-the-rdp-validator-d42-phase-3-s12c), [SKY.md](SKY.md)). A blit of one row in all cannot be split and is still reported.

## 7. A font's mode block hides the render mode from rdpq's tracking

**What happens.** `rdpq_text_print()` (or `rdpq_paragraph_render()`) after drawing in fill mode or copy mode can print nothing, and so can later prints in the same frame. A font sets its render mode inside a pre-recorded rspq block; rdpq's CPU-side mode tracking does not see what a block sets, still believes the earlier mode and emits the glyph rectangles for it. On the Analogue 3D this showed as menu rows vanishing after the menu was reopened.

**Reproduce.** `rdpq_set_mode_fill(colour)`, a fill rectangle, then `rdpq_text_print()` with a plain monochrome font, with rdpq_text's anti-alias fix off (that fix draws a blended rectangle first and sets standard mode as a side effect, which hides the problem).

**In the engine.** `text_draw()` calls `rdpq_set_mode_standard()` before every print, and paragraphs are rendered through `text_render_paragraph()`, never `rdpq_paragraph_render()` directly ([UI.md](UI.md#text-and-the-render-mode)).

## 8. `RSP_WAIT_LOOP` can report a crash for an idle RSP

**What happens.** `rspq_wait()` and the other waits loop under `RSP_WAIT_LOOP(200)` (`include/rsp.h:554-557`). The loop's condition tests the deadline first and calls `rsp_crashf("wait loop timed out")` when it has passed, before the loop body looks at the RSP again. When the CPU is held inside the loop for more than 200 ms by something else, the wait reports an RSP crash although the RSP has finished.

**Reproduce.** A one-frame RDP log (`rdpq_debug_log(true)`) of about 1,000 lines printed from libdragon's interrupt handlers (finding 1) while the main thread sits in `rspq_wait()`; over USB the print is slower still.

**In the engine.** `rdp_debug_frame_end()` waits for the RSP without a time limit before its `rspq_wait()` ([DEBUGGING.md](DEBUGGING.md)).

**Suggested fix (untested).** Test the wait's own condition once more after the deadline has passed, before reporting.

## 9. A triangle marks only one tile as in use

**What happens.** rdpq inserts the RDP's `SYNC_TILE` before a tile is changed only if it knows the tile may be in use. `rdpq_triangle()` marks the triangle format's one tile (`AUTOSYNC_TILE(fmt->tex_tile)`, `src/rdpq/rdpq_tri.c:426-434`; the source says so itself: "FIXME: this can be using multiple tiles depending on color combiner and texture effects such as detail and sharpen"). A material that samples TILE1 (a detail texture) or TILE1 and up (mipmap levels) leaves those tiles unmarked, so the next change of one of them is sent without `SYNC_TILE`, and the validator reports "tile 1 might be busy, SYNC_TILE is missing". On hardware a tile changed while triangles that use it are still in the pipeline can draw them with the new settings.

**Reproduce.** With the validator on: draw triangles in 2-cycle mode with a combiner that reads TEX1, then change TILE1 (`rdpq_set_tile()` or an upload to it) and draw again. In this engine: Bench = Material's detail steps with `texture_tiles_in_use()` disabled.

**In the engine.** The material effects' bind marks the tiles above TILE0 itself after it sets them, through libdragon's internal `__rdpq_autosync_use()` (`src/render/texture_fx.c`; the symbol has an external definition, `src/rdpq/rdpq.c:596`, and libdragon's GL and magma code use it the same way). Tiny3D declares the same internal symbol ([TINY3D_FINDINGS.md](TINY3D_FINDINGS.md), R7).

**Suggested fix (untested).** Mark the tiles the current mode can sample: TILE1 when the combiner reads TEX1, the level count when mipmapping is on.

## 10. A deferred call's flags are not initialised

**What happens.** `__rspq_call_deferred()` allocates the call with `malloc()`, sets `func`, `arg`, `next` and `sync`, and then only ORs a bit in: `if (waitrdp) call->flags |= RSPQ_DCF_WAITRDP;` (`src/rspq/rspq.c:1767-1774`). `flags` is never set to 0, so for `rspq_call_deferred()` (no RDP wait) the bit is whatever the heap block held, and the poll loop tests it (`rspq.c:1724-1731`): the call may be held back until the RDP is idle although it was not asked to. Read in the source (the stage review of S11b); not reproduced.

**In the engine.** Not affected: `engine_call_after_rdp()` and the texture slots defer through `rdpq_call_deferred()`, which asks for the RDP wait, so the bit is set whatever was there.

**Suggested fix.** `call->flags = waitrdp ? RSPQ_DCF_WAITRDP : 0;`

## 11. What ends the SYNC_FULL hold

**What happens.** After `RDPQCmd_SyncFull` sends a `SYNC_FULL` (the end of every frame, and every `rdpq_fence()`), the RSP sets `RDPQ_SYNCFULL_ONGOING` and keeps running. It keeps writing the following RDP commands into the RDP's RDRAM buffer, but it no longer writes `DP_END`, so the RDP sees none of them. The DP interrupt does not end the hold: its handler only clears the signal `SIG_RDPSYNCFULL` (`src/rdpq/rdpq.c:443`). The held commands are handed over only at one of two points:

- **the RSP's next RDP buffer switch** (`RSPQCmd_RdpSetBuffer`, `include/rsp_queue.inc:856`): the current 64 KB dynamic buffer is full (not necessarily the frame's first 64 KB), or a block with RDP commands of its own runs. Before switching, the RSP spins until the RDP is idle;
- **the next `SYNC_FULL`** (`src/rdpq/rsp_rdpq.S:553-601`), which first waits until `SIG_RDPSYNCFULL` and `SIG_SYNCPOINT` are clear, that is, until the CPU has taken the previous one's DP interrupt and any pending syncpoint. `rdpq_fence()` is such a `SYNC_FULL` plus a wait for the RDP to go idle (`RDPQCmd_RdpWaitIdle`, `rsp_rdpq.S:500-512`); `rdpq_clear_z()` and `rspq_wait()` use it.

The append path (`RSPQCmd_RdpAppendBuffer`, `rsp_queue.inc:895-900`), libdragon's triangle code (`rsp_rdpq_tri.inc:506`, `:524-535`) and Tiny3D's (`rspq_triangle.rspl:472`, `:517-521`) all skip `DP_END` while the flag is set. The fence's wait loops do not check for a high-priority request, so an audio mix job queued meanwhile waits until the RDP has finished the frame before.

**What it means here.** The earlier wording in this project ("the RSP sends no further RDP command until the RDP has finished that frame") was wrong in both directions: the RSP does go on, and the RDP's finishing releases nothing. Every scene frame starts with `rdpq_clear_z()` (`src/scene/scene.c`), whose fence ends the previous frame's hold only after the RDP has finished that frame and then starts a new hold over the frame's own draws. So the RSP never prepares frame N+1's draws while the RDP draws frame N; within a frame the two overlap only after the first release; and a frame whose RDP commands fit one buffer reaches the RDP only at its own end. Read in the source by the T2 stage and its reviewer; how long the wait at a frame's start is on the console is measured by Bench = T3D ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · T2").

**Ending the hold early.** A block with RDP commands of its own, run right after the Z clear, makes the RSP switch buffers and so releases the frame's commands at once. As an experiment (`make HOLD_RELEASE=1`, [ENGINE.md](ENGINE.md#the-hold-released-experimental-off-by-default)) it shortened the RSP span by 2.3 to 4.9 ms on the console and took 128 Tiny3D pillars from 53 to 60 FPS. The RDP hang that followed in its tour, in a frame with a nested `rdpq_detach()`, was [finding 13](#13-the-rdp-gets-its-next-buffer-before-the-cpu-has-acknowledged-a-sync_full-d48), which does not need the release. The option is still off by default: it has not been soaked.

**No public way around it.** libdragon's other Z clear, through the RDP (`__rdpq_clear_z()`'s fallback, `src/rdpq/rdpq_attach.c`), attaches the Z-buffer as the colour image and ends with `rdpq_detach()`, which sends a `SYNC_FULL` itself. Bench = T3D's experiment clears Z with public rdpq calls of its own.

## 12. Registering an interrupt handler is not atomic

**What happens.** `register_SP_handler()` (and its siblings; `src/interrupt.c:476-479`) calls `__register_callback` (`:146-157`), which links the new node in at the head of the list before it sets the node's `next` and `callback`, with interrupts enabled. An SP interrupt in that window calls through an unset pointer, or, if the memory happens to be zero, runs a list that ends at the new node and skips libdragon's own `rspq_sp_interrupt`: the syncpoint signal then stays set and the RSP waits at the next syncpoint for ever. New handlers go to the front of the list, so one registered after rspq's runs before it. Read in the source (the T2 stage's review); not reproduced.

**In the engine.** The RSP span's handler is registered once, with interrupts disabled (`src/engine/rsp_span.c`), as libdragon does for its own VI handler list (`src/vi.c:772`).

**Suggested fix.** Fill the node in before linking it, or disable interrupts inside `__register_callback`.

## 13. The RDP gets its next buffer before the CPU has acknowledged a SYNC_FULL (D48)

**What happens.** When the RDP finishes a `SYNC_FULL` it clears its busy bit and raises the DP interrupt. The CPU acknowledges that interrupt some microseconds later: libdragon's dispatcher clears it in the MI (`src/interrupt.c:274`) and `__rdpq_interrupt()` clears the signal `SIG_RDPSYNCFULL` (`src/rdpq/rdpq.c:443`). libdragon's RSP code waits for that acknowledgement before it sends the *next* `SYNC_FULL` (`RDPQCmd_SyncFull`, `src/rdpq/rsp_rdpq.S:553-554`), but not before it gives the RDP its next buffer: `RSPQCmd_RdpSetBuffer` (`include/rsp_queue.inc:843-880`) and the buffer switch in `RDPQ_Send` (`include/rsp_rdpq.inc:98-107`) wait only until the RDP's busy bit is clear and then write `DP_END` and `DP_START` at once. So the RDP can be drawing again when the acknowledgement arrives.

On the Analogue 3D the RDP can then stop for good. The crash screen that follows 200 ms later reads `RSP CRASH | rsp_queue | display_get`, "RDP CRASHED: the code triggered a RDP hardware bug", with `DP_STATUS` 0x740 (busy, DMA busy, start and end valid), `DP_CURRENT` inside the buffer the RDP was reading and a second buffer pending that it never takes; the RSP waits for that slot to free, and the CPU for a framebuffer. In the ten dumps read, the RDP's read position lay within one stretch of 13 commands: after the first rectangle drawn once the `SYNC_FULL` was over, and before the next layer's clear.

**How it shows, and how to reproduce it.** A frame needs a `SYNC_FULL` in its middle, the RSP reaching its next RDP buffer switch before the RDP has finished that `SYNC_FULL`, and RDP work right after it. The engine had exactly one such frame: the first dialog of a scene. The text box's first offscreen layer is then only cleared (it has no page text yet), so the layer is `rdpq_attach()`, one fill rectangle and `rdpq_detach()` (a `SYNC_FULL`); the frame goes on with the name plate and the box (blended rectangles on the framebuffer) and a second layer whose text runs a font's block, which is the buffer switch. On later opens the first layer holds text, whose own font block makes the RSP wait for the RDP, and the acknowledgement comes before the RSP gets there.

| Build (console, 3Dos 1.7.0, Unleashed+, debug) | Result |
|---|---|
| The tour's Dialog Soak (60 opens, the text box reset before each), `make TOUR=1 RDP_SETTLE=0` | the RDP stops after 4 opens |
| The same stress as a two-minute ROM (360 opens), three runs | stops after 1 and 4 opens (built with `HOLD_RELEASE=1`), after 4 (the release off) |
| The same without the RSP span instrument (`ENGINE_RSP_SPAN` 0), one run | stops after 20 opens |
| A loop of scene switch and dialog, as a game does it, four ROMs | each stops at its 6th to 10th scene's first dialog (4 stops in 31 passes) |
| Dialogs opened over and over in one scene (the layer holds text), seven ROMs | more than 2,000 opens, none |
| `rdpq_sync_pipe()` before the `rdpq_detach()` | stops after 2 opens |
| The RSP waiting until the RDP is idle after the `rdpq_detach()` (`RDPQ_CMD_WAIT_IDLE`), without the CPU | stops after 9 opens |
| With the wait below after the `rdpq_detach()` | 360 opens, none (the release on, and off); the tour's 60, none (two tours) |

Logs: `docs/benchmarks/2026-12-05-p4-d48-*`. The emulator cannot show it (its RDP takes no time).

**What is known and what is not.** Known: the stop follows the commands, not the way they are delivered (the same place in the frame whether the chunk came held back in one piece or command by command); making the RSP wait for the acknowledgement removes it; making it wait only for the RDP to be idle does not, and neither does a `SYNC_PIPE` before the `SYNC_FULL`. That the acknowledgement's timing is the cause is inferred from those four facts, not seen. Not known: which of the CPU's two writes matters, why only some frames stop, and whether an original console's RDP does the same or only the Analogue 3D's (the owner's console is the Analogue 3D; an N64 was not tried). libdragon's own comments call its hold after a `SYNC_FULL` a workaround for an RDP hardware bug (`rsp_queue.inc:828-831`, `rsp_rdpq.S:596-599`): this may be the same condition, reached through the one path that does not wait for the CPU.

**In the engine.** `engine_rdp_settle()` (`src/engine/engine.h`) queues libdragon's internal command `RSPQ_CMD_TEST_WRITE_STATUS` with nothing to write and `SIG_RDPSYNCFULL` as its mask: the RSP spins until the CPU has cleared the signal, then goes on. `engine_detach()` (a nested render target's end: the UI layers) and `engine_clear_z()` (the frame's Z clear, whose fence is a `SYNC_FULL`) call it. Measured cost: none (the RSP span of 28 benchmark steps +0.4 µs on average, CPU within 0.02 ms). `tools/check_rdp_sync.sh` (CI) refuses a bare `rdpq_detach()`, `rdpq_fence()` or `rdpq_sync_full()` in engine or game code and compares the command's number with libdragon's table ([ENGINE.md](ENGINE.md#after-a-sync_full-inside-a-frame-d48)).

**Suggested fix.** Where `RSPQCmd_RdpSetBuffer` and `RDPQ_Send` wait for the RDP because `RDPQ_SYNCFULL_ONGOING` is set, wait for `SP_STATUS_SIG_RDPSYNCFULL` to clear as well, as `RDPQCmd_SyncFull` does.

## By design, but worth knowing

Not defects: limits and rules of the library that cost this project time. Each is explained where the engine meets it.

- **A mixer channel is limited to the output rate unless raised**, and release builds do not check: a faster sound asserts `frequency … exceeds configured limit` in a debug build when it starts. Opus is always 48 kHz. `snd_init()` raises each channel group's limit to its fastest sound (D30, [AUDIO.md](AUDIO.md)).
- **Compressed `.wav64` audio seeks only to skip points**, and there are none unless `audioconv64 --wav-seek` adds them: muted music restarts from the top ([AUDIO.md](AUDIO.md)).
- **Any `.wav64` use links the Opus and ULC decoders** (about 40 KB); decoding Opus needs the full decoder (about 94 KB more RAM), which the engine makes opt-in (`make SND_OPUS=1`).
- **After every `SYNC_FULL` the RDP is handed nothing until the RSP's next buffer switch or next `SYNC_FULL`** (a workaround for an RDP hardware bug; the exact rule is finding 11). The CPU stalls on it unless the frame is recorded into a queue first: the engine's frame queue (D38, [ENGINE.md](ENGINE.md), [HARDWARE.md](HARDWARE.md)).
- **While an rspq queue records**, `rspq_wait()`, syncpoints, deferred calls, `rspq_block_begin()` and `rspq_overlay_register()` assert; `rspq_block_run()` is allowed ([ENGINE.md](ENGINE.md)).
- **`rdpq_tex_upload_sub()` keeps tile coordinates in the whole image's space**, and tile coordinates stop at 1023: an image wider than 1024 texels asserts. The sky's 1280-texel panorama loads its pieces by hand ([SKY.md](SKY.md)).
- **The outlined built-in fonts leave the alpha bit clear when drawn offscreen** (they blend with coverage in place of the alpha test), so a blit of cached text skips them: text cached in a `UiLayer` needs a plain monochrome font ([UI.md](UI.md#fonts-for-cached-text)).
- **VI registers are written after every vblank handler has run**: a handler that reads the hardware register sees the previous frame's value; `vi_read()` returns libdragon's copy, the value about to be shown (D36, [HARDWARE.md](HARDWARE.md), [DISPLAY.md](DISPLAY.md#how-a-change-reaches-the-vi)).
- **`libdragon`'s own RSP profiler cannot be used at this pin**: with `RSPQ_PROFILE=1` the audio mixer's RSP code overflows DMEM by 8 bytes ([PROFILING.md](PROFILING.md)).
- **In 2-cycle mode a lone blender formula goes into the second pass** (`include/rsp_rdpq.inc:498-510`: the first pass becomes a pass-through). Fog alone on an opaque 2-cycle material is then computed in the second pass, which takes its fog factor from the next pixel (the validator warns, `rdpq_debug.c:1129-1130`). The material effects' bind adds a pass-through second pass so that fog stays in the first ([RENDERING.md](RENDERING.md), "Material effects"); libdragon then selects its transparent Z mode for that material, which is the same picture while RDP anti-aliasing is off.
- **Interpolated mipmaps do not work with a two-pass combiner**: libdragon's RSP code asserts (`RDPQ_ASSERT_MIPMAP_COMB2`, `include/rsp_rdpq.inc:357-359`). A material has mipmaps or a detail texture, not both, and `rdpq_sprite_upload()` of a sprite with mip levels turns interpolation on by itself: set the plain combiner first.
- **The mixer allocates a channel's sample ring the first time a sound plays on it and keeps it** (`src/audio/mixer.c:1080-1088`, `malloc_uncached`): 4,080 bytes per voice for the demo's 22 kHz VADPCM effects, up to about 33 KB once all eight voices have played. The heap therefore steps up by about 4 KB at moments that depend on timing: not a leak (found with an allocation trace in S11b; [PROFILING.md](PROFILING.md)).
- **`rspq_queue_run()` does not flush, and a running RSP reads ahead**: the call is written without waking the RSP (`src/rspq/rspq.c:1589-1616`), but an RSP that is still running fetches its commands again at every call, jump and return, so it can run commands the CPU wrote since it last woke, including a frame's first command before the CPU has finished submitting the frame. The RSP span's bookkeeping is keyed by syncpoint id for that reason.
- **No public call says which syncpoint an SP interrupt belongs to**: the engine's handler reads libdragon's internal counter `__rspq_syncpoints_done[0]` (`rspq.c:404`), a third internal name on the upgrade checklist.
- **With the validator on, the RSP raises an interrupt at every RDP buffer switch and waits for the CPU to acknowledge it** (`rsp_queue.inc:858-875`, `rspq.c:522-525`): another reason frame timing under the validator means nothing (finding 1).
- **`timer_init()` is reference-counted** (`src/timer.c`), and the joypad code already holds a reference: pair every `timer_init()` with a `timer_close()`.
- **`get_memory_size()` also marks the expansion-pak warning as handled** (`src/n64sys.c:198-205` sets `__expanded_memory_asserted`; `src/system.c:1168-1172` warns once when the heap grows past 4 MB less the stack unless it is set): code that only needs the size reads `__boot_memsize` (declared in `include/n64sys.h`) as `particle.c` and `shadow_ground_int.h` do, so a game that never checked keeps its warning.
- **The standard Z mode turns "transparent" whenever the blender is on** (`include/rsp_rdpq.inc:650-664`, "ZMODE OPAQUE/TRANSPARENT SWITCHING": with `SOM_BLENDING` set and neither interpenetrating nor decal Z mode chosen, the RSP sets the transparent mode). Its test passes a pixel only strictly in front of the stored depth, without the opaque mode's tolerance of a surface's slope. The blended shadows depend on it (Phase 4 SH1, [LIGHTING.md](LIGHTING.md#blended-shadows)): a blended shadow needs its lift as a hard one does, and `ShadowBlend.once` (the pass writes Z) relies on it to fail a second triangle of the same plane where the depth's rounding allows. The material effects' pass-through second pass meets the same switch (above).
- **`rdpq_mode_combiner()` is inline and builds its 1-pass mask at the call** (`include/rdpq_mode.h:482-507`): with a constant combiner the compiler folds the eight tests to two constants; with a combiner chosen at run time (a variable, `soft ? A : B`) it compiles them all, in 64-bit arithmetic, at the call. Call it once per constant combiner in each branch instead (`shadow_ground_blend.c`'s pass mode does).
- **Fixed upstream already:** the RSP crash in `rspq_highpri_sync` (D28, a race between the mixer's high-priority work and a buffer switch) is fixed by libdragon `7c57c409d`, which the pin includes.

## After a libdragon upgrade

Go through the findings again; an upgrade may fix one, and a workaround that is no longer needed is cost or a limit a game could lose.

| Finding | Check | If it is fixed |
|---|---|---|
| 1 (D18) | `grep -n FIXME libdragon/src/rdpq/rdpq_debug.c`; Bench = UI with `BENCH_VALIDATOR=1` on the console: `VI WARNING` lines, torn flips | drop the tearing notes in DEBUGGING.md and HARDWARE.md |
| 2 (D31) | Bench = Audio with `SND_OPUS=1` and `fresh_ring()` disabled | remove `fresh_ring()`; effects may mix encodings |
| 3 (D46) | one Opus effect on two voices in ares | Opus effects may overlap; update AUDIO.md and EXTENDING.md |
| 4 (gamma) | the build: the static assert on `GAMMA_CORRECT` in `engine.c` fails when the constant changes | use `GAMMA_CORRECT` again (`display_opts.c`) |
| 5 (D44) | `grep -n 0x201 libdragon/src/display.c`; the two-photo check of DISPLAY.md | rewrite DISPLAY.md's section |
| 6 (D42) | Bench = UI under the validator with the split in `ui_blit.c` disabled: 9 errors at step 50 | the split can go |
| 7 (text mode) | menu rows after reopening the menu with `text_draw()`'s mode call removed | the call can go (it costs one mode command per print) |
| 8 (wait loop) | Debug → RDP Log → Capture with the capture's own wait removed | the extra wait can go |
| 9 (tiles in use) | the link: `__rdpq_autosync_use` is an internal symbol the engine declares itself (`texture_fx.c`), and a rename fails the build; the `FIXME` in `rdpq_tri.c`; Bench = Material under the validator with `texture_tiles_in_use()` disabled | the marking can go |
| 10 (deferred flags) | read `__rspq_call_deferred()` | nothing to change in the engine |
| 11 (the hold) | read `RDPQCmd_SyncFull`, `RSPQCmd_RdpSetBuffer` and the triangle code's `DP_END` writes; Bench = T3D's fence steps on the console (`rsp_start_wait_ms`, the RDP-clear steps) | rewrite RENDER_PATHS.md section 3's frame model and HARDWARE.md |
| 12 (handler list) | read `__register_callback`; the link fails if `__rspq_syncpoints_done` is renamed | the interrupt-off wrapper can go |
| 13 (D48) | `tools/check_rdp_sync.sh` (CI: the internal command's number); on the console the control tour `make TOUR=1 RDP_SETTLE=0`, which stops in its Dialog Soak | if the control runs through three times, libdragon waits itself: `engine_rdp_settle()` can become empty (keep `engine_detach()` as the one name) |
| `__boot_memsize` (by design, above) | the build: `particle.c` and `shadow_ground_int.h` read it, a rename fails the compile; read `get_memory_size()` | if it no longer sets the warning's flag, call it instead |
| Z mode with blending (by design, above) | read "ZMODE OPAQUE/TRANSPARENT SWITCHING" in `include/rsp_rdpq.inc`; the Tiny3D example's tour (`make GAME=examples/t3d TOUR=1`: its Shadow Style pictures, `t3d_style_once_projected` with the lantern's overlaps gone) and `make VALLEY=1 VALLEY_SHADOW=4` (the light check's `sunset_stack`: one even shadow per lantern) | if blending no longer switches the Z mode, `ShadowBlend.once` and the valley's stacked and depth styles need `rdpq_mode_zmode()` with the transparent mode set by hand (`shadow_ground_blend.c`); rewrite LIGHTING.md's "Depth" and "Overlaps" |

Also after an upgrade: `libdragon make clean` (asset formats), the layout checkers (`hot_text.py`, `hot_data.py`: they name libdragon symbols and sections), the golden RDP capture, and a full benchmark baseline ([WORKFLOW.md](WORKFLOW.md), [HARDWARE.md](HARDWARE.md)).
