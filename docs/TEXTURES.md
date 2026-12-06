# Texture System

The texture system loads sprite assets from the ROM filesystem into a table of numbered slots and binds them for drawing. A *TMEM owner* (Phase 3 S6) knows what the RDP's texture memory (TMEM) will hold, so a texture that is still there is not loaded again, within a draw, across draws and across frames. A slot may hold nine of the RDP's ten texel formats, all but YUV16 (Phase 4 X1: [Formats](#formats)), and the colours of a colour-indexed texture can be swapped, cycled, tinted and written while the game runs ([Palette operations](#palette-operations-phase-4-x1)).

## Architecture

```
PNG assets (assets/*.png)
       ↓  [build time: mksprite --format RGBA16, or the flags in assets/<name>.mksprite]
Sprite files (filesystem/*.sprite)
       ↓  [ROM: bundled into the .dfs]
texture_load_slot() / texture_load() → sprite_t* in one of 16 slots, described for TMEM (size, palette)
       ↓  [per draw, per visible textured face group whose slot differs from the group before]
texture_bind() → the TMEM owner (tmem.c) plans: resident? where? what to evict?
       ↓  hit: TILE0 pointed at it (or nothing at all)  /  miss: rdpq_tex_upload() at the planned address (+ the palette)
RDP samples during rasterization (TILE0)
```

## TMEM (Texture Memory)

The RDP has **4096 bytes** of on-chip texture memory. A texture must be in TMEM, whole, while it is drawn; several can be at once at different addresses, and a tile descriptor (the triangles use TILE0) says which one is sampled.

The rules that decide what fits together (libdragon's `rdpq_tex.c` at this pin, and the RDP):

- **Texels** of a non-indexed format (RGBA16, IA, I) may lie anywhere; each row is padded to 8 bytes. A 32×32 RGBA16 texture takes 2048 bytes: two fit.
- **RGBA32 texels** are split: the RDP keeps each texel's red and green in the lower half and its blue and alpha 2 KB above, at the same offset. A 32×32 RGBA32 texture takes 2048 bytes in each half: all of TMEM. Since Phase 4 X1 the owner places them (both halves at once).
- **Colour-indexed texels** (CI4, CI8) must lie in the lower half (0x000–0x7FF): the RDP reads palettes from the upper half. A 32×32 CI4 texture takes 512 bytes (16 bytes per row).
- **Palettes** go in the upper half, as a table of 256 entries in which the RDP stores each 16-bit colour four times: 8 bytes per entry. A CI4 texture uses one 16-entry palette, *palette p* (0–15), at **0x800 + 128 × p**: `rdpq_tex_upload_tlut(colours, p * 16, n)` loads it, the tile descriptor carries p, and the CI4 texel indexes within it. So a CI4 palette costs 128 bytes of TMEM (whatever the number of colours used: unused entries are simply never sampled). A CI8 palette starts at entry 0 and takes 8 bytes per colour, all of the upper half for 256 colours.
- Drawing a colour-indexed texture needs the TLUT render mode (`rdpq_mode_tlut(TLUT_RGBA16)`); drawing any other with it on reads garbage. The RDP validator checks both.

The owner plans in 128-byte blocks (one CI4 palette each). What fits at once with the 32×32 textures:

| Resident together | Layout |
|---|---|
| 2 × RGBA16 | 0x000 and 0x800 |
| 4 × CI4 | texels at 0x000, 0x200, 0x400, 0x600; palettes 15, 14, 13, 12 (0xF80 down to 0xE00) |
| 3 × CI4 + 1 × RGBA16 | CI4 texels at 0x000–0x5FF, the RGBA16 texture at 0x600–0xDFF, palettes 15–13 at 0xE80–0xFFF |
| 1 × CI8 (32×32, 256 colours) + 1 × CI4 | not at once: the CI8 palette takes the whole upper half |
| 1 × RGBA32 16×16 + 1 × CI4 | the RGBA32 texture at 0x000 and 0x800 (512 bytes each), the CI4 texels at 0x200, palette 15 |
| 8 × I4 or IA4, 4 × I8 or IA8 | anywhere, 512 or 1024 bytes each |

## Formats

A texture slot takes nine of the RDP's ten texel formats, all but YUV16 (Phase 4 X1; until then the engine planned RGBA16 and CI4 and loaded RGBA32 whole at every bind). The format is chosen per texture, by the one line of its sidecar `assets/<name>.mksprite` ([Asset Pipeline](#asset-pipeline)), and nothing else changes: the same `texture_load_slot()`, the same `Material.texture_slot`, `BillboardData.texture_slot` or sheet. Fewer bits per texel is less TMEM, so more textures stay resident at once or a texture can be larger, and less RDRAM read per load.

### What each format is for

| Format | Bits | A texel holds | Sidecar | Source PNG | For |
|---|---|---|---|---|---|
| RGBA16 | 16 | 5-bit red, green, blue, 1-bit alpha | `--format RGBA16` (also the default without a sidecar) | any | colour textures, a one-bit cut-out |
| RGBA32 | 32 | 8-bit red, green, blue, alpha | `--format RGBA32` | RGBA | full colour with smooth alpha; small (32×32 fills TMEM) |
| CI4 | 4 | an index into 16 RGBA16 colours | `--format CI4` | at most 16 colours (an indexed PNG keeps its index order) | most textures; palette effects |
| CI8 | 8 | an index into 256 RGBA16 colours | `--format CI8` | at most 256 colours (likewise) | many colours; long palette cycles |
| IA4 | 4 | 3-bit intensity, 1-bit alpha | `--format IA4` | grey with alpha | tinted shapes with a cut-out: foliage, fences, lettering |
| IA8 | 8 | 4-bit intensity, 4-bit alpha | `--format IA8` | grey with alpha | tinted soft-edged shapes: smoke, light shafts, glows |
| IA16 | 16 | 8-bit intensity, 8-bit alpha | `--format IA16` | grey with alpha | smooth tinted shapes and gradients |
| I4 | 4 | 4-bit intensity (the alpha too) | `--format I4` | grey (a colour one is turned into its brightness) | tinted greyscale detail; glows where bright is opaque |
| I8 | 8 | 8-bit intensity (the alpha too) | `--format I8` | grey (likewise) | smooth greyscale: smoke, glows, light maps |

mksprite keeps a grey PNG's levels as they are and turns a colour one into its luminance, stretched to the full range; an IA format needs a grey PNG with an alpha channel (colour type 4), which a paint program writes as "greyscale with alpha". Every texture of `assets/bench/formats/` is an example of its format (made by `tools/gen_texfmt_assets.py`, which shows how to write each kind of PNG).

### How the drawers use them

Every drawer that binds a slot draws every format: meshes (`mesh_draw()`), billboards, textured particles and sprite sheets bind through `texture_bind()`, which plans the texture with the TMEM owner whatever its format. The combiner multiplies the texel by the lit material colour (or the sprite's or particle's colour), in colour and in alpha, so:

| | RGBA16, RGBA32, CI4, CI8 | I4, I8 | IA4, IA8, IA16 |
|---|---|---|---|
| Colour | the texel's × the lit colour | the intensity: a grey texel, tinted by the lit colour (`Material.base_color`, `BillboardData.color`, the particle's colour) | the intensity, tinted the same way |
| Opaque material | alpha unused | alpha unused (the intensity is the colour only) | alpha unused |
| Cut-out (`alpha_cutout`, every billboard) | texels of alpha 0 dropped | texels of intensity 0 dropped | texels of alpha 0 dropped |
| Translucent material (`MATERIAL_TRANSPARENCY`) | blended by alpha × opacity | blended by intensity × opacity: dark is clear, a glow | blended by alpha × opacity: a soft shape |
| Particles (alpha or additive) | colour and alpha × the particle's | intensity × the particle's colour, alpha = intensity × its alpha: soft smoke, glows | alpha × the particle's alpha |

| Drawer | Takes | Not |
|---|---|---|
| Mesh materials | every format | — |
| Material effects ([RENDERING.md](RENDERING.md#material-effects-phase-3-s11b)): repeat, scroll, detail, mipmaps, flipbooks | every format but RGBA32 | RGBA32 is drawn without its effects (its bind is its own; adding it to the effects' bind changes pinned code) |
| Billboards (cut-out) | every format | — |
| Particles, sprite sheets bound whole | every format (a sheet must fit TMEM whole for particles) | — |
| Sheets larger than TMEM (a part at a time) | every format but RGBA32 | an RGBA32 sheet larger than TMEM is refused, as before |
| Mip chains (`--mipmap BOX`) | 4-, 8- and 16-bit formats | RGBA32 with mip levels is loaded whole by libdragon at every bind |
| Tiny3D models | Tiny3D's own loader (`rdpq_sprite_upload()`), any format the model checker accepts ([ASSET_PIPELINE.md](ASSET_PIPELINE.md)) | — |

### What fits in TMEM

Bytes of TMEM a texture takes as the owner places it, and **×n**: how many such textures the owner holds at once (16 at most: its table), from `texture_format_tmem()` (host-tested in `tests/host/test_texture_format.c`):

| Format | 16×16 | 32×32 | 64×32 | 64×64 |
|---|---|---|---|---|
| RGBA16, IA16 | 512 ×8 | 2,048 ×2 | 4,096 ×1 | 8,192: does not fit |
| RGBA32 | 1,024 (512 in each half) ×4 | 4,096 ×1 | does not fit (4 KB a half) | does not fit |
| I8, IA8 | 256 ×16 | 1,024 ×4 | 2,048 ×2 | 4,096 ×1 |
| I4, IA4 | 128 ×16 | 512 ×8 | 1,024 ×4 | 2,048 ×2 |
| CI4 | 128 + 128 (palette) ×16 | 512 + 128 ×4 | 1,024 + 128 ×2 | 2,048 + 128 ×1 |
| CI8, 256 colours | 256 + 2,048 ×1 | 1,024 + 2,048 ×1 | 2,048 + 2,048 ×1 | does not fit (texels: the lower half) |

A CI8 palette takes 8 bytes per colour, in blocks of 16 colours, from palette entry 0: a CI8 texture of 40 colours takes 384 bytes of the upper half and leaves the rest to CI4 palettes, but two CI8 textures never stay resident together (both palettes start at entry 0). Which of a texture's sizes is the right one is the game's trade: the larger the texture, the fewer stay resident, and every frame of today's scenes starts with an empty TMEM anyway ([What survives from one frame to the next](#what-survives-from-one-frame-to-the-next)), so what residency saves is the loads within a frame.

### Asking about a format or a slot

```c
#include "../render/texture.h"
#include "../render/texture_format.h"

// What slot 9 holds, for a HUD line or a tool
TextureSlotInfo info;
if (texture_slot_info(9, &info)) {
    const TextureFormatInfo *f = texture_format_info(info.fmt);   // NULL for a format slots do not draw
    TextureTmem t;
    texture_format_tmem(info.fmt, info.width, info.height, info.pal_colors, &t);
    debugf("slot 9: %s %dx%d, %d bytes of TMEM, %d fit at once, %s\n", f ? f->name : "?",
           info.width, info.height, info.tmem_bytes, t.together, f ? f->use : "");
}
```

- `texture_format_info(fmt)` (`texture_format.h`, pure): the format's name, bits per texel, kind (`TEX_KIND_RGBA`, `_CI`, `_IA`, `_I`), where its texels go in TMEM (`TEX_TMEM_ANYWHERE`, `_LOW_HALF`, `_SPLIT`), its channel bits, its palette size, the sidecar line, the PNG it needs and what it is for. `texture_format_at(i)` walks all nine; the `TEX_FMT_*` numbers are libdragon's `tex_format_t` (a static assert in `texture_split.c` keeps them equal), so the header needs no libdragon and tools on the host can use it.
- `texture_format_tmem(fmt, w, h, colors, &out)` (pure): pitch, texel bytes (per half for RGBA32), palette bytes, the total, whether it fits and how many fit at once, by the owner's own rules (it places copies in a scratch `Tmem`).
- `texture_slot_info(slot, &info)` (`texture.h`): a loaded slot's format, size, palette colours, TMEM bytes, mip levels and how it is bound (`TEX_BIND_OWNER`, `_CHAIN`, `_SPLIT` for RGBA32, `_PARTS` for a sheet larger than TMEM, `_WHOLE` for a sprite libdragon loads whole at every bind). Cold code in a file of its own: a game that never asks links none of it.

### RGBA16 or CI4: the demo's textures (Phase 3 S6)

Phase 3 S6 made the slot textures CI4 where 16 colours change nothing: each was converted both ways (`mksprite --compress 0`), decoded, and its texels compared after RGBA5551 rounding (what RGBA16 keeps):

| Texture | Colours (8-bit / RGBA5551) | CI4 against RGBA16 | Ships as |
|---|---|---|---|
| `face_front`, `face_back`, `face_top`, `face_bottom`, `face_right`, `face_left` | 2 / 2 each | identical, all 1024 texels | CI4 |
| `marker` (billboard, alpha cutout) | 4 / 4 | identical, including the alpha bit | CI4 |
| `tree` (billboard, alpha cutout) | 5 / 5 | identical, including the alpha bit | CI4 |
| `crate` (showcase prop) | 25 / 16 | **786 of 1024 texels one 5-bit step off** (max 1 step, 14 distinct colours after quantising): mksprite picks its 16 colours in 8-bit space | RGBA16 |

The crate could become CI4 without a change only from a source that already has 16 RGBA5551-exact colours (an art decision). A CI4 sprite also costs 2 bytes per palette colour of RDRAM per load (516 bytes per face texture instead of 2048).

Debug ROMs keep RGBA16 twins of the eight CI4 slot textures, `rom:/tex16/<name>.sprite` (`TEX_TWINS` in the demo's `src/scenes/game.mk`, built under `build/<variant>/fs-debug/` like the audio benchmark's tracks); release ROMs do not pack them. Bench = TMEM loads them to measure RGBA16 against CI4.

## Asset Pipeline

### Build Time

Every PNG in `assets/` is converted to libdragon's `.sprite` format during the build (the Makefile uses a wildcard, so no list to maintain):

```makefile
MKSPRITE_FLAGS ?= --format RGBA16

filesystem/%.sprite: assets/%.png
    $(N64_MKSPRITE) $(call sprite_flags,$*) -o filesystem "$<"
```

`sprite_flags` is `MKSPRITE_FLAGS` unless the PNG has a **sidecar**: a file `assets/<name>.mksprite` next to `assets/<name>.png`, holding one line of `mksprite` flags that replace `MKSPRITE_FLAGS` for that sprite alone (whole flags, not added to the defaults). The sprite depends on its sidecar, so editing the sidecar rebuilds it; deleting one does not (touch the PNG, or `libdragon make clean`). For example, a 4-bit paletted texture:

```
assets/face_front.png
assets/face_front.mksprite      --format CI4
```

Sidecars: the eight CI4 slot textures above, the sky panorama (`assets/sky_panorama.mksprite`, Phase 3 S9, [SKY.md](SKY.md); not a slot texture, the sky loads and draws it itself), the sprite sheets' images, and the material-effect textures (Phase 3 S11b, [RENDERING.md](RENDERING.md#material-effects-phase-3-s11b)): `fx_water` and `fx_ripple` (`--format CI4`) and `fx_ground` (`--format CI4 --mipmap BOX`: the sprite carries its mip levels, below).

**Mipmaps.** `--mipmap BOX` makes mksprite store the texture's mip levels in the sprite: each level the one before halved, box-filtered, colour-indexed levels quantised to the first level's palette; it stops before a side under 4 texels, and when the levels would pass 4096 bytes of TMEM (a palette counted as 2 KB), so a 32×32 CI4 texture has 4 levels (32, 16, 8, 4: 736 bytes of TMEM) and a 64×32 RGBA16 texture none (its first level fills TMEM). The levels cost RDRAM and TMEM a third more than the first level alone. A material draws them only when it asks for mipmaps ([RENDERING.md](RENDERING.md#material-effects-phase-3-s11b)); any other material draws the first level.

The `.sprite` files are bundled into a DFS filesystem archive (`.dfs`) which is appended to the ROM. They are generated, not committed; `libdragon make clean` deletes them.

### Runtime Loading

```c
bool texture_load_slot(int slot, const char *path);  // frees the slot first (below), then sprite_load()
int  texture_load(const char *path, int lo, int hi); // the lowest free slot of lo..hi; TEX_SLOT_NONE (-1) if none
void texture_free_slot(int slot);                    // the sprite goes back once the RDP is past it
bool texture_slot_loaded(int slot);                  // (inline)
bool texture_slot_size(int slot, int *w, int *h);    // the sprite's size in texels; false for an empty slot (inline)
sprite_t *texture_slot_sprite(int slot);             // the sprite a slot holds, NULL when empty; the slot owns it (inline)
uint32_t texture_slots_taken(void);                  // bit i: slot i holds a texture
int  texture_slot_pick(uint32_t taken, int lo, int hi);  // what texture_load() would take (pure, inline)
bool texture_slot_valid(int slot);                   // a slot number within 0..TEX_MAX_SLOTS-1 (inline)
void texture_cleanup(void);                          // frees every slot
```

`texture_load_slot()` reads from the ROM filesystem (paths start with `rom:/`; a wrong path stops at libdragon's `File not found` assertion) and asserts `sprite_fits_tmem()`, so an oversized texture fails at load time rather than during rendering. For a file that may be missing, look first with `stat()`, as the mesh texture resolver does: each look is one more walk of the ROM's directory (in ares 0.6–0.8 ms per lookup with this ROM's files: a look tried inside every load during Wave 5 added 6.6 ms to the Legacy scene's init, 6.0 ms to the benchmark's and 4.3 ms to the Showcase's, the reason the loads do not look by themselves). It also describes the sprite for the owner: its TMEM bytes, its tile (format, pitch, size) and, for a colour-indexed one, how many palette entries its texels use (the highest index + 1, read from the texels). Loading or freeing a slot drops the slot's texture from the owner's plan (its TMEM copy no longer belongs to the slot); `texture_cleanup()` drops everything.

`texture_slot_loaded()`, `texture_slot_size()` and `texture_slot_sprite()` are inline reads of the slot table (`texture_slot.h`; `texture.c` alone writes it), because a static billboard asks two of them per draw. While they were functions of their own they lay wherever the code linked before them ended: Phase 4 X1's code moved them from the lines of the smooth-shading and blob-shadow code, which a flat billboard never runs, onto those of `fill_records()` and `mesh_draw()`, which the same draw runs next, and a static billboard cost 8 µs more on the console (70 → 79 µs at 32 billboards; inline, 70.7 µs against the 69.9 of the tree before X1; `LAYOUT_PAD` builds of 448 to 2,304 bytes all left them inside the mesh code's 5 KB of I-cache). A per-object query added to the engine follows the same rule: inline, or pinned ([HARDWARE.md](HARDWARE.md), "CPU caches and code placement").

#### Freeing while frames are in flight (D43, Phase 3 S12c)

The engine records each frame into a queue and the RDP runs it while the CPU already works on the next one ([ENGINE.md](ENGINE.md#frame-queue-phase-3-s2-d38)), so when your code frees or replaces a slot, one or two frames that bind its texture may still be waiting to load texels and palette from the sprite. You do not have to do anything about it: **`texture_free_slot()`, `texture_load_slot()` on an occupied slot and `texture_cleanup()` empty the slot at once, but hand the old sprite to `engine_call_after_rdp()`**, which returns it to the heap once the RDP is past every command recorded before the call. No wait, safe in update, cleanup and draw code. In draw code (while a frame records) the engine holds at most `ENGINE_AFTER_RDP_PER_FRAME` (32) such frees per frame, slots and `UiLayer` surfaces together (sized for a `texture_cleanup()` of all 16 slots plus 16 surfaces); past that a free is dropped, so its sprite stays allocated (a leak, never a use after free, counted by `engine_after_rdp_dropped()`; debug builds assert). Free many things in update or cleanup code, where there is no limit:

```c
// on_update: show another texture on the same slot from now on
texture_load_slot(TEX_MY_SIGN, "rom:/sign_lit.sprite");   // frames already queued still draw the old one
// on_cleanup: give a hand-loaded slot back (declared slots are freed by scene_cleanup())
texture_free_slot(TEX_MY_SIGN);
```

What you must not do: keep a `sprite_t *` of your own and `sprite_free()` it while the RDP may still read it (texels, palette); free such memory with `engine_call_after_rdp(fn, ptr)` instead (as `skybox.c` and `ui_layer.c` do). What you no longer need: an `rspq_wait()` before freeing or replacing a slot (the viewer, Bench = TMEM and the Showcase had one; the Showcase now waits only in debug builds, at the end of its cleanup, for its `SHOW_HEAP` row).

- **When the memory comes back.** On a switch to another scene, the queue release waits for the RDP and runs these frees before the next scene loads, so its loads reuse the memory. On a soft reset (Reset Scene, Reset Soak) and a switch of a scene to itself (the benchmark between kinds) nothing waits: the old sprites go back one or two frames after the new ones were loaded, so for that moment the heap holds both: at most 16 slots of up to 4 KB of texels each (what fits TMEM), about 66 KB with the sprites' headers and palettes; the scenes here hold 6–8 slots of 0.5–2 KB. Reset Soak measures 30 frames after each reset and reads 0 B.
- **The check (debug builds).** Every freed sprite is listed with the frame serial at its free (`2 × TEX_MAX_SLOTS` = 32 entries; past that a free is still deferred, only not checked, and its palette is not poisoned) and, when it reaches the heap, counted as `early` if a frame recorded before its free had not yet run on the RSP. That counter cannot see an RDP still drawing a frame the RSP has handed over; the poison is the stronger check: the sprite's texels (every mip level since Phase 3 S11b) and its palette are first overwritten with magenta (`0xF83F`), so a frame that still loaded them shows a magenta texture. The palette is poisoned only up to the highest index the texels use (`TmemTexture.pal_colors`), never past the entries the file stores: mksprite keeps an indexed PNG's own palette size (an 8-colour PNG built as CI4 stores 8 entries) and the palette is the last thing in the allocation; an assert checks that every poisoned byte lies inside it (`malloc_usable_size()`). In ares, an 8-colour indexed PNG built as CI4 (uncompressed: 8 palette entries end its 664-byte file) loaded into a slot and freed 300 times, then Reset Soak: no assert, 0 B; with the old fixed count of 16 entries the assert fired at the first free (32 bytes at +648 of a 668-byte allocation, 12 past its end: heap corruption in a build without the assert). `texture_free_stats()` returns the counts; each `SCENE` row prints them (`tex_freed`, `tex_queued`: freed while such frames were still queued, `tex_done`, `tex_early`: must be 0; [DEBUGGING.md](DEBUGGING.md)). In ares, a test that freed the crate's sprite in the viewer right after drawing it (while the frame recorded) and loaded it again in the next update, 600 times: with the deferral the crate stayed textured and `early` stayed 0; with the old immediate free the crate turned magenta and 599 frees were early.

## Texture Slots

`TEX_MAX_SLOTS` is 16. Slots are global, not owned by a scene: two scenes that use the same slot number replace each other's texture. The engine reserves none: which slot holds what is the game's plan (until Wave 5 the engine loaded the demo's cube faces into slots 0–5, finding F14). The demo's, in `src/scenes/game_textures.h`:

| Slots | Used by |
|---|---|
| 0–5 | cube faces (`TEX_CUBE_FRONT` … `TEX_CUBE_LEFT`, `GAME_CUBE_FACE_PATHS` / `_SLOTS` for a `Scene` initialiser, `game_textures_load_cube()` for the benchmark) |
| 6, 7 | billboard marker and tree (`TEX_BILLBOARD_MARKER` / `TEX_BILLBOARD_TREE`) |
| 8–15 | the textures of runtime meshes in the viewer and the Showcase, loaded on demand by the engine's resolver (`mesh_textures.h`, its default range: [MESH_SYSTEM.md](MESH_SYSTEM.md#the-textures-of-a-runtime-mesh)); in the Legacy scene sprite sheets (`GAME_SHEET_SLOT_LO` / `_HI`, Phase 3 S7b) and, through the resolver in the same range, the pond's and the path's textures (Phase 3 S11b, `demo_water.c`); in the benchmark sheets, and Bench = Material's three textures in 8–10. The Showcase loads its sheet into 0–7 (`GAME_SHOWCASE_SHEET_SLOT_LO` / `_HI`), which it does not use otherwise |

### Slots on demand: `texture_load()`

A fixed slot number per texture suits textures a scene always has (declared in its `Scene`). For textures that come and go (a level's set, a mesh's materials, a portrait for the current speaker), `texture_load(path, lo, hi)` takes the **lowest free slot** of the range `lo..hi` (both included), loads the sprite there and returns the slot, or `TEX_SLOT_NONE` (−1) when none is free. Give each kind of on-demand texture a range of its own, so their counts cannot starve one another:

```c
#include "../render/texture.h"
#include "../render/billboard.h"

#define PORTRAIT_SLOT_LO 12            // the game's plan: slots 12-15 for portraits
#define PORTRAIT_SLOT_HI 15

static int portrait = TEX_SLOT_NONE;

// The portrait is a billboard object (BILLBOARDS.md) whose texture changes
static void show_portrait(SceneObject *obj, const char *path) {
    BillboardData *bb = obj->data;
    if (portrait != TEX_SLOT_NONE) texture_free_slot(portrait);    // no wait: D43
    portrait = texture_load(path, PORTRAIT_SLOT_LO, PORTRAIT_SLOT_HI);
    bb->texture_slot = portrait;
    obj->visible = portrait != TEX_SLOT_NONE;   // none: not drawn (a debug build logged why)
}
```

- **Failure.** `TEX_SLOT_NONE` when every slot of the range holds a texture, when the range is not within `0..TEX_MAX_SLOTS-1` (debug builds log the range and `TEX_MAX_SLOTS` once per boot, the engine's rule for limits a game can reach), or when the sprite does not load (logged). A full range is a state a game may reach on purpose; nothing asserts. The path follows `texture_load_slot()`'s rule: a missing file stops at libdragon's assertion, so `stat()` first a file that may be missing.
- **Freed slots.** A slot is free from the moment `texture_free_slot()` (or `texture_cleanup()`) empties it, while its old sprite may still wait for the RDP (D43): `texture_load()` may take it in the same update, and the old sprite still goes back to the heap only after the frames that use it. The TMEM owner forgets the slot's old texture at the free, so the new one is loaded at its first bind.
- **Freeing.** As any slot: `texture_free_slot(slot)` in `on_cleanup` (a declared texture is freed by `scene_cleanup()`; one loaded by `texture_load()` is not).
- **Which slot.** `texture_slot_pick(texture_slots_taken(), lo, hi)` says which slot `texture_load()` would take, without loading (pure, host-tested in `tests/host/test_mesh_textures.c`).
- **Cost.** What `texture_load_slot()` costs (the sprite's read from the ROM and its description for TMEM), plus a scan of the 16 slots. Load code: it allocates and reads the cartridge, so keep it out of the frame loop's draw code.

`texture_slot_size(slot, &w, &h)` gives the size in texels of the sprite a slot holds: what texture coordinates are measured in. The cube and the billboards take their coordinates from it (below).

### Per-scene lifecycle

A scene lists its textures in `Scene.texture_paths` / `texture_slots` / `texture_count`. `scene_init()` loads them before the scene's `on_init`, and `scene_cleanup()` frees them after `on_cleanup`, so a Reset Scene or a scene switch cannot leak them. The demo declares its eight textures this way.

A texture loaded by hand with `texture_load_slot()` or `texture_load()` is **not** freed by `scene_cleanup()`: free it in `on_cleanup` (the benchmark scene loads with `game_textures_load_cube()` and `texture_load_slot()` and calls `texture_cleanup()` in its cleanup). See [SCENE_SYSTEM.md](SCENE_SYSTEM.md).

## TMEM residency

`mesh_draw()` calls `texture_bind(slot, prev)` for each textured face group that survives back-face culling and whose slot differs from the group before; `prev` is the slot this draw bound last with no render-mode reset in between, else -1. `texture_bind()` (texture.c, cold code) asks the owner (`tmem_bind()`, tmem.c) and issues what it was told:

| Owner's answer | RDP commands | Counted as |
|---|---|---|
| resident, TILE0 already describes it | none | `tex_hits` |
| resident, TILE0 describes another texture | `SET_TILE` + `SET_TILE_SIZE` for TILE0: the descriptor the loader set for it (format, address, pitch, palette, clamped) | `tex_hits` |
| not resident | `rdpq_tex_upload(TILE0, …)` at the planned TMEM address (LOAD_BLOCK through TILE1; it leaves TILE0 describing the texture), then `rdpq_tex_upload_tlut()` for a palette | `tex_misses`, `tex_uploads`, `tex_upload_bytes` |

The loads use `rdpq_tex_upload()` with `rdpq_texparms_t.tmem_addr` / `.palette` rather than `rdpq_sprite_upload()`: the sprite upload runs inside a multi-upload, which allocates TMEM itself from address 0 and asserts on an explicit address. The re-point writes its two commands itself: libdragon's `rdpq_tex_reuse()` can only point a tile at the texture uploaded last within a multi-upload.

Then the TLUT mode, which `rdpq_set_mode_standard()` clears: after a mode reset (`prev` < 0) a CI4 texture sets `rdpq_mode_tlut(TLUT_RGBA16)`; within a mode run the mode changes only when the format family changes between two binds. A CI4 textured draw therefore pays one more mode change per draw than an RGBA16 one (the mode reset at its first group is `mesh_draw()`'s).

The triangles keep using TILE0 and the pinned triangle formats and vertex records are unchanged; the only hot-code change is the call itself (`mesh.o`'s hot text kept its size: 4004 bytes for `mesh_draw` in the debug build). A hit costs a function call and a scan of 16 keys; the ~7 KB of libdragon upload code now runs only on misses ([HARDWARE.md](HARDWARE.md), D25).

**Placement and eviction** (`tmem.c`, host-tested in `tests/host/test_tmem.c`): texels first-fit from the bottom (runs of 512 bytes or more start on a 512-byte boundary, so they leave whole CI4 slots), palettes from palette 15 down. When nothing is free, the placement whose victims were used least recently wins (LRU over binds; then the one that evicts fewer textures, then fewer blocks overwritten). So a texture the draw in progress has bound is only evicted once every resident texture has been bound by it. The owner holds up to 16 textures (more tiny ones evict the least recently used entry).

LRU's weak spot: a sequence of more textures than fit, repeated, misses on every bind (16 boxes cycling through 4 RGBA16 textures: 16 loads per frame, as before S6). Drawing grouped by texture fixes it (below).

**Sprites the owner does not plan for** — a detail texture or SHQ built into the sprite, `--texparms`, YUV, an RGBA32 sprite with mip levels, a colour-indexed sprite without a palette — are loaded whole with `rdpq_sprite_upload()` at every bind, from TMEM address 0 with their own mode bits, and drop everything else from the plan. None of the shipped textures is one (a debug log line names such a slot when it loads). Mipmapped sprites were among them until Phase 3 S11b; they are planned now (below), unless they carry sampling parameters of their own. When such a sprite has mip levels or a detail texture, `rdpq_sprite_upload()` puts them on TILE1 and up, and the bind marks those tiles in libdragon's autosync (below, "Tiles past TILE0").

**RGBA32** (Phase 4 X1; until then loaded whole at every bind) is placed by the owner in both halves: its texels' lower-half blocks, and the same blocks of the upper half recorded as the entry's palette blocks (`TmemTexture.split`, in what was padding of the struct), so eviction and `tmem_drop_range()` see both. Its bind is its own, cold (`texture_split.c`, reached through `bind_whole()` like a chain or a sheet's part): load when not resident, else TILE0 pointed at it (the 16-bit row pitch the loader sets), TLUT and mipmapping off. `texture_bind()`'s own load and re-point know one half of TMEM, and are pinned: that is why the format takes the cold way.

### Mip chains and pairs (Phase 3 S11b)

**A mipmapped sprite is one entry of the owner**, its bytes all its levels one after another from the entry's address, each level's rows padded as the loader pads them (`tmem_chain_layout()`, `TmemChain`: levels, each level's offset, pitch and size; `tmem.h`). The slot records the level count (`TexSlot.levels`, in what was padding of the struct `texture_bind()` reads). A load uploads every level and the palette once (`rdpq_tex_upload()` per level at its planned address); later binds hit like any resident texture, so a mipmapped texture costs one upload per frame like any other (Bench = Material: 1 upload of 710 bytes per frame for the 32×32 CI4 ground's 736 bytes of TMEM and its palette, whatever the number of draws). A plain material draws the chain's first level, clamped, through `texture_bind()`'s path for such slots (`bind_whole()` → `texture_chain_bind()`); a material with the mipmap effect sets one tile per level, TILE0 to TILE0 + n − 1, level k with shift k, and `rdpq_mode_mipmap(MIPMAP_INTERPOLATE, n − 1)`, as `rdpq_sprite_upload()` sets a mipmapped sprite up. At most 7 levels are drawn (TILE7 is libdragon's for palette loads; mksprite makes at most 7 of a texture that fits TMEM).

**A detail texture and its base are a pair** (`tmem_bind_pair()`): the base is bound as usual, then the detail with the base's entry kept (`Tmem.keep`: a placement that would evict a kept entry is skipped, which every other bind leaves at 0, so it places as before). When the base sits where the detail cannot go beside it (an RGBA16 base at 0x200 after a CI4 texture, and a 2 KB detail: runs of 512 bytes or more start every 512 bytes), both are placed again from an empty TMEM: two loads, rare. When the two never fit together (`tmem_fits_pair()`: each fits its half, together they do not; two CI8 palettes) the base is bound alone and the material is drawn without its detail (logged once). Two colour-indexed textures need two palette blocks; a colour-indexed base and an RGBA16 detail are refused (one TLUT mode for both tiles). The detail's tile is TILE1.

| Resident together (32×32) | Layout |
|---|---|
| CI4 base + CI4 detail | texels 0x000 and 0x200, palettes 15 and 14 |
| CI4 mip chain (736 B) + CI4 texture | texels 0x000–0x2FF and 0x400, palettes 15 and 14 |
| RGBA16 base + RGBA16 detail | 0x000 and 0x800: all of TMEM |

**Tiles past TILE0.** libdragon's automatic sync knows only the tile a triangle names (TILE0); its triangle code has a FIXME on multi-texturing. The effects' bind therefore marks the tiles its triangles also read (TILE1 for a detail, TILE1.. for mip levels) as in use (`__rdpq_autosync_use()`, libdragon's own tracking call), so whoever changes them next (the next effect, text, the sky band) gets its `SYNC_TILE`. Without it the RDP validator reports "tile 1 might be busy, SYNC_TILE is missing", and on the console a later tile change could reach triangles still being drawn.

All of it is host-tested in `tests/host/test_tmem.c` (`test_tmem_chain_layout`, `test_tmem_pairs`: layouts, a pair's eviction never taking the base, the fresh placement, pairs that never fit).

**Recorded blocks:** the plan is made when the commands are written. An rspq block that binds textures must not be replayed: the owner would believe it loaded once.

### Other TMEM clients

Every other piece of code that loads TMEM or sets a tile descriptor overwrites what the owner placed, so it calls `tmem_invalidate()` (`render/tmem.h`), once per draw call; the next bind loads again. A new client must either bind through the owner (`texture_bind()` for a slot texture) or call `tmem_invalidate()`, or the next bind trusts stale contents and the wrong texture shows. Phase 3 S7b's animated sprites are no such client: billboards bind their sheet through `mesh_draw()` and particles through `texture_bind()`, whole or a frame at a time ([Sheets and frames](#sheets-and-frames)); a sheet blitted or loaded by hand would be one.

| Client | Where it invalidates | When in the frame | What it overwrites |
|---|---|---|---|
| Sky panorama (`skybox_draw()`, from `sky_draw()`, [SKY.md](SKY.md)) | `skybox_draw()` | first, before `rdpq_clear_z()`, while the sky is on and a panorama is set | its pieces from address 0 (up to the lower half for CI4, all of TMEM for an RGBA16 panorama), palette 0, TILE0 and TILE1, TLUT mode in its own render mode |
| Text (`text_draw()`, `text_draw_fmt()`, `text_render_paragraph()`; also the text rendered into `UiLayer` surfaces and the text box) | `begin_text()` in `text.c` | HUD, overlay, menus, dialog: after the 3-D picture | the glyph atlases, loaded from address 0 by libdragon's font code (with their palettes) |
| UI layer blits (`ui_layer_draw()`, `ui_layer_draw_part()`: cached HUD panels, menus, the text box) | after each `rdpq_tex_blit()` in `ui_layer.c` | as text | the layer in strips of up to 4 KB from address 0 |

The colour grade and the scene fade (`postfx.c`), the floor, shadows, particles and UI rectangles use no texture.

Invalidation per client rather than once per frame after the 2D pass: a client in the middle of the 3-D pass (a scene's post-draw that draws text and then more meshes, an offscreen UI layer rendered during the update) would otherwise leave the owner wrong until the end of the frame, with a wrong texture on screen; the call costs a 16-entry clear. A per-frame invalidation would also have made cross-frame residency impossible by construction.

A possible later step: every client drops everything, which is exact for the blits (`rdpq_tex_blit()` loads strips over all of TMEM) and the sky, but more than text needs. Text could drop only the range its glyph atlas takes (`tmem_drop_range()` with the atlas's size from address 0 and its palette entries from 0x800), so textures placed above it would survive a text-only HUD. It pays only in a frame whose 2D pass has no blit, and needs the atlas size from libdragon's font (`rdpq_font` keeps it internal at this pin).

### What survives from one frame to the next

TMEM itself survives everything between frames (attach, detach, the Z clear, the frame queue); what decides is whether a client ran:

| Scene | Clients every frame | Resident at the next frame's 3-D pass |
|---|---|---|
| Benchmark | the status line (text) after the objects (the sky is off) | nothing |
| Legacy (demo) | the HUD (text) unless Debug Text is Off; the panorama when the atmosphere has one; the overlay and the menu when open | nothing in practice |
| Showcase | the panorama, then the HUD panels (cached layer blits) | nothing |
| Viewer | the HUD (text) | nothing |

So in every scene each frame's 3-D pass starts with an empty TMEM, and what S6 gains is residency within the frame: across the draws and groups of the 3-D pass, one load per distinct texture when the draws are grouped by texture. A frame with no text, no blit and no panorama keeps up to two RGBA16 or four CI4 textures resident into the next one (0 loads per frame while the visible textures fit; the host tests show it, and a Showcase build with its HUD and panorama switched off for the measurement loaded 0.01 times per frame, when the turning relic showed a new face, with 4.9 hits), but no scene draws such frames today. It would take text and UI that do not load TMEM over the textures: libdragon's font code loads its glyph atlases from TMEM address 0 and `rdpq_tex_blit()` uses all of TMEM, with no way to confine them to a part of it at this libdragon pin; a text renderer that loads glyphs into a reserved region (or HUD drawing that ends the frame anyway, with the panorama off) would let textures persist.

## Sheets and frames

Phase 3 S7b: a sprite sheet's image is a texture slot like any other, with one difference: it may be larger than TMEM. The 128×64 CI4 sheets of 32×32 frames are 4 KB of texels, where a colour-indexed image may use the lower half of TMEM, 2 KB. Most code loads a sheet through `anim_texture_load()` ([SPRITE_ANIM.md](SPRITE_ANIM.md#drawing-a-sheet-phase-3-s7b)), which calls these:

```c
int  texture_load_sheet(const char *path, int lo, int hi);       // as texture_load(), the sprite may exceed TMEM
bool texture_slot_parts(int slot);                                // the slot is bound a part at a time
void texture_select_part(int slot, int s0, int t0, int s1, int t1);   // the part the next binds load
int  texture_slot_format(int slot);                               // tex_format_t; FMT_NONE when empty
```

- **A sheet that fits TMEM whole** is an ordinary slot: `texture_bind()` loads it whole through the owner, and the texture coordinates of the quad that shows a frame select it. One load serves every frame of the sheet.
- **A sheet that does not** (`texture_slot_parts()`) is bound one rectangle at a time. Before each draw that binds the slot, `texture_select_part()` names the frame's texels; `texture_bind()` (unchanged: it reaches such a slot on the path of every sprite the owner does not plan whole) asks the owner with `tmem_bind_part()`. A part's entry keeps the slot's key with `TMEM_KEY_PART` set and the rectangle beside it, so a part is resident only for that exact rectangle: two draws of the same frame share one load, another frame is another entry, and a stale frame can never be drawn for the one asked. On a miss the palette is loaded first (`rdpq_tex_upload_tlut()`), then the rectangle with `rdpq_tex_upload_sub()`, which leaves TILE0 describing it at the sheet's own texture coordinates (`s0..s1 × t0..t1`); on a hit TILE0 is pointed at it again when it describes something else. Parts are placed and evicted like whole textures (LRU over binds; four 32×32 CI4 frames fit with their palettes, each part with a palette block of its own); freeing or reloading the slot drops its parts with it. Counted as `tex_uploads`, `tex_hits`, `tex_misses` like any bind; `tex_upload_bytes` is the rectangle's bytes and its palette.
- **What it cannot hold:** a sheet larger than TMEM must be a sprite the owner can plan (not RGBA32, no mipmaps, no texparms of its own): `texture_load_sheet()` refuses another with `TEX_SLOT_NONE` and a log line. `texture_load_slot()` and `texture_load()` keep asserting on a sprite larger than TMEM: an ordinary texture that does not fit is a mistake to catch at load time.
- **Two cases that work, slowly** (documented, not refused: the picture is right): a **CI8** sheet larger than TMEM puts every part's palette at entry 0, the whole upper half, so any two parts evict each other: one upload per draw that changes frame, however the draws are ordered. And a sheet that fits but is one the owner cannot plan (mipmaps, its own texparms) is loaded whole at every bind, like any such sprite ([TMEM residency](#tmem-residency)): one upload per draw. Make sheets CI4 (or a 16-bit format) without mipmaps.

Uploads per frame of the game, drawing N sprites of a sheet (the frame queue and the TMEM clients above: every frame starts empty):

| Sheet | Drawn | Uploads |
|---|---|---|
| fits whole (a sprite the owner plans: not mipmapped) | any order | 1 per sheet |
| several that fit whole | grouped by sheet | 1 per sheet; cycling through more sheets than fit (two 1 KB CI4 sheets at once), up to one per draw |
| larger than TMEM | grouped by the frame shown | 1 per frame shown (8 for a sheet of 8 frames) |
| larger than TMEM | in an order that cycles through more frames than fit | up to 1 per draw |

`tests/host/test_tmem.c` checks the parts' keys and the last two rows (8 loads grouped, 16 cycling, for 16 draws of 8 frames); Bench = Sprites measures all four ([SPRITE_ANIM.md](SPRITE_ANIM.md#cost-bench--sprites)).

## Draw order by texture

With more textures than fit, the order of the draws decides the loads. `tmem_order()` (pure, tmem.h) orders a table of draws by the texture each binds: the draws without a texture first, then those whose texture is resident at the time of the call (the one TILE0 describes first), then the rest; the draws of one texture together, textures in the order of their first draw, the draws of a texture in their own order. What that saves per frame, for N distinct textures of which C fit (host-tested, `test_tmem_order_steady`):

| How the order is used | Loads per frame |
|---|---|
| re-ordered every frame, in the update, from what TMEM holds then (resident ones first), nothing else emptying TMEM between frames | N − C (none when N ≤ C) |
| ordered once (a static grouping), nothing else emptying TMEM | N when N > C: LRU evicts the textures the next frame starts with before it reaches them; none when N ≤ C |
| either, with text or the panorama emptying TMEM every frame (every scene today) | N |
| unordered | up to one per textured draw (a repeated sequence of more textures than fit) |

So only the re-ordering every frame profits from residency across frames, and only in frames no other client empties. The benchmark orders once at setup: every frame of it starts empty (its status line), where the per-frame order could not do better.

`texture_order_table(table, n, stride, mesh_offset)` applies it to a table-driven scene's per-object table, in setup or update code: it reorders entries of up to 128 bytes that hold a `const Mesh *` (`tmem_apply_order()`, pure: whole entries move, in place). A mesh's key is the slot of its first group, in group order, that has triangles and a textured material, whatever the view culls; a mesh with several textures (the cube, one per face) is ordered by that one alone. An entry without a textured mesh counts as untextured. The pinned per-object loops (the engine's `instance_draw()` and `instance_matrix_draw()`, since Wave 5 WC8) draw the table as it is: reorder the entries, never the loop. For the engine's instance tables it is `instance_order_by_texture()` and `instance_matrix_order_by_texture()` (`render/instance.h`, [RENDERING.md](RENDERING.md#drawing-many-objects)); the benchmark exposes it to kinds as `bench_order_by_texture()` (bench_kind.h); Bench = All's Textures steps use it at setup, Bench = TMEM compares it with the unordered table.

**The hook for scenes drawn from `Scene.objects`** (`scene_draw_objects()` in `scene.c`, the Legacy scene): not ordered in S6. Its loop is pinned (`ENGINE_HOT_LOOP`) and draws each object's mesh itself since Wave 5 WC8 (an object with `on_draw` draws through its callback). Since Phase 3 S8 the pinned loop walks a list the engine builds each frame (`scene_order_objects()`: the opaque objects in array order, then the translucent ones back to front; [RENDERING.md](RENDERING.md), "The draw order"). Grouping the opaque part of that list by texture with `tmem_order()` over each object's mesh key (`SceneObject.mesh`) is the step still open.

## Palette operations (Phase 4 X1)

**What they are for:** the colours of a CI4 or CI8 texture changed while the game runs, with no second texture and no load from the ROM: variants of one image (team colours, a red and a blue knight, lit and dark windows), colour cycling (water flowing, fire, blinking lights, a waterfall: a range of entries rotated at a rate), a fade or tint toward one colour (a damage flash, dusk, a fade to black) and one entry written (a lamp switched on). The texels stay as they are; only the 16 or 256 colours change.

### The API

The operations act on a `PaletteAnim` (`render/palette.h`, pure, host-tested in `tests/host/test_palette.c`), the state a palette is animated by: the texture's own colours (the *source*, never written), the *base* the effects start from, up to `PALETTE_MAX_CYCLES` cycles and a tint. What is drawn is tint(cycles(base)).

| Call | Does |
|---|---|
| `palette_anim_swap(pal, colors, count)` | entries 0..count−1 of the base become `colors` (RGBA5551); `NULL`: the source's colours again. Variants share the image's index order: author them as copies of one indexed PNG with other colours, or as tables in C |
| `palette_anim_set(pal, index, rgba16)` | one entry of the base |
| `palette_anim_cycle(pal, first, count, rate)` | entries first..first+count−1 rotate at `PALETTE_RATE(entries_per_second)` (1/16 steps, ±2047.9; positive: each colour moves to the next higher entry). The same `first` again replaces the cycle, rate 0 stops it, count 0 removes it. Up to `PALETTE_MAX_CYCLES` (4) ranges per palette, which may not overlap |
| `palette_anim_tint(pal, toward, amount)` | every entry `amount`/255 of the way toward `toward`, per 5-bit channel, its alpha bit kept (a transparent entry stays transparent) |
| `palette_anim_reset(pal)` | the source's colours, no cycle, no tint |
| `PALETTE_RGBA16(r, g, b, a)`, `palette_rgba16()`, `PALETTE_COLOR(color_t)` | a palette entry from 8-bit channels (as `color_to_packed16()`; the macro is a constant expression for tables) |

Where the palette is shown:

| Call | For |
|---|---|
| `texture_palette(slot)` | a texture slot's palette (meshes, billboards, particles, sheets, material effects): made at the first call (heap below), freed with the slot (`texture_free_slot()`, a reload, `texture_cleanup()`); `NULL` for an empty or non-indexed slot or when the heap is full, logged once per slot and not tried again until the slot holds another texture. Call it in `on_init` and keep the pointer |
| `texture_palette_update()` | every slot's palette at the effect clock's time, written where the next frame's loads read it. **The engine calls it once per frame, after `on_update`** (`scene_update()`, through `texture_frame_hook`, which the first `texture_palette()` sets: a game that animates no palette links none of the module). Only a game with a frame loop of its own, outside `scene_update()`, calls it, once per frame in its update; a second call in a frame is harmless |
| `texture_palette_release(slot)` | the slot's own colours again, its animation gone |
| `sprite_palette_create(sprite)`, `sprite_palette_update(pal)`, `sprite_palette_free(pal)` | a sprite another renderer draws (Tiny3D's materials, `rdpq_sprite_blit()`): its own palette written in place (below); free restores its colours and must come before the sprite's own free |
| `texture_palette_stats(&s)` | palettes written, rewrites within a frame, in-place writes, `early` (debug builds; must stay 0), the animated slots and their heap |

A minimal example (water that flows, a knight in the other team's colours who flashes red when hit):

```c
#include "../render/texture.h"
#include "../render/texture_palette.h"

#define TEX_WATER  9                     // the game's slot plan: CI4 textures loaded there
#define TEX_KNIGHT 10

// Entries 0-3 of the knight's palette, as the blue team wears them
static const uint16_t blue_team[4] = {
    PALETTE_RGBA16(110, 110, 120, 255), PALETTE_RGBA16(20, 40, 130, 255),
    PALETTE_RGBA16(40, 90, 220, 255),   PALETTE_RGBA16(140, 190, 255, 255),
};

static PaletteAnim *water, *knight;     // kept from on_init; the slots own them

static void palettes_init(void) {                       // on_init, after the slots are loaded
    water = texture_palette(TEX_WATER);
    if (water) palette_anim_cycle(water, 1, 8, PALETTE_RATE(6));   // entries 1-8 flow, 6 a second
    knight = texture_palette(TEX_KNIGHT);
    if (knight) palette_anim_swap(knight, blue_team, 4);
}

static void palettes_update(bool knight_hit) {          // on_update, every frame
    if (knight) palette_anim_tint(knight, PALETTE_RGBA16(255, 0, 0, 255), knight_hit ? 160 : 0);
    // nothing more: the engine writes the frame's palettes after on_update
}
```

A Tiny3D model's texture (Tiny3D uploads the sprite's own palette from RAM, `rdpq_sprite_upload()`): take the sprite from the model's material once its texture is loaded (Tiny3D loads it at the material's first draw: the module's `model_load()` records that draw, and a game that loads a model with Tiny3D's own `t3d_model_load()` records one itself, outside a frame):

```c
T3DMaterial *mat = t3d_model_get_material(t3d_model, "pane_water");
PaletteAnim *water = mat ? sprite_palette_create(mat->textureA.texture) : NULL;
if (water) palette_anim_cycle(water, 0, water->colors, PALETTE_RATE(3));
// every frame in on_update: sprite_palette_update(water);  on_cleanup: sprite_palette_free(water);
```

Verified in ares in this stage (Phase 4 X1) with the Tiny3D example's water pane, loaded with `t3d_model_load()` and its draw recorded into a block once, beside a CPU-path box of the same texture in a slot: the sprite's entry 0 changed every second as the cycle moved, both cycles' offsets stayed equal (one clock), the pane and the box showed the same colours in every picture, and after a full turn the source colour came back. That check was a throwaway game; a check in `examples/t3d` follows once the module's `Model` hands out a material's sprite (`src/model/`: a model loaded with `model_load()` needs that accessor before its palettes can be animated; it is not built at Phase 4's exit, [RENDER_PATHS.md](RENDER_PATHS.md#what-is-not-built-and-the-rule-until-it-is)).

### When a change shows, and why that is safe

The RDP reads a palette from RDRAM when it runs the palette load, a frame or two after the load was recorded (the frame queue: [ENGINE.md](ENGINE.md#frame-queue-phase-3-s2-d38)). So the colours a frame shows are those in RAM when the RDP reaches its load, not when the CPU recorded it.

- **A texture slot** (`texture_palette()`): the frame's update (the engine's, after `on_update`) computes each changed palette into the next buffer of the slot's own ring (`TEXTURE_PALETTE_RING` = `ENGINE_FB_COUNT` + 1 buffers, as the sky's tinted palette, `skybox.c`), writes it back from the cache and points the slot's loads at it (`texture_slot_palette()` in `texture.c`; every load path reads it: whole textures, chains, a sheet's parts, the effects' bind). Frames recorded before keep the buffer they were recorded with, and a buffer is written again only after `ENGINE_FB_COUNT` more frames: a frame in flight holds a framebuffer, so by then the RDP has finished every frame that read it. The frames are counted by the updates themselves (`palette_frame_observe()`, `palette.h`, host-tested): each update observes the frames the engine has handed to the RSP and the frame's framebuffer, and the engine's once-a-frame update counts a frame even when both repeat, as they do with the frame queue off (`engine_set_frame_queue(false)`: the count stands still and the framebuffers come back every `ENGINE_FB_COUNT` frames). **A change made in update code shows in the next frame, whole, and never in a frame already queued.** Two changes within one frame rewrite the same buffer: a frame shows one state of a palette; the engine's update and a game's in one frame are one frame. Debug builds check every reuse: fewer than `ENGINE_FB_COUNT` counted frames since the buffer left the screen, or (queue on) a frame recorded with it that the RSP has not run, counts in `TexturePaletteStats.early` (must stay 0) with a `TEXPAL,early` line. A game whose own loop calls `texture_palette_update()` must call it every frame: with the queue off, a gap of exactly `ENGINE_FB_COUNT` frames between two of its calls is the one case no value tells apart.
- **The TMEM owner** must not keep the old colours: each written palette drops the slot from the owner (`tmem_drop_key()`), so the next bind loads it again, exactly once, and the binds after it hit. It loads texels and palette together: the owner keeps them as one entry, and a bind that loads only the palette would have to be told so by `texture_bind()` and `tmem_bind()`, which are pinned in the warm block (a layout stage could add it: one of the items Phase 4 leaves for later, [RENDER_PATHS.md](RENDER_PATHS.md#what-is-not-built-and-the-rule-until-it-is)). In today's scenes this costs nothing: the HUD's text empties TMEM every frame, so the first bind of each frame loads anyway.
- **In place** (`sprite_palette_create()`, and a slot whose sprite libdragon loads whole at every bind, `TEX_BIND_WHOLE`: its upload reads the sprite's own palette): the new colours are computed apart and copied into the sprite's palette in one go. A frame already queued reads them when its load runs, so a change can show up to two frames early, and a load that runs while the CPU writes the palette back can show old and new entries mixed in one frame. A cycle that moves by an entry hides that; a swap may flicker for a frame. Nothing is freed under the RDP: the sprite stays, the copies are the CPU's.

### Limits

- The animated entries are those the texels use: 0 up to the highest index any texel holds (`PaletteAnim.colors`; the same count the loads use). A cycle's range must lie within them: author a texture that uses each entry of a cycled range.
- `PALETTE_MAX_CYCLES` (4) cycles per palette, non-overlapping; one tint for the whole palette.
- Cycles run on the effect clock (`material_fx.h`): fixed point, so 60 FPS, 30 FPS and uneven frames show the same colours at the same moment (host-tested); `material_fx_time_pause()` holds them with the scrolls, and `scene_init()` sets the clock to 0, so a scene and its reset start their cycles at offset 0.
- A slot's animation is freed with the slot. Freeing animated slots from draw code costs two `engine_call_after_rdp()` calls each (the sprite and the ring) of the 32 a recorded frame holds: free many in update or cleanup code.
- The Tiny3D path and `TEX_BIND_WHOLE` slots are written in place (above).

### What you can configure

| Name | Where | Default | Effect |
|---|---|---|---|
| `PALETTE_MAX_CYCLES` | `render/palette.h` (`#ifndef`) | 4 | cycles per palette (8 bytes each in every `PaletteAnim`) |
| `TEXTURE_PALETTE_RING` | `render/texture_palette.h` | `ENGINE_FB_COUNT` + 1 | buffers per animated slot: fixed by the frames in flight |
| `PALETTE_RATE_ONE`, `PALETTE_TINT_FULL` | `render/palette.h` | 16, 255 | units of a rate and of a tint amount (the formats: not tunables) |

### Cost

Heap per animated slot: (`TEXTURE_PALETTE_RING` + 1) × its entries (rounded up to 8) × 2 bytes and the state: 296 bytes for a CI4 palette (debug build, Bench = Formats' log), 2.6 KB for a CI8 one of 256 colours; `sprite_palette_create()` 3 × entries × 2 bytes and its state. Code: the palette module links only into a game that calls it (`texture.c` reaches it through a hook set at the first `texture_palette()`). Time per frame: a due check per animated slot (each cycle's offset: a few 64-bit multiplies), and per written palette a copy of its entries, the rotations and the tint per entry, and a cache write-back. Measured on the console by Bench = Formats ([below](#measured-phase-4-x1-the-analogue-3d-debug-rom-2026-12-06)): **9 to 20 µs per written CI4 palette, 64 to 73 µs per 256-entry CI8 one, 1.4 µs per animated slot that did not change** (in ares 15–30 µs, about 130 µs and 3 µs).

## Render Mode for Textures

Without fog (`mesh_draw()`):

```c
rdpq_set_mode_standard();
rdpq_mode_combiner(RDPQ_COMBINER_TEX_FLAT);  // texture_color * prim_color (the lit colour)
rdpq_mode_persp(true);                        // Perspective-correct interpolation
rdpq_mode_filter(FILTER_BILINEAR);            // Bilinear filtering
```

- `RDPQ_COMBINER_TEX_FLAT` multiplies the texture sample by the primitive color (used for lighting tint)
- Perspective correction is essential for 3D — without it, textures swim as polygons rotate
- Bilinear filtering smooths texel boundaries; it works on CI4 too (each of the four texels is looked up in the palette)
- A colour-indexed texture adds `rdpq_mode_tlut(TLUT_RGBA16)` (`texture_bind()`)

With fog on, textured groups use `RDPQ_COMBINER_TEX_SHADE` with `TRIFMT_ZBUF_SHADE_TEX` and `RDPQ_FOG_STANDARD`; the lit colour travels in the shade channels ([RENDERING.md](RENDERING.md)). Materials with `alpha_cutout` set (the billboard quad) also enable alpha compare, so transparent texels are discarded (a CI4 palette entry keeps the one alpha bit of RGBA16).

## UV Coordinates

UVs are in texels, not 0–1: a 32×32 texture spans 0 to 32, a 64×32 one 0 to 64 across. A mesh's coordinates are made for one size of texture (the size a runtime mesh records for each material, which its resolver checks).

The cube and the billboards span their whole texture, whatever its size (Wave 5, finding F37; until then they assumed 32×32): `cube_init(face_slots)` reads each face's sprite size from its slot (`texture_slot_size()`) when it builds the cube, so load the faces first (a scene's declared textures are; a face whose slot is empty gets coordinates for `TEX_SIZE_DEFAULT`, 32, and a log line); `billboard_draw()` sets the shared quad's four coordinates to its texture's size when it differs from the billboard drawn before (four vertices rewritten, cold code). Each corner's coordinate as a fraction of the size, from `cube.c`:

```c
static const uint8_t face_uv_corner[4][2] = {
    {0, 1},   // Bottom-left:  (0, h)
    {1, 1},   // Bottom-right: (w, h)
    {1, 0},   // Top-right:    (w, 0)
    {0, 0},   // Top-left:     (0, 0)
};
```

UV coordinates are passed as part of the vertex data in `TRIFMT_ZBUF_TEX` format:
`{screen_x, screen_y, z_depth, s, t, inv_w}`

## Statistics

Per-frame counters (`src/debug/stats.h`): `tex_uploads` (loads issued) and `tex_upload_bytes` (RDRAM bytes they read: texels, plus 2 bytes per palette colour), `tex_hits` and `tex_misses` (binds that found the texture in TMEM / loaded it; every miss is also an upload). They appear as `U:` in the demo HUD (`T:<triangles> U:<uploads> COL:… RAY:…`), on the Stats overlay page (`Tex <uploads> (<bytes>B)` and ` TMEM hit <n> miss <n> pal <n>`), and as the `tex_uploads` / `tex_bytes` / `tex_hits` / `tex_misses` columns of `STATS` CSV rows ([PROFILING.md](PROFILING.md)).

Palette loads (Phase 4 X1): `texture_palette_loads(&l)` (`texture.h`) counts every TLUT load since boot, by every bind path, and the RDRAM bytes they read; each is part of a texture's load above. The overlay's `pal <n>` is the frame before's palette loads (the counter sampled every frame, whatever page shows). `texture_palette_stats()` counts the palettes the operations wrote. Both are counters since boot rather than `EngineStats` fields: `g_stats_cur` is pinned data (`hot_data.ld`) whose size a new field would change.

### Bench = Formats (Phase 4 X1)

`make BENCH=1 BENCH_KIND=FORMATS` (`src/scenes/bench_formats.c`; with `BENCH_SHOTS=1` a picture per step). It exists only in a boot benchmark that runs it: the Debug tab's list of kinds is nearly full, and the demo uses the palette and format modules only here, so `src/scenes/game.mk` sets `ENGINE_BENCH_FORMATS` for such a build alone and every other build of the demo links none of them (`benchmark_scene.h`). Its textures are debug-only ROM data (`assets/bench/formats/`, made by `tools/gen_texfmt_assets.py`, built by `src/scenes/game.mk` into `rom:/texfmt/` and two sheets, packed only into its debug ROMs), so a release ROM has no steps. 29 steps by default (a 30th, the frame-queue-off check, on request), `param = variant × 1000 + count`:

| Variant | Drawn |
|---|---|
| 0–9 | 16 boxes of one texture, opaque: RGBA16, CI4, CI8 (256 colours), I4, I8, IA4, IA8, IA16 (32×32), RGBA32 32×32 and 16×16; the I and IA boxes tinted orange by their material |
| 10–11 | the same, translucent (opacity 200): I8 (blended by its intensity), IA8 (by its alpha) |
| 12 | 16 boxes of four textures in four formats (I4, IA8, CI4, RGBA32 16×16), grouped by texture: what the owner keeps together |
| 20–21 | 32 billboards (a cut-out): IA4 (a star cut by its alpha bit), I4 (rings cut where the intensity is 0, tinted) |
| 22–23 | 64 textured particles: I8 smoke (alpha-blended, its frame by life), I4 glow (additive) |
| 24 | 16 boxes with a flipbook material: a CI4 sheet of 4×2 frames at 8 fps ([RENDERING.md](RENDERING.md#flipbooks-phase-4-x1)) |
| 30 | palette cycle on 1, 4, 16 CI4 textures (16 boxes, box i of slot i % k), an entry a frame |
| 31 | palette swap of two team colours every frame, 1, 4, 16 textures |
| 32 | palette tint changing every frame, 16 textures |
| 33 | a 256-entry CI8 cycle, 1 and 4 textures |
| 34 | 16 palettes attached and still (the due checks alone) |
| 35 | 16 textures without palette operations: the reference for 30–34 |
| 36 | a correctness step, not in the default run (`BENCH_FORMATS_GROUPS=8`): 4 cycling CI4 textures, a new palette every third frame, with the frame queue off (the frames handed to the RSP stand still, the framebuffers come back every `ENGINE_FB_COUNT` frames): no `TEXPAL,early` line may appear |

`make BENCH=1 BENCH_KIND=FORMATS BENCH_FORMATS_GROUPS=<bits>` runs part of it: bit 0 the formats, bit 1 the other drawers, bit 2 the palettes, bit 3 the queue-off check (not in the default, 7). Each step prints after its `BENCH` rows:

```
BENCH_FORMATS_HDR,kind,step,param,variant,format,bind,drawer,textures,tmem_bytes,together,frames,uploads,upload_bytes,hits,misses,pal_loads,pal_bytes,pal_writes,pal_us,objects_us,draw_us,particle_us,cpu_avg_ms
```

the format and bind kind of the step's first slot (`texture_slot_info()`), its TMEM bytes and how many such textures fit at once (`texture_format_tmem()`), then per measured frame the uploads and their bytes, the owner's hits and misses, palette loads and their bytes, palettes written, the palette operations' time with `texture_palette_update()` (µs), the object loop's (the profiler's `objects`), the kind's billboards', the particles' (`particle_draw`), and the frame's CPU time.

#### Measured (Phase 4 X1, the Analogue 3D, debug ROM, 2026-12-06)

3Dos 1.7.0 with the Unleashed+ overclock; the record is `docs/benchmarks/2026-12-06-p4-x1-m1-h1-formats-bootbench-debug-a3d.csv` ([BENCHMARKS.md](BENCHMARKS.md), "Phase 4 · X1, M1 and H1"). Every step ran at 60.0 FPS with no frame shown late. In ares every step was also drawn with the RDP validator on (`BENCH_VALIDATOR=1`): no warning or error beside the `VI WARNING` lines the validator's own timing causes (D18).

| Step | Uploads / frame (bytes) | Hits | `objects` µs | CPU ms |
|---|---|---|---|---|
| 16 boxes RGBA16 / CI4 / CI8 | 1 (2,048 / 544 / 1,536) | 15 | 2,367 / 2,411 / 2,401 | 3.43 / 3.40 / 3.43 |
| 16 boxes I4 / I8 / IA4 / IA8 / IA16 | 1 (512 / 1,024 / 512 / 1,024 / 2,048) | 15 | 2,365–2,373 | 3.37–3.39 |
| 16 boxes RGBA32 32×32 / 16×16 | 1 (4,096 / 1,024): resident across the draws (before X1, one load per draw) | 15 | 2,439 / 2,447 | 3.45 / 3.47 |
| 16 boxes I8 / IA8 translucent | 1 | 15 | 2,557 / 2,584 | 3.62 / 3.65 |
| 16 boxes of four formats (I4, IA8, CI4, RGBA32 16×16), grouped | 4 (3,104): all four resident together | 12 | 2,692 | 3.76 |
| 32 billboards IA4 / I4 | 1 | 31 | 2,352 / 2,335 for the billboards (73 µs each) | 3.41 / 3.42 |
| 64 particles I8 smoke / I4 glow | 1 | | 1,489 / 1,478 for the particles | 2.69 / 2.82 |
| 16 boxes, CI4 flipbook | 1 (1,032) | 15 | 2,701: +18 µs per draw against the plain CI4 boxes (a scroll's cost) | 3.76 |

**A format costs what its bytes cost to load, once**: the eight formats' box steps lie within 0.08 ms of each other (3.37 to 3.45 ms), because each texture is loaded once a frame and re-pointed fifteen times. RGBA32 costs 5 µs more per draw (its two tiles), a translucent draw 10 to 13 µs more (the cold mode helper).

Palette operations, 16 CI4 boxes over k textures (each its own slot and palette; the palette time is the operations with `texture_palette_update()`, measured in the update):

| Step | k | Palettes written / frame | Palette µs / frame | CPU ms |
|---|---|---|---|---|
| cycle (an entry a frame) | 1 / 4 / 16 | 1 / 4 / 16 | 39 / 75 / 226 | 3.49 / 4.20 / 5.33 |
| swap of two team colours, every frame | 1 / 4 / 16 | 1 / 4 / 16 | 34 / 55 / 149 | 3.49 / 4.18 / 5.23 |
| tint, every frame | 16 | 16 | 322 | 5.40 |
| CI8 cycle of 256 entries | 1 / 4 | 1 / 4 | 82 / 263 | 3.55 / 5.30 |
| attached, still (the due checks) | 16 | 0 | 32 | 5.11 |
| no palette work (the reference) | 16 | 0 | 9 (the measurement itself) | 5.15 |

So, on the console: **a written CI4 palette costs 9 to 20 µs** (a swap 9, a cycle 14, a tint 20: a 5-bit lerp per entry), **a 256-entry CI8 one 64 to 73 µs**, an animated slot that did not change 1.4 µs. Against the frame budgets (16.7 ms at 60 FPS, 13.3 ms by the engine's 80 % rule; 33.3 and 26.7 ms at 30 FPS): sixteen palettes changed every frame are 1.1 to 2.4 % of the 60 FPS budget (half that at 30 FPS), one CI8 cycle 0.5 %. The loads they cause are a texture's (the changed slot loads texels and palette at its next bind): in these steps every frame starts with an empty TMEM anyway (the status line), so there are none extra. The k = 16 steps load 16 textures a frame because 16 distinct CI4 textures do not fit (4 do), which is why their CPU time is 1.7 ms over the k = 1 steps with or without palette work; the CI8 step with 4 textures loads at every one of its 16 draws (24.6 KB a frame): two CI8 palettes never stay resident together, so draw CI8 textures grouped (`texture_order_table()`).

With the frame queue off (`BENCH_FORMATS_GROUPS=8`) the palettes are written in place and the step's own check reads `written=1588,rewrites=0,early=0`: no queued frame saw a palette before its time.

### Bench = TMEM

Debug → Bench = TMEM, or `make BENCH=1 BENCH_KIND=TMEM` (`src/scenes/bench_tmem.c`): 16 boxes, box i textured from slot i % k, for k = 1, 2, 4, 8 distinct textures × RGBA16 (the twins) / CI4 × the table as laid out / grouped by texture (`bench_order_by_texture()`): 16 steps, param = variant × 1000 + k (variant 0 RGBA16, 1 RGBA16 grouped, 2 CI4, 3 CI4 grouped). Release ROMs have no twins and run the CI4 steps only. Each step prints a `BENCH_TMEM` row after its `BENCH` rows:

```
BENCH_TMEM_HDR,kind,step,param,textures,format,ordered,frames,uploads,upload_bytes,hits,misses,objects_us,cpu_avg_ms
```

uploads, bytes, hits and misses are per measured frame; `objects_us` is the object loop's average (the profiler's `objects` slot, -1 with the profiler off), `cpu_avg_ms` the frame's CPU time.

### Measured (Phase 3 S6, ares, debug ROM)

ares times are indicative only; the console numbers are in [BENCHMARKS.md](BENCHMARKS.md), "S6" (the Textures steps 7 to 22 % less CPU on the Analogue 3D, an upload about 100 µs with what it evicts, a re-pointed tile about 15 µs). Uploads per frame are exact and the same on the console.

Bench = All, Textures steps (16 boxes; after S6 the textures are CI4 and the boxes are drawn grouped by texture):

| Distinct textures | Uploads before → after | Upload bytes after | `objects` µs before → after |
|---|---|---|---|
| 1 | 16 → 1 | 516 | 6021 → 4568 |
| 2 | 16 → 2 | 1032 | 6036 → 4666 |
| 4 | 16 → 4 | 2064 | 6334 → 4926 |
| 8 | 16 → 8 | 4138 | 6336 → 5426 |

Eight textures cannot load fewer than eight times a frame here: every frame starts with an empty TMEM (the status line), and each texture is drawn once at least.

Bench = TMEM, uploads per frame (`objects` µs):

| Textures | RGBA16 | RGBA16 grouped | CI4 | CI4 grouped |
|---|---|---|---|---|
| 1 | 1 (4510) | 1 (4509) | 1 (4562) | 1 (4568) |
| 2 | 2 (4834) | 2 (4605) | 2 (4887) | 2 (4660) |
| 4 | 16 (6346) | 4 (4881) | 4 (5337) | 4 (4915) |
| 8 | 16 (6359) | 8 (5387) | 16 (6368) | 8 (5425) |

Unordered, four RGBA16 or eight CI4 textures cycle through a TMEM that holds two or four: LRU misses every bind, as before S6. Grouped, each texture loads once. Where every texture fits (CI4, four), grouping still saves the TILE0 re-point at each change of texture (12 per frame here). A CI4 draw costs slightly more than an RGBA16 one on the hit path: its TLUT mode change after `mesh_draw()`'s mode reset.

The scenes, per frame: the Legacy scene 5–6 uploads (10–12 KB) before, 4–5 (2.1–2.6 KB) after (its cube's three visible faces, the marker and the trees, in CI4; a second tree hits); the Showcase 4.6–5.0 (9.4–10.2 KB) before, 3.5–4.0 (3.3–3.6 KB) after (the relic cube's three visible faces in CI4, the crate in RGBA16 at 0x600 beside them; the second crate hits). The CI4 sprites also hold 8 KB less heap in the Showcase (SHOW rows, 1074 → 1066 KB).

## Adding a Texture

Drop the PNG in `assets/` (it is converted on the next build), choose its format (a CI4 sidecar if 16 colours keep it unchanged), pick a free slot and declare it in your scene's `texture_paths` / `texture_slots` (or load it into a range with `texture_load()`), and reference the slot from a `Material.texture_slot` or `BillboardData.texture_slot`. The step-by-step recipe is in [EXTENDING.md](EXTENDING.md#add-a-texture).

### Size Constraints

Every format's TMEM at 16×16, 32×32, 64×32 and 64×64 is the table in [What fits in TMEM](#what-fits-in-tmem). A texture larger than TMEM asserts at `texture_load_slot()`; for a larger image use fewer bits per texel (CI4, I4, IA4 take a quarter of RGBA16's), split it into tiles, or load it as a sheet bound a part at a time ([Sheets and frames](#sheets-and-frames)).

## Source Files

| File | Purpose |
|------|---------|
| [src/render/texture.h](../src/render/texture.h) | The slot API (`texture_load_slot`, `texture_load`, `texture_slot_size`, `texture_bind`, `texture_order_table`; sheets: `texture_load_sheet`, `texture_select_part`) |
| [src/render/texture_slot.h](../src/render/texture_slot.h) | The slot table's entry (`TexSlot`) and the table, for `texture.h`'s inline queries; `texture.c` alone writes it |
| [src/render/texture.c](../src/render/texture.c), [texture_part.c](../src/render/texture_part.c) | Slot table, load/free, sprite description (mip chains too), binds (loads, tile, TLUT mode), upload stats; a sheet's part bind (its commands in `texture_part.c`, so that `texture_bind()` keeps its pinned code) |
| [src/render/texture_fx.c](../src/render/texture_fx.c), [material_fx.h](../src/render/material_fx.h) | Phase 3 S11b: the bind of a material with effects (repeat, scroll, detail pair, mip levels; its tiles and mode bits) and a plain material's mip chain; the effects' clock and tile arithmetic (pure, `material_fx.c`) |
| [src/render/anim_texture.h](../src/render/anim_texture.h), [anim_texture.c](../src/render/anim_texture.c) | A sprite sheet and its image, loaded into a slot together ([SPRITE_ANIM.md](SPRITE_ANIM.md#drawing-a-sheet-phase-3-s7b)) |
| [src/render/mesh_textures.h](../src/render/mesh_textures.h), [mesh_textures.c](../src/render/mesh_textures.c), [mesh_textures_load.c](../src/render/mesh_textures_load.c) | The resolver that loads a runtime mesh's textures into slots on demand ([MESH_SYSTEM.md](MESH_SYSTEM.md#the-textures-of-a-runtime-mesh)) |
| [src/scenes/game_textures.h](../src/scenes/game_textures.h) | The demo game's slot plan and cube faces |
| [src/render/tmem.h](../src/render/tmem.h), [tmem.c](../src/render/tmem.c) | The TMEM owner: placement, eviction, invalidation, draw order, a texture's parts (pure; `tests/host/test_tmem.c`) |
| [src/scene/scene.c](../src/scene/scene.c) | Loads and frees each scene's declared textures |
| [src/render/texture_format.h](../src/render/texture_format.h), [texture_format.c](../src/render/texture_format.c) | Phase 4 X1: the nine formats (`texture_format_info()`) and their TMEM arithmetic (`texture_format_tmem()`); pure, `tests/host/test_texture_format.c` |
| [src/render/texture_split.c](../src/render/texture_split.c), [texture_info.c](../src/render/texture_info.c), [texture_hooks.c](../src/render/texture_hooks.c) | Phase 4 X1: RGBA32's bind through the owner (both halves of TMEM); `texture_slot_info()`; the palette-load counter and the palette module's hooks, apart from `texture.c` so that its static data keeps its size |
| [src/render/palette.h](../src/render/palette.h), [palette.c](../src/render/palette.c) | Phase 4 X1: palette arithmetic and `PaletteAnim` (swap, set, cycle, tint); pure, `tests/host/test_palette.c` |
| [src/render/texture_palette.h](../src/render/texture_palette.h), [texture_palette.c](../src/render/texture_palette.c) | Phase 4 X1: a slot's palette through its ring, a sprite's in place, `texture_palette_update()` |
| [src/scenes/bench_tmem.c](../src/scenes/bench_tmem.c) | Bench = TMEM |
| [src/scenes/bench_formats.c](../src/scenes/bench_formats.c), [tools/gen_texfmt_assets.py](../tools/gen_texfmt_assets.py) | Bench = Formats and its textures (`assets/bench/formats/`, debug ROMs only) |
| [Makefile](../Makefile), [src/scenes/game.mk](../src/scenes/game.mk) | Asset conversion rules (PNG → sprite); the demo's RGBA16 twins (`TEX_TWINS`) and Bench = Formats' textures (`TEXFMT_*`), debug ROMs only |
