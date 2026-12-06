# Display Options (Phase 3 S11a)

The video interface (VI) reads the finished framebuffer from RDRAM every frame and turns it into the TV signal. On the way it can resample, anti-alias, de-dither and gamma-correct the picture. These options choose that processing at run time: Start → Settings → **VI Filter** and **Gamma**, or `engine_set_vi_filter()` / `engine_set_gamma()` (`src/engine/engine.h`). The resolution (320×240), the depth (16-bit) and triple buffering stay fixed (`engine_config.h`).

The boot default is **Bilinear, Gamma Off**, exactly what `display_init()` set before S11a, so every earlier benchmark ran in it and stays comparable.

## The options

| Choice | libdragon preset | VI_CTRL bits set | VI_CTRL & mask | X_SCALE |
|---|---|---|---|---|
| VI Filter = Off | `FILTERS_DISABLED` | AA mode 3 (none) | `0x00300` | `0x201` |
| VI Filter = **Bilinear** (default) | `FILTERS_RESAMPLE` | AA mode 2 (resample) | `0x00200` | `0x200` |
| VI Filter = AA | `FILTERS_RESAMPLE_ANTIALIAS` | AA mode 0 (resample + AA, fetch always), divot | `0x00010` | `0x200` |
| VI Filter = AA+Dedither | `FILTERS_RESAMPLE_ANTIALIAS_DEDITHER` | AA mode 0, divot, dedither (bit 16) | `0x10010` | `0x200` |
| Gamma = **Off** (default) | `GAMMA_NONE` | – | `+0x0` | |
| Gamma = On | bit 3 itself (see [Limits at this libdragon version](#limits-at-this-libdragon-version), "Gamma") | gamma | `+0x8` | |
| Gamma = On+Dither | `GAMMA_CORRECT_DITHER` | gamma, gamma dither (bit 2) | `+0xC` | |

The mask is `DISPLAY_CTRL_MASK` (AA mode, divot, dedither, both gamma bits); a mode's value is the filter's plus the gamma's (AA+Dedither with On+Dither: `0x1001C`). The rest of VI_CTRL is libdragon's: pixel advance `0x3000` and the 16-bit type `0x2`, so the `DISPLAY` rows show e.g. `0x03202` for the default. Twelve combinations, all different, all accepted by libdragon's VI validator (no `VI WARNING` in ares).

What each does on an N64:

- **Off**: no resampling. The VI shows each of the 320 pixels as two of the 640 dots of a line, as they are: the sharpest picture, hard pixel edges. libdragon raises X_SCALE from `0x200` to `0x201` at every vblank in this mode: without resampling, a 16-bit framebuffer of 320 pixels or fewer hits a VI bug on NTSC consoles (libdragon issue #66), and `0x201` avoids it. It is not quite invisible, and Off does not sit where the other modes do: see [Off and the picture's position (D44)](#off-and-the-pictures-position-d44).
- **Bilinear**: the VI interpolates between neighbouring pixels while it scales 320 to 640 dots: softer, mostly horizontally.
- **AA**: on top, the VI's anti-alias pass: pixels whose stored *coverage* is partial (three bits the RDP keeps with every 16-bit pixel) are blended with the background behind them, which smooths polygon silhouettes. The divot filter then removes the one-pixel dents that pass leaves where edges cross. Both act only on partially covered pixels. libdragon uses the "fetch always" variant at 16 bpp, which makes the VI read RDRAM more often (more bus traffic for the RDP and CPU to compete with).
- **AA+Dedither**: on top, the de-dither filter: it rebuilds about 8 bits per channel from a 16-bit picture dithered with the RDP's magic-square pattern, from each pixel's neighbours. It acts on fully covered pixels.
- **Gamma On**: each channel goes through the VI's gamma curve (about a square root), which brightens dark and middle tones. It expects linear colour; this engine's assets are sRGB, so the picture looks washed out.
- **Gamma On+Dither**: as On, plus a random least-significant bit before the curve, which hides the banding the curve causes.

### What to expect in this engine

- **AA and divot have almost nothing to work on.** The engine's own drawing never turns on RDP anti-aliasing (`rdpq_mode_antialias`; `rdpq_set_mode_standard()` starts with it off), so the RDP stores full coverage for the 3D scene, the sky and the UI panels, and the VI finds no edges there: the 3D picture should look as with Bilinear. Seeing AA on polygons needs `rdpq_mode_antialias()` in the drawing code (`src/render/`, pinned: a later stage).
- **The exception: the debug fonts.** `FONT_DEBUG_MONO` and `FONT_DEBUG_VAR` are libdragon's outlined builtins, and rdpq draws that font type with `rdpq_mode_antialias(AA_REDUCED)` and the alpha multiplied by coverage (`SOM_BLALPHA_CVG_TIMES_CC`; `libdragon/src/rdpq/rdpq_font.c:65-80`), so their glyph edges may be stored with partial coverage, which the VI's AA pass blends with whatever lies behind. They draw the benchmark's two status lines at the bottom of the screen (in Bench = Display: the kind and step, and the mode's name) and the testbed's status line (Reset Soak, Menu Sweep). The Showcase and Legacy HUDs, the menu and the debug overlay pages use the plain UI fonts (`FONT_UI_*`) and should not change. rdpq_text's "AA fix" (a transparent rectangle behind each print) exists for this and is off in this engine (`TEXT_AA_FIX`, `src/ui/text.c`). Unverified on the console: in AA and AA+Dedither, compare the benchmark's status lines with Bilinear for smeared, doubled or haloed glyph edges, and the HUD and overlay text as the unchanged reference.
- **De-dither has no dither to undo.** The RDP does not dither here either (`rdpq_set_mode_standard()` starts with `DITHER_NONE_NONE`, and the sky band sets it explicitly). On flat colours de-dither changes nothing; on 16-bit gradients (the sky's bands) it may soften the steps slightly, or not at all. RDP dithering (`rdpq_mode_dithering`) is a render-mode change inside pinned drawing code and out of S11a's scope.
- **Off against Bilinear** is the clearest difference: the HUD text and the pillars' vertical edges. Off also moves the picture by half a dot, in opposite directions left and right of x ≈ 256 (D44, below).
- **Gamma On** brightens everything visibly (ares shows it); it is for linear-light assets (`mksprite --gamma`, `LINEAR16` / `LINEAR32` in libdragon's `graphics.h`).

## Off and the picture's position (D44)

The owner saw it at the TV first (Analogue 3D, HDMI): with VI Filter = Off the picture sits "about one pixel" further sideways than with Bilinear, AA or AA+Dedither. Software cannot correct it cleanly; this is what it is, in the VI's registers.

**Status (2026-12-04): confirmed, documented, no fix.** The owner looked again at the TV: the pixels shift when the VI filter is off. D44 is closed as behaviour of the Off mode at 320 pixels, which comes from libdragon's workaround for a VI hardware bug ([LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md), finding 5). What the TV check did not record is the direction on each side of the seam and the size, so the arithmetic below is confirmed in ares only; the two-photo comparison at the end of this section would settle whether the Analogue 3D's scaler adds to it. Nothing depends on it: use Off knowing its picture is not aligned with the other modes.

**Same registers apart from X_SCALE.** Logged in ares from libdragon's copies in Bilinear and in Off: `H_VIDEO` `0x006C02EC` (the active picture from dot 108 to 748, 640 dots, the NTSC default without borders), `V_VIDEO` `0x00230203`, `Y_SCALE` `0x400`, `VI_WIDTH` 320 in both; `X_SCALE` `0x200` in Bilinear, `0x201` in Off, its sub-pixel offset field (bits 16–27) 0 in both. So the picture's start is the same; what differs is how the 640 dots of a line sample the 320 pixels.

**The arithmetic.** X_SCALE is the step through the framebuffer per output dot, in 1/1024 of a pixel; output dot *j* (0–639) reads framebuffer position *x* = *j* × X_SCALE / 1024.

- Bilinear, AA, AA+Dedither (`0x200`, resampling): *x* = *j* / 2. Even dots show a pixel exactly, odd dots the average of two neighbours, so pixel *p* is centred on dot 2*p*.
- Off (`0x201`, no resampling, nearest pixel): dot *j* shows pixel ⌊*j* × 513 / 1024⌋. For *p* ≤ 255 that is dots 2*p* and 2*p* + 1, centred on 2*p* + ½: **half a dot to the right** of the resampled picture. The extra 1/1024 per dot adds up to a whole dot at dot 512: pixel 256 gets one dot only, and from pixel 257 on pixel *p* is on dots 2*p* − 1 and 2*p*, centred on 2*p* − ½: **half a dot to the left**. The last dot, 639, reads position 320.1, the pixel after the line's end (in this engine's framebuffers the first pixel of the next line); the resampled modes blend half of it into that dot.

So, against Bilinear: **x < 256 (four fifths of the picture) moves ½ dot right, x > 256 moves ½ dot left, and column 256 is shown one dot wide instead of two**. Half a dot is a quarter of a framebuffer pixel, 1/1280 of the picture's width. Whether that is what the owner saw depends on what "about one pixel" meant, which the report does not say: as HDMI pixels at 1080p (a 4:3 picture 1,440 pixels wide) half a dot is about 1.1 of them, a match; at 4K (2,880 wide) about 2.25 of them; and if it meant one game pixel (two dots), the model is four times too small, and something else (the Analogue 3D's own handling of the mode) would have to supply the rest. The model moves four fifths of the picture, everything left of x ≈ 256 and so the left-aligned HUD, the same way, which fits "the whole picture shifts"; the part right of it moves the other way. AA and AA+Dedither resample exactly like Bilinear, so they sit where Bilinear does (as seen: "hardly different"). Both parts of the shift belong to Off at 320 pixels: the half dot to point sampling against interpolation (a framebuffer pixel's two dots have their centre between them, an interpolated pixel's on its even dot), the seam and the left half dot past it to libdragon's `0x201` workaround (with `0x200` the whole picture would sit ½ dot right).

**Measured in ares** (its VI emulation, pictures of the ares window, the viewer's HUD in Bilinear and in Off; a picture's sub-pixel shift fitted over the text's columns): every segment of text left of the seam +0.50 window pixels (+0.43 dot at ares's 1.17 window pixels per dot), every one right of it −0.50, the seam between framebuffer x 258 and 263 where the text allowed a cut (the arithmetic: 256.5); two Bilinear pictures 26 s apart 0.00. That is the arithmetic above. Whether the Analogue 3D's VI and scaler do the same is for the TV to say (below); pictures sent from the console are taken from RDRAM, before the VI, and cannot show it.

**Why there is no compensation.** A correction would have to move the two parts in opposite directions by half a dot. `H_VIDEO` moves the whole picture by whole dots, twice the error, and the right part the wrong way. The only finer control is X_SCALE's sub-pixel offset, and in this mode libdragon rewrites the whole register with `0x201` at every vblank (`display.c:244`): an offset would have to fight it; and a nearest-pixel sampler cannot show a half-dot shift anyway, an offset only moves where its one-dot step falls (an offset of ¼ pixel moves the seam to x ≈ 128). Avoiding the workaround (`0x200` with H_START ≥ 128, the other condition of libdragon's VI check) means programming the VI by hand behind `display_change()`, which the engine does not do ([How a change reaches the VI](#how-a-change-reaches-the-vi)). So it is inherent to Off at a 320-pixel 16-bit framebuffer at this libdragon version.

**Choosing a default filter.** Bilinear (the engine's default) and the AA modes put every pixel in the same place; Off is the sharpest, but its picture is not aligned with theirs and has the one-dot step at x ≈ 256. A game that switches between them at run time (as the Settings tab allows) shows the shift; a game that ships Off as its only mode shows only the step, which matters for one-pixel lines and regular patterns crossing x ≈ 256 (a grid, a dithered UI panel) and for the rightmost column, which in Off shows the next line's first pixel. Uniformly sharp pixels without the step need a framebuffer wider than 320 (at 640 pixels X_SCALE is `0x400` and libdragon needs no workaround), which this engine does not offer yet (the screen size is fixed, `engine_config.h`).

**At the TV** (the comparison that would measure direction and size; not yet made, and not needed to use the option):

1. Debug → Scene = Viewer, A to stop the turntable, Settings → VI Filter = Bilinear, close the menu. Fix the positions of the bottom line's first word `D:mesh` (left edge) and last word `St:menu` (right edge) against something that does not move: a phone photo from a tripod, or the TV's own zoom. The size to judge against: the vertical strokes of those letters are one game pixel (two dots) wide, so half a dot is a quarter of a stroke.
2. Settings → VI Filter = Off, close the menu, same photo. Expected from the VI: `D:mesh` about a quarter of a stroke to the right, `St:menu` about a quarter of a stroke to the left (the line half a stroke shorter), and maybe a thin column of another colour at the picture's right edge. Read both direction and size:
   - opposite directions, a quarter stroke each: the VI model above; inherent, nothing to correct;
   - both the same way by about a quarter stroke (half a dot): not the model, and `H_VIDEO` cannot correct it either (it moves by whole dots, twice that);
   - both the same way by about half a stroke or a whole stroke (one or two dots): the Analogue 3D handles Off differently; a whole-dot `H_VIDEO` offset for Off becomes worth a named setting;

   report which, with the TV's output resolution.

## How a change reaches the VI

`engine_set_vi_filter()` / `engine_set_gamma()` only record what is wanted (`DisplayTracker`, `src/engine/display_opts.c`). At the top of the next frame, before `display_get()`, the engine compares that with what it last requested; a difference goes to libdragon's `display_change()` with the same resolution, depth and buffer count, and a `DISPLAY,request` row is printed. The engine then reads libdragon's copy of VI_CTRL (`vi_read`) once per frame until it shows the new bits (`DISPLAY,applied`, with the frames it took: 2–3 in ares) or 30 frames have passed (`DISPLAY,timeout`). With nothing pending the per-frame cost is three compares. The display is never closed and reopened: the engine's vblank handler stays installed after the display's and before the joypad's (D36, [INPUT.md](INPUT.md)), and the frame queue keeps its framebuffers.

What libdragon does (submodule at `39d0d6096`):

- **`display_change()`** (`src/display.c:448-487`) allocates nothing: it stores the new configuration and a countdown of the frames already queued (`pending_vi_frames_left = display_queue_count`, line 480).
- **Every vblank**, the display's handler `__display_callback()` (`display.c:200-246`) shows the next ready framebuffer in FIFO order. When the countdown has run out, i.e. at the flip of the first frame drawn after the call (lines 220-227), it applies the configuration with `apply_display_vi_config()` (lines 252-352): interlace off, `vi_set_gamma()`, the filter preset's AA mode, divot and dedither (`vi_set_aa_mode/_divot/_dedither`), the borders, and the 320-pixel workaround flag (line 351). Then, at every vblank whether a new frame came or not, `vi_show()` for the frame on screen and, with the workaround, `vi_write(VI_X_SCALE, 0x201)` (lines 243-244).
- **`vi.c` keeps a copy of every VI register** (`__vi_cfg`). `vi_write*()` and the `vi_set_*()` setters change the copy and mark the register pending; `__vblank_interrupt()` (`vi.c:185-220`) writes the pending registers to the VI after every vblank handler has run. `vi_read()` returns the copy (`vi.h:538-540`), so it shows a change as soon as libdragon makes it; the VI latches it at that same vblank.
- **What persists from vblank to vblank.** `vi_show()` (`vi.c:435-458`) writes the origin, the width, only the type bits of VI_CTRL (a masked write, line 395) and both scales (X_SCALE back to `0x200` for 320 pixels, line 455), and `vi_blank(false)` rewrites VI_CTRL from the copy (line 686). So filter and gamma bits set with `vi_set_*()` would survive, but X_SCALE would not: an AA mode of none set by hand at 320 pixels runs without the `0x201` workaround, and the next `display_change()` overwrites any bit set by hand. That is why the engine uses `display_change()`, libdragon's supported way.
- **Validation.** Debug builds check VI_CTRL at every vblank (the display handler's `vi_show()` rewrites it; `vi_write_maybe_flush()` → `__vi_validate_config()`, `vi.c:108-183, 322-337`) and print `VI WARNING` lines for known-bad combinations, e.g. AA mode none with X_SCALE ≤ `0x200` (line 147). None of the twelve modes triggers one.

### Limits at this libdragon version

- **No de-dither without resampling.** `FILTERS_DEDITHER` asserts at widths up to 320 (`display.c:300-304`); by hand it would need AA mode none and the `0x201` workaround, which libdragon only sets for `FILTERS_DISABLED`. Not offered.
- **Divot comes with AA.** libdragon's presets turn it on with the AA pass and never alone; without AA it does nothing (`vi.c:152`).
- **Gamma: libdragon's `GAMMA_CORRECT` sets the dither bit, not the gamma bit.** In VI_CTRL bit 3 is gamma and bit 2 gamma dither (libultra: `VI_CTRL_GAMMA_ON 0x8`, `VI_CTRL_GAMMA_DITHER_ON 0x4`; libdragon itself used `0x8` / `0xC` until 2025). libdragon's commit `ce46e61e0` ("display: refactor to work on top of vi.h", 2025-04-30) defined `VI_GAMMA_ENABLE = (1<<2)` (`vi.h:415`) and `GAMMA_CORRECT = VI_GAMMA_ENABLE`, so `GAMMA_CORRECT` now turns on only the dither, without the correction (in ares: no visible change). `GAMMA_CORRECT_DITHER` (`0xC`) is still right. The engine passes bit 3 itself for On (`display_gamma_bits()`; `vi_set_gamma()` writes it under its `0xC` mask) and `GAMMA_CORRECT_DITHER` for On+Dither. A static assert in `engine.c` fails when libdragon changes `GAMMA_CORRECT`: then revisit `DISPLAY_GAMMA_ON`. Written up for a report in [LIBDRAGON_FINDINGS.md](LIBDRAGON_FINDINGS.md) (finding 4).
- 32-bit colour, interlaced and higher resolutions are not offered: the resolution stays 320×240 (`fill_records` and others use the screen size as constants; ROADMAP_v2 §7.3).

## Measuring

**`DISPLAY` rows** (`engine.c`, debug builds): one at boot, one per request, one when it applied (or timed out).

```
DISPLAY_HDR,event,filter,gamma,frames,vi_ctrl,vi_ctrl_hw,vi_x_scale,expected_ctrl,ctrl_ok
DISPLAY,boot,bilinear,off,0,0x03202,0x03302,0x200,0x00200,1
DISPLAY,request,off,off,0,0x03202,0x03202,0x200,0x00300,0
DISPLAY,applied,off,off,3,0x03302,0x03302,0x201,0x00300,1
```

`vi_ctrl` and `vi_x_scale` are libdragon's copies (`vi_read`), `vi_ctrl_hw` is the VI_CTRL register itself, `expected_ctrl` the mode's bits under the mask, `ctrl_ok` whether `vi_ctrl` has them, `frames` the frames since the request. At boot `vi_ctrl_hw` still holds the state before the first vblank. ares does not read back bit 16 (dedither) from the register: its AA+Dedither rows show `0x03012` for `vi_ctrl_hw` against `0x13012` in the copy. On the console both should match.

**Bench = Display** (`src/scenes/bench_display.c`, not in All): every filter × gamma combination over one fixed load: 16 pillars on the floor under Clear Day's sky gradient, the camera lowered to show the horizon (Bench = Sky's view). The HUD's second line names the mode in plain words, e.g. `AA+divot, gamma on+dither, part 3/12`. `param` = (filter × 10 + gamma) × 100 + part.

- **Step length.** A benchmark step is fixed at `BENCH_WARMUP_FRAMES` + `BENCH_MEASURE_FRAMES` (60 + 240) frames, 5 s at the 60 FPS the benchmark runs at, so a mode runs as `DISPLAY_PARTS` consecutive steps ("parts") without a break: `DISPLAY_MODE_SECONDS` (60 by default) / 5 s. The seconds assume 60 FPS: steps count frames, so a slower mode would run longer (`mode_s` in the rows is the time measured). A run holds `BENCH_MAX_STEPS` (48) steps, so at 60 s a run covers four modes, and the kind's next run the next four (a run aborted with Start is repeated by the next). Order: the four filters (Bilinear, Off, AA, AA+Dedither) with Gamma Off, then with On, then with On+Dither, so the first run alone compares the filters.
- **On the console:** `make BENCH=1 BENCH_KIND="DISPLAY DISPLAY DISPLAY"` runs all twelve modes for 60 s each in one ROM: about 13 minutes with the 15-s settle. `tools/bench_split.py` writes one file per kind name, so the three runs land in one file each overwriting the last: keep the whole log, or `grep ^BENCH_DISPLAY`.
- **In ares:** `make BENCH=1 BENCH_KIND=DISPLAY BENCH_VALIDATOR=1` gives every mode one part (5 s) and runs all twelve at once (about 90 s): it checks the RDP commands, and the validator's tearing (D18) makes it no test of stability. For a short run without the validator, set `DISPLAY_MODE_SECONDS` to 5 in `bench_display.c`.
- **Every benchmark runs in the boot display.** The benchmark scene forces Bilinear and Gamma Off at the start of every run, whatever the player chose, ends its `BENCH_META` row with the mode in force (`…,vi_filter=bilinear,gamma=off`), and puts the player's options back when the run ends. Bench = Display sets its modes over that and, when the run leaves it, puts the forced default back before the scene restores the player's.
- A run's first 10 frames, its scene load, are not counted and show the default; its first mode starts after them. The kind also puts the sky and the camera back.

```
BENCH_DISPLAY_HDR,kind,step,param,mode,filter,gamma,part,parts,mode_s,vi_ctrl,vi_ctrl_hw,vi_x_scale,ctrl_ok,
                  x_scale_ok,switch_frames,presents,late,torn,fps,cpu_avg_ms,cpu_max_ms,rdp_busy_ms,
                  wait_display_ms,mode_presents,mode_late,mode_torn
```

One row per part: the mode (0–11 in run order), its seconds so far, the VI registers read back and whether they match (`ctrl_ok`, `x_scale_ok`), the frames the switch took (`switch_frames`: from the request to VI_CTRL showing it; 0 when no switch happened, as in a run's first mode when it is the default already in force; parts 1..N repeat part 0's value, since no new switch happens), the part's flips (warm-up included) with the late and torn ones, the measured frames' FPS, CPU (average and maximum), RDP busy (the profiler's average) and wait for a framebuffer, and the mode's totals over its parts so far. The scene's own `BENCH`, `BENCH_PRESENT` … rows follow every part as usual. The warm-up's flips are read at the first measured frame, which costs that frame ~0.1 ms of CPU (in `cpu_max_ms` at most).

**Pictures cannot judge a mode.** A picture sent from the console (`make BENCH_SHOTS=1`, `remote_screenshot`) is the framebuffer from RDRAM, taken before the VI: every mode looks the same in it. A picture of the ares window shows ares's own VI emulation (it shows the gamma modes), not the console's. The verdict is the TV's. On the Analogue 3D the VI output goes through its scaler, whose own picture settings apply afterwards: note them with the verdict.

### Cost table

ares, no validator, 5-s steps (indicative only): all twelve modes 59.8 FPS, CPU 10.9 ms, 0 late and 0 torn flips, `wait_display` 4.1–4.2 ms, switch 3 frames. On the Analogue 3D (2026-12-03, 3Dos 1.7.0 Unleashed+, debug ROM, 60 s a mode): 60.0 FPS and no late or torn flip in any of the twelve modes; the VI_CTRL register read back equals the mode's value in every one (the de-dither bit included); CPU 5.99–6.05 ms against 5.99 for the default; RDP busy time 3.58 ms, +0.05 with AA and +0.08 with AA+Dedither; a switch takes three frames ([BENCHMARKS.md](BENCHMARKS.md), "S11a"). **The owner's verdict at the TV (2026-12-03, Analogue 3D on 3Dos 1.7.0, HDMI):** Bilinear against AA: minimal, if any difference at all. De-dither smears the picture a little, noticeable only with the console's own "clean" display filter; with its BVM/PVM filters on, even less. The one clear difference is **Off: the whole picture shifts about one pixel horizontally** against the filtered modes (D44; explained in [Off and the picture's position](#off-and-the-pictures-position-d44), Phase 3 S12c). Gamma was not commented on. The table's columns, for later sittings:

| Mode | VI_CTRL (copy) | FPS | CPU avg ms | RDP busy ms | wait_display ms | Late / torn in 60 s | On the TV |
|---|---|---|---|---|---|---|---|
| Bilinear, gamma off (default) | `0x03202` | | | | | | |
| Off, gamma off | `0x03302` | | | | | | |
| AA, gamma off | `0x03012` | | | | | | |
| AA+Dedither, gamma off | `0x13012` | | | | | | |
| Bilinear, gamma on | `0x0320A` | | | | | | |
| Off, gamma on | `0x0330A` | | | | | | |
| AA, gamma on | `0x0301A` | | | | | | |
| AA+Dedither, gamma on | `0x1301A` | | | | | | |
| Bilinear, gamma on+dither | `0x0320E` | | | | | | |
| Off, gamma on+dither | `0x0330E` | | | | | | |
| AA, gamma on+dither | `0x0301E` | | | | | | |
| AA+Dedither, gamma on+dither | `0x1301E` | | | | | | |

## Judging the modes on the TV

1. Boot the debug ROM and go to the Showcase (Start → Debug → Scene = Showcase; a `T3D=0` ROM boots into it, the default ROM into the shrine valley) with the A3D's own picture settings as you normally use them; write them down.
2. Start → Settings, scroll down to **VI Filter** and **Gamma** (the last two rows). Options apply live while the menu is open, but the panel covers the middle of the picture: change a value with Left/Right, close the menu with A to look, open it again to go on. B closes it and puts back the values it opened with.
3. **Bilinear → Off**: look at the HUD text and the vertical edges of the pillars and arches. Off should be crisper, with hard pixel steps; Bilinear softer. Off also moves the picture by half a dot, rightwards left of x ≈ 256 and leftwards right of it ([D44](#off-and-the-pictures-position-d44): its own two-step check), and its rightmost column may show the next line's first pixel.
4. **Bilinear → AA → AA+Dedither**: expect no difference on the 3D edges (no RDP anti-aliasing, above). Look at the HUD and the debug overlay text (D-Up / D-Down cycles the pages) for smeared or doubled edges: they use plain fonts and should not change. Look at the sky's gradient bands with AA+Dedither: steps the same or slightly softer. In the Bench = Display run (step 8), watch the two status lines at the bottom in the AA modes: they use the outlined debug font, drawn with RDP anti-aliasing, the one place the VI's AA pass may show (above).
5. **Gamma Off → On → On+Dither** (any filter): On should be clearly brighter and washed out; On+Dither the same plus a fine grain in flat, dark areas (the A3D's scaler may smooth it away).
6. In every mode, watch for anything unstable: flicker, rolling, lost sync, horizontal streaks, a black or shifted picture, on the switch and over a minute.
7. Put the menu back to **Bilinear, Off** before leaving (or B).
8. For the timed run, the Bench = Display ROM: the HUD's second line names each mode while it runs for 60 s; note anything seen against the mode's name.

## Source files

| File | Purpose |
|---|---|
| [src/engine/display_opts.h](../src/engine/display_opts.h), [src/engine/display_opts.c](../src/engine/display_opts.c) | the choices, libdragon's preset and the VI_CTRL bits of each, the change tracker (pure, host-tested) |
| [src/engine/engine.c](../src/engine/engine.c) | `display_init`, the setters, `display_change()` at the frame boundary, `DISPLAY` rows |
| [src/scenes/game_settings.c](../src/scenes/game_settings.c), [src/engine/engine_options.c](../src/engine/engine_options.c), [src/scenes/game_menu.c](../src/scenes/game_menu.c) | the demo's two Settings rows; applied as system options by `engine_options_apply()` (from `game_menu_apply_system()`) in every scene with the menu |
| [src/scenes/bench_display.c](../src/scenes/bench_display.c) | Bench = Display |
| [tests/host/test_display_opts.c](../tests/host/test_display_opts.c) | host tests |
