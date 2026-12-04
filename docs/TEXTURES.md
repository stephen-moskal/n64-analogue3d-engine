# Texture System

The texture system loads sprite assets from the ROM filesystem into a table of numbered slots and binds them for drawing. A *TMEM owner* (Phase 3 S6) knows what the RDP's texture memory (TMEM) will hold, so a texture that is still there is not loaded again, within a draw, across draws and across frames.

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

## Formats

Formats are chosen per asset by sidecars (below). Phase 3 S6 made the slot textures CI4 where 16 colours change nothing: each was converted both ways (`mksprite --compress 0`), decoded, and its texels compared after RGBA5551 rounding (what RGBA16 keeps):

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
bool texture_slot_loaded(int slot);
bool texture_slot_size(int slot, int *w, int *h);    // the sprite's size in texels; false for an empty slot
uint32_t texture_slots_taken(void);                  // bit i: slot i holds a texture
int  texture_slot_pick(uint32_t taken, int lo, int hi);  // what texture_load() would take (pure, inline)
bool texture_slot_valid(int slot);                   // a slot number within 0..TEX_MAX_SLOTS-1 (inline)
void texture_cleanup(void);                          // frees every slot
```

`texture_load_slot()` reads from the ROM filesystem (paths start with `rom:/`; a wrong path stops at libdragon's `File not found` assertion) and asserts `sprite_fits_tmem()`, so an oversized texture fails at load time rather than during rendering. For a file that may be missing, look first with `stat()`, as the mesh texture resolver does: each look is one more walk of the ROM's directory (in ares 0.6–0.8 ms per lookup with this ROM's files: a look tried inside every load during Wave 5 added 6.6 ms to the Legacy scene's init, 6.0 ms to the benchmark's and 4.3 ms to the Showcase's, the reason the loads do not look by themselves). It also describes the sprite for the owner: its TMEM bytes, its tile (format, pitch, size) and, for a colour-indexed one, how many palette entries its texels use (the highest index + 1, read from the texels). Loading or freeing a slot drops the slot's texture from the owner's plan (its TMEM copy no longer belongs to the slot); `texture_cleanup()` drops everything.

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

**Sprites the owner does not plan for** — a detail texture or SHQ built into the sprite, `--texparms`, RGBA32 or YUV (split across both halves), a colour-indexed sprite without a palette — are loaded whole with `rdpq_sprite_upload()` at every bind, from TMEM address 0 with their own mode bits, and drop everything else from the plan. None of the shipped textures is one (a debug log line names such a slot when it loads). Mipmapped sprites were among them until Phase 3 S11b; they are planned now (below), unless they carry sampling parameters of their own. When such a sprite has mip levels or a detail texture, `rdpq_sprite_upload()` puts them on TILE1 and up, and the bind marks those tiles in libdragon's autosync (below, "Tiles past TILE0").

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
- **Two cases that work, slowly** (documented, not refused: the picture is right): a **CI8** sheet larger than TMEM puts every part's palette at entry 0, the whole upper half, so any two parts evict each other: one upload per draw that changes frame, however the draws are ordered. And a sheet that fits but is one the owner cannot plan (mipmaps, its own texparms, RGBA32) is loaded whole at every bind, like any such sprite ([TMEM residency](#tmem-residency)): one upload per draw. Make sheets CI4 (or a 16-bit format) without mipmaps.

Uploads per frame of the game, drawing N sprites of a sheet (the frame queue and the TMEM clients above: every frame starts empty):

| Sheet | Drawn | Uploads |
|---|---|---|
| fits whole (a sprite the owner plans: not mipmapped, not RGBA32) | any order | 1 per sheet |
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

Per-frame counters (`src/debug/stats.h`): `tex_uploads` (loads issued) and `tex_upload_bytes` (RDRAM bytes they read: texels, plus 2 bytes per palette colour), `tex_hits` and `tex_misses` (binds that found the texture in TMEM / loaded it; every miss is also an upload). They appear as `U:` in the demo HUD (`T:<triangles> U:<uploads> COL:… RAY:…`), on the Stats overlay page (`Tex <uploads> (<bytes>B)` and ` TMEM hit <n> miss <n>`), and as the `tex_uploads` / `tex_bytes` / `tex_hits` / `tex_misses` columns of `STATS` CSV rows ([PROFILING.md](PROFILING.md)).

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

| Texture Size | Format | TMEM Usage | Fits? |
|-------------|--------|------------|-------|
| 32x32 | RGBA16 | 2048 B | Yes (two at once) |
| 64x64 | RGBA16 | 8192 B | No (exceeds 4 KB) |
| 64x32 | RGBA16 | 4096 B | Yes (exactly: alone) |
| 32x32 | CI4 | 512 B + a 128-byte palette block | Yes (four at once) |
| 64x64 | CI4 | 2048 B + a 128-byte palette block | Yes (alone in the lower half) |
| 32x32 | CI8 | 1024 B + 8 B per colour (up to the whole upper half) | Yes |

For larger textures, consider CI4/CI8 (indexed color) or split into tiles.

## Source Files

| File | Purpose |
|------|---------|
| [src/render/texture.h](../src/render/texture.h) | The slot API (`texture_load_slot`, `texture_load`, `texture_slot_size`, `texture_bind`, `texture_order_table`; sheets: `texture_load_sheet`, `texture_select_part`) |
| [src/render/texture.c](../src/render/texture.c), [texture_part.c](../src/render/texture_part.c) | Slot table, load/free, sprite description (mip chains too), binds (loads, tile, TLUT mode), upload stats; a sheet's part bind (its commands in `texture_part.c`, so that `texture_bind()` keeps its pinned code) |
| [src/render/texture_fx.c](../src/render/texture_fx.c), [material_fx.h](../src/render/material_fx.h) | Phase 3 S11b: the bind of a material with effects (repeat, scroll, detail pair, mip levels; its tiles and mode bits) and a plain material's mip chain; the effects' clock and tile arithmetic (pure, `material_fx.c`) |
| [src/render/anim_texture.h](../src/render/anim_texture.h), [anim_texture.c](../src/render/anim_texture.c) | A sprite sheet and its image, loaded into a slot together ([SPRITE_ANIM.md](SPRITE_ANIM.md#drawing-a-sheet-phase-3-s7b)) |
| [src/render/mesh_textures.h](../src/render/mesh_textures.h), [mesh_textures.c](../src/render/mesh_textures.c), [mesh_textures_load.c](../src/render/mesh_textures_load.c) | The resolver that loads a runtime mesh's textures into slots on demand ([MESH_SYSTEM.md](MESH_SYSTEM.md#the-textures-of-a-runtime-mesh)) |
| [src/scenes/game_textures.h](../src/scenes/game_textures.h) | The demo game's slot plan and cube faces |
| [src/render/tmem.h](../src/render/tmem.h), [tmem.c](../src/render/tmem.c) | The TMEM owner: placement, eviction, invalidation, draw order, a texture's parts (pure; `tests/host/test_tmem.c`) |
| [src/scene/scene.c](../src/scene/scene.c) | Loads and frees each scene's declared textures |
| [src/scenes/bench_tmem.c](../src/scenes/bench_tmem.c) | Bench = TMEM |
| [Makefile](../Makefile), [src/scenes/game.mk](../src/scenes/game.mk) | Asset conversion rules (PNG → sprite); the demo's RGBA16 twins (`TEX_TWINS`, debug ROMs only) |
