#include "anim_texture.h"
#include "texture.h"
#include <sys/stat.h>
#include "../debug/engine_debug.h"

// A sheet and its image (anim_texture.h). Cold code: loads and frees.

// The sheet's format (ANM1's byte, ANIM_FMT_*) is compared with the sprite's
// tex_format_t as it is: the numberings must stay equal. After a libdragon
// upgrade that renumbers tex_format_t, update ANIM_FMT_* in anim_sprite.h and
// the table in tools/anim_build.py (FORMATS) together, and rebuild the sheets.
_Static_assert(ANIM_FMT_RGBA16 == FMT_RGBA16 && ANIM_FMT_RGBA32 == FMT_RGBA32 && ANIM_FMT_CI4 == FMT_CI4 &&
               ANIM_FMT_CI8 == FMT_CI8 && ANIM_FMT_IA4 == FMT_IA4 && ANIM_FMT_IA8 == FMT_IA8 &&
               ANIM_FMT_IA16 == FMT_IA16 && ANIM_FMT_I4 == FMT_I4 && ANIM_FMT_I8 == FMT_I8,
               "ANIM_FMT_* must equal libdragon's tex_format_t: after a libdragon change, update ANIM_FMT_* in "
               "anim_sprite.h and FORMATS in tools/anim_build.py, then rebuild the sheets");

static const char *const status_names[] = {
    [ANIM_TEXTURE_OK]      = "ok",
    [ANIM_TEXTURE_SHEET]   = "sheet",
    [ANIM_TEXTURE_MISSING] = "missing",
    [ANIM_TEXTURE_NO_SLOT] = "no_slot",
    [ANIM_TEXTURE_FORMAT]  = "format",
    [ANIM_TEXTURE_SIZE]    = "size",
};

const char *anim_texture_status_name(AnimTextureStatus status) {
    return (unsigned)status < sizeof(status_names) / sizeof(status_names[0]) ? status_names[status] : "?";
}

// A refused load leaves nothing behind: an empty sheet, no slot
static AnimTextureStatus refuse(AnimTexture *t, AnimTextureStatus why, const char *path, const char *detail) {
    if (t->slot != TEX_SLOT_NONE) texture_free_slot(t->slot);
    anim_sheet_free(&t->sheet);
    t->slot = TEX_SLOT_NONE;
    t->loaded = false;
    t->whole = false;
    t->status = (uint8_t)why;
    ENGINE_LOG("anim_texture_load: %s: %s (%s): nothing loaded\n", path, anim_texture_status_name(why), detail);
    (void)detail;
    return why;
}

AnimTextureStatus anim_texture_load(AnimTexture *t, const char *anim_path, int lo, int hi) {
    // Loading over a loaded one would leave its slot and its sheet behind
    assertf(!t->loaded, "anim_texture_load(%s): this AnimTexture holds a loaded sheet (slot %d): "
            "anim_texture_free() it first", anim_path, t->slot);
    t->slot = TEX_SLOT_NONE;
    t->loaded = false;
    t->whole = false;
    AnimLoadStatus st = anim_sheet_load(&t->sheet, anim_path);   // empty on failure
    t->sheet_status = (uint8_t)st;
    if (st != ANIM_LOAD_OK) return refuse(t, ANIM_TEXTURE_SHEET, anim_path, anim_load_status_name(st));

    // libdragon's file layer asserts on a missing file: look first
    const char *sprite = anim_sheet_sprite_path(&t->sheet);
    struct stat fs;
    if (stat(sprite, &fs) != 0) return refuse(t, ANIM_TEXTURE_MISSING, anim_path, sprite);

    int slot = texture_load_sheet(sprite, lo, hi);
    if (slot == TEX_SLOT_NONE) return refuse(t, ANIM_TEXTURE_NO_SLOT, anim_path, sprite);
    t->slot = (int16_t)slot;

    int w, h;
    texture_slot_size(slot, &w, &h);
    switch (anim_sheet_check_image(&t->sheet, texture_slot_format(slot), w, h)) {
    case ANIM_IMAGE_OK:       break;
    case ANIM_IMAGE_FORMAT:   return refuse(t, ANIM_TEXTURE_FORMAT, anim_path, sprite);
    case ANIM_IMAGE_SIZE:     return refuse(t, ANIM_TEXTURE_SIZE, anim_path, sprite);
    case ANIM_IMAGE_NO_SHEET: return refuse(t, ANIM_TEXTURE_SHEET, anim_path, "empty");
    }
    t->whole = !texture_slot_parts(slot);
    t->loaded = true;
    t->status = ANIM_TEXTURE_OK;
    debugf("anim_texture_load: %s: slot %d, %dx%d, %s\n", anim_path, slot, w, h,
           t->whole ? "whole in TMEM" : "a frame at a time");
    return ANIM_TEXTURE_OK;
}

// The image first: its sprite waits for the RDP (engine_call_after_rdp, by
// texture_free_slot), the sheet is the CPU's alone
void anim_texture_free(AnimTexture *t) {
    if (t->loaded && t->slot != TEX_SLOT_NONE) texture_free_slot(t->slot);
    if (t->loaded) anim_sheet_free(&t->sheet);
    t->slot = TEX_SLOT_NONE;
    t->loaded = false;
    t->whole = false;
}
