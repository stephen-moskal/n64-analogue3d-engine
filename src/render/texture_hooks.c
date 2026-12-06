#include "texture.h"
#include "texture_internal.h"

// What the texture module keeps for its Phase 4 X1 parts: the palette-load
// counter and the hooks into the palette module (texture_internal.h). Here,
// not in texture.c: data added there moves every static variable linked
// after it (the slot table, the bind's mode bytes, a game's per-object
// arrays) off the D-cache colours they were measured at (texture.c). This
// file's data follows the texture files' data in the link.

const uint16_t *const *texture_published_palettes;
void (*texture_slot_freed_hook)(int slot);
// Called by scene_update() once per frame (texture.h)
void (*texture_frame_hook)(void);

TexturePaletteLoads texture_palette_load_count;
static uint32_t frame_mark;

void texture_palette_loads(TexturePaletteLoads *out) {
    *out = texture_palette_load_count;
}

uint32_t texture_palette_loads_frame(void) {
    const uint32_t n = texture_palette_load_count.loads - frame_mark;
    frame_mark = texture_palette_load_count.loads;
    return n;
}
