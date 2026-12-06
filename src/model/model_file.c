// Models (model.h, docs/MODELS.md): a .t3dm file loaded with its textures and
// its draw recorded into blocks, drawn whole, by part, opaque and translucent
// apart, with scrolling textures; and the matrix builders. Cold code: a draw
// is a few commands per part.
//
// The blocks. Tiny3D records a model's draw as one sequence in which each
// material sets only what differs from the material before (T3DModelState).
// The module records each material on its own instead, with its whole state,
// and each part (a Tiny3D object: vertex loads and triangles) on its own, so
// that any subset of parts draws correctly: the opaque ones, the translucent
// ones (with Z writes off, recorded into their material's block), one part.
// A draw runs a part's material block only when the material changes, so a
// model whose parts share a material uploads its texture once.

// For size, not speed: the module is cold code (a few calls per pass and
// model), and -Os keeps it within its static-RAM budget (docs/MODELS.md,
// "Costs": about 9 KB of code against 12 KB at -O2). Its functions lose the
// 32-byte alignment libdragon's backtrace uses as a last hint for a leaf
// function without symbols (debug builds have the symbol table)
#include "model_internal.h"
#include "../engine/engine.h"
#include "../engine/hot.h"              // ENGINE_NOINIT
#include "../debug/engine_debug.h"
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

// Why a load or a scroll was refused: named in debug builds' log only (a
// release build keeps no string of it)
enum {
    FAIL_NONE, FAIL_NO_FILE, FAIL_VERSION, FAIL_NOT_T3DM, FAIL_TEXTURE, FAIL_SKELETON, FAIL_MATERIALS, FAIL_HEAP,
    FAIL_SCROLL_INDEX, FAIL_SCROLL_NO_TEXTURE, FAIL_SCROLL_VERTEX_FX, FAIL_SCROLL_CLAMPED,
    FAIL_MAT_RECORDING, FAIL_MAT_VALUE, FAIL_MAT_SCROLLS, FAIL_OUTLINE_SIZE, FAIL_OUTLINE_CLAMPED, FAIL_OUTLINE_PART,
    FAIL_COUNT
};
#if ENGINE_DEBUG
static const char *const FAIL_WHY[] = {
    [FAIL_NONE] = "", [FAIL_NO_FILE] = "no such file", [FAIL_VERSION] = "a .t3dm of another version (rebuild it)",
    [FAIL_NOT_T3DM] = "not a .t3dm (or a compressed one)", [FAIL_TEXTURE] = "a texture the ROM does not hold",
    [FAIL_SKELETON] = "a skeleton or animation (Phase 5)",
    [FAIL_MATERIALS] = "more materials than MODEL_MAX_MATERIALS", [FAIL_HEAP] = "no heap for its part table",
    [FAIL_SCROLL_INDEX] = "no such material", [FAIL_SCROLL_NO_TEXTURE] = "it has no texture",
    [FAIL_SCROLL_VERTEX_FX] = "it has a vertex effect of its own",
    [FAIL_SCROLL_CLAMPED] = "a scrolled side must repeat (Clamp off, a power of two)",
    [FAIL_MAT_RECORDING] = "a frame records (change materials in update code: on_init)",
    [FAIL_MAT_VALUE] = "a value outside its enum (ModelBlend, ModelVertexFx, ModelColorSource)",
    [FAIL_MAT_SCROLLS] = "it scrolls (model_set_scroll(..., 0, 0) first: the scroll is a vertex effect too)",
    [FAIL_OUTLINE_SIZE] = "a size below 1: nothing drawn",
    [FAIL_OUTLINE_CLAMPED] = "a size above 64 (OUTLINE_SIZE_MAX): drawn at 64",
    [FAIL_OUTLINE_PART] = "no such part (MODEL_ALL_PARTS: every opaque part): nothing drawn",
};
#endif

// A refused load is logged once per reason, naming the first file refused for
// it, as the module's other refusals are (model_refuse): a game that tries a
// missing file again every scene does not fill the log. `texture`: the
// texture the ROM does not hold (FAIL_TEXTURE), else NULL
static void log_load(const char *path, int fail, const char *texture) {
#if ENGINE_DEBUG
    static bool logged[FAIL_COUNT];
    if (fail <= FAIL_NONE || fail >= FAIL_COUNT || logged[fail]) return;
    logged[fail] = true;
    if (texture) ENGINE_LOG("model_load: %s: texture %s is not in the ROM\n", path, texture);
    ENGINE_LOG("model_load: %s: %s: an empty model (draws nothing; logged once for this reason)\n", path,
               FAIL_WHY[fail]);
#else
    (void)path;
    (void)fail;
    (void)texture;
#endif
}

// A refusal of model_set_material() or model_draw_outline(), logged once per
// reason: a game that repeats the call (each scene, each frame) does not fill
// the log. `index`: the material or the part
static void log_refusal(const char *fn, int index, int fail) {
#if ENGINE_DEBUG
    static bool logged[FAIL_COUNT];
    if (fail <= FAIL_NONE || fail >= FAIL_COUNT || logged[fail]) return;
    logged[fail] = true;
    ENGINE_LOG("%s: %d: %s (logged once for this reason)\n", fn, index, FAIL_WHY[fail]);
#else
    (void)fn;
    (void)index;
    (void)fail;
#endif
}

static bool file_exists(const char *path, uint32_t *bytes) {
    struct stat st;
    if (stat(path, &st) != 0) return false;
    if (bytes) *bytes = (uint32_t)st.st_size;
    return true;
}

// Tiny3D's loader asserts on a file that is not a .t3dm of its version: the
// header is read first (fopen: libdragon's file helpers are linked anyway)
static ModelFileCheck check_header(const char *path) {
    uint8_t head[4] = {0};
    FILE *f = fopen(path, "rb");
    if (!f) return MODEL_FILE_SHORT;
    const int n = (int)fread(head, 1, sizeof(head), f);
    fclose(f);
    return model_file_check(head, n, MODEL_T3DM_VERSION);
}

// A material's texture that the ROM does not hold would assert in
// sprite_load() when its block is recorded: its path, or NULL
static const char *missing_texture(const T3DMaterialTexture *tex) {
    if (!tex->texPath || tex->texReference || file_exists(tex->texPath, NULL)) return NULL;
    return tex->texPath;
}

static color_t not_color(color_t c) {
    return (color_t){(uint8_t)~c.r, (uint8_t)~c.g, (uint8_t)~c.b, (uint8_t)~c.a};
}

#if ENGINE_DEBUG
static int record_words;            // the last recorded block's size (record_material())

// The words a block's command list holds from `start`, the first word of its
// first chunk (where rspq_block_begin() leaves the write pointer), to rspq's
// write pointer now. libdragon chains a block's list in chunks of 64, 128 ...
// words: at a change of chunk it writes, at its write position, the jump to
// the next chunk that the chunk's last word holds too (rspq.c,
// rspq_chain_next()). -1 when the list is not laid out so
static int block_words(volatile uint32_t *start, volatile uint32_t *sentinel) {
    int size = RSPQ_BLOCK_MIN_SIZE;
    if (sentinel != start + size - (RSPQ_MAX_SHORT_COMMAND_SIZE + 2)) return -1;
    int words = 0;
    volatile uint32_t *p = start;
    for (int chunks = 0; !(rspq_cur_pointer >= p && rspq_cur_pointer < p + size); chunks++) {
        const uint32_t jump = p[size - 1];
        volatile uint32_t *q = p;
        while (q < p + size - 1 && *q != jump) q++;
        if (q == p + size - 1 || chunks > 8) return -1;
        words += (int)(q - p);
        p = VirtualUncachedAddr(jump & 0xFFFFFF);
        if (size < RSPQ_BLOCK_MAX_SIZE) size *= 2;
    }
    return words + (int)(rspq_cur_pointer - p);
}
#endif

// A material's block with its whole state: Tiny3D's draw state made to
// differ from the material in every value it compares, so that each is set.
// Its vertex effect too, "none" included: the material before it in a draw
// may have had one (Fast64's texture generation), and a scroll is set after
// the block. Its fog is left to the pass (the bridge decides; a material's
// Fast64 fog switch is not used), except that a material whose picture
// depends on the shade alpha turns it off: a fogged pass would hand it the
// fog amount there (the draw turns it back on after it).
//
// What a block costs the RSP is mostly its overlay changes: Tiny3D's state
// commands and rdpq's mode commands belong to two RSP overlays, and at every
// change between them rspq saves the one and loads the other's code and data
// (rsp_queue.inc, rspq_load_overlay), a few microseconds each. So a block
// holds rdpq's commands in one run. A material that needs nothing more is
// Tiny3D's own recording, as before M1: its vertex effect, the RDP's state
// (the uploads' mode changes and its combiner, blender and colours), its
// draw flags. One that needs more records its own changes and Tiny3D's in one
// freeze of the mode, evaluated once at Tiny3D's rdpq_mode_end(), and
// Tiny3D's two state commands after it, together:
//   - a mipmapped texture (`leveled`): its upload turns the level
//     interpolation on at once, which libdragon refuses while the combiner
//     is still a 2-cycle material's from before (an RSP assert,
//     RDPQ_ASSERT_MIPMAP_COMB2, TINY3D_FINDINGS R9); frozen, it waits for
//     the new combiner;
//   - no texture in a model with mip levels (mip_off): it would keep the
//     levels of a mipmapped material drawn before it (R9), so it turns them
//     off before that evaluation meets its combiner;
//   - a translucent material: Z writes off (the importer's mode mask has no
//     Z-update bit, R3; the draw's mode pop turns them back on);
//   - a fogless one: the fog off.
// Tiny3D's material keeps them: its mode mask is the alpha compare, the
// sampling and the Z mode, its blender the second step (the fog is the first)
static rspq_block_t *record_material(T3DMaterial *mat, bool translucent, bool fogless, bool mip_off, bool leveled) {
    T3DModelState st = t3d_model_state_create();
    st.lastFogMode = mat->fogMode;
    st.lastVertFXFunc = (typeof(st.lastVertFXFunc))~mat->vertexFxFunc;
    st.lastRenderFlags = ~mat->renderFlags;
    st.lastCC = ~mat->colorCombiner;
    st.lastOtherMode = ~mat->otherModeValue;
    st.lastBlendMode = ~mat->blendMode;
    st.lastPrimColor = not_color(mat->primColor);
    st.lastEnvColor = not_color(mat->envColor);
    st.lastBlendColor = not_color(mat->blendColor);
    const bool frozen = leveled || translucent || fogless || mip_off;
    if (frozen) {
        // Tiny3D's two state commands are sent below, after the RDP's state
        st.lastVertFXFunc = mat->vertexFxFunc;
        st.lastUvGenParams[0] = mat->textureA.texWidth;
        st.lastUvGenParams[1] = mat->textureA.texHeight;
        st.lastRenderFlags = mat->renderFlags;
    }
    rspq_block_begin();
#if ENGINE_DEBUG
    volatile uint32_t *start = rspq_cur_pointer, *sentinel = rspq_cur_sentinel;
#endif
    if (frozen) {
        rdpq_mode_begin();
        if (mip_off) rdpq_mode_mipmap(MIPMAP_NONE, 0);
        if (translucent) rdpq_mode_zbuf(true, false);
        if (fogless) rdpq_mode_fog(0);
    }
    t3d_model_draw_material(mat, &st);
    if (frozen) {
        if (!mat->colorCombiner) rdpq_mode_end();       // Tiny3D set no mode: its end did not come
        t3d_state_set_vertex_fx((enum T3DVertexFX)mat->vertexFxFunc, (int16_t)mat->textureA.texWidth,
                                (int16_t)mat->textureA.texHeight);
        t3d_state_set_drawflags((enum T3DDrawFlags)mat->renderFlags);
        if (fogless) t3d_fog_set_enabled(false);
    }
#if ENGINE_DEBUG
    record_words = block_words(start, sentinel);
#endif
    return rspq_block_end();
}

static bool textured(const T3DMaterial *mat) {
    return mat->textureA.texPath || mat->textureB.texPath;
}

// A material's texture with mip levels (its sprite is loaded once its block is recorded)
static bool mip_levels(const T3DMaterialTexture *tex) {
    return tex->texture && sprite_get_lod_pixels(tex->texture, 1).buffer;
}

// A material with a mipmapped texture (loaded: after its block's first recording)
static bool material_mips(const T3DMaterial *mat) {
    return mip_levels(&mat->textureA) || mip_levels(&mat->textureB);
}

static void free_block(void *block) { rspq_block_free(block); }

// What a material costs to switch to, one row per material in debug builds:
// its block's size in RSP words and whether its mode is frozen (one mode
// evaluation, record_material()). The first load of a file in a run only (a
// scene loaded again records the same blocks); past BLOCK_LOG_FILES files, none
#define BLOCK_LOG_FILES 16
static bool log_blocks_of(const char *path) {
#if ENGINE_DEBUG
    static uint32_t seen[BLOCK_LOG_FILES];
    static int count;
    uint32_t h = 5381;
    for (const char *c = path; *c; c++) h = h * 33u + (uint8_t)*c;
    for (int i = 0; i < count; i++) {
        if (seen[i] == h) return false;
    }
    if (count == BLOCK_LOG_FILES) return false;
    seen[count++] = h;
    return true;
#else
    (void)path;
    return false;
#endif
}

static void log_block(const char *path, const T3DMaterial *mat, bool frozen) {
#if ENGINE_DEBUG
    ENGINE_LOG("MODEL_BLOCK,%s,%s,words=%d,frozen=%d\n", path, mat->name ? mat->name : "?", record_words, frozen);
#else
    (void)path;
    (void)mat;
    (void)frozen;
#endif
}

// Which materials draw in a fogged pass without fog, named once a run
static void log_fogless(const char *path, const T3DMaterial *mat) {
#if ENGINE_DEBUG
    static bool logged;
    if (logged) return;
    logged = true;
    ENGINE_LOG("model_load: %s: material %s depends on the shade alpha (vertex alpha), which a fogged pass gives the "
               "fog: it is drawn without fog there (docs/MATERIALS.md; logged once)\n", path,
               mat->name ? mat->name : "?");
#else
    (void)path;
    (void)mat;
#endif
}

// Whether a material's alpha reaches the picture: blended, or compared
static bool alpha_used(const T3DMaterial *mat) {
    return mat->blendMode != 0 || (mat->otherModeValue & SOM_ALPHACOMPARE_MASK);
}

// What a draw hands to batch_material_extra() for this material (ModelMat.extra)
static void mat_extra(ModelMat *mm) {
    mm->extra = (uint8_t)(((mm->rate[0] || mm->rate[1]) ? MODEL_MAT_SCROLL : 0) |
                          ((mm->unshaded || mm->fogless) ? MODEL_MAT_FOGGED : 0));
}

// The block that turns Tiny3D's fog on again after a fogless material, once
// per model
static void need_fog_on(ModelData *d) {
    if (d->fog_on) return;
    rspq_block_begin();
    t3d_fog_set_enabled(true);
    d->fog_on = rspq_block_end();
}

static int find_material(const ModelData *d, const T3DMaterial *mat) {
    for (int i = 0; i < d->mat_count; i++) {
        if (d->mat[i].mat == mat) return i;
    }
    return NO_MATERIAL;
}

static void free_data(void *p) {
    ModelData *d = p;
    for (int i = 0; i < d->mat_count; i++) {
        if (d->mat[i].block) rspq_block_free(d->mat[i].block);
    }
    if (d->fog_on) rspq_block_free(d->fog_on);
    t3d_model_free(d->t3d);         // the parts' blocks (userBlock) and the textures (Tiny3D's cache)
    free(d);
}

bool model_load(Model *m, const char *path) {
    // Recording blocks asserts while a frame records, and so would Tiny3D's
    // start: refused before m is touched, so a model m holds stays loaded
    if (engine_frame_recording_inline()) {
        model_refuse(MODEL_WHY_RECORDING);
        return false;
    }
    if (m->data) model_free(m);
    *m = (Model){0};
    if (!model_start()) return false;
    uint32_t bytes = 0;
    int fail = FAIL_NONE;
    if (!file_exists(path, &bytes)) {
        fail = FAIL_NO_FILE;
    } else {
        const ModelFileCheck hc = check_header(path);
        if (hc != MODEL_FILE_OK) fail = hc == MODEL_FILE_VERSION ? FAIL_VERSION : FAIL_NOT_T3DM;
    }
    if (fail) {
        log_load(path, fail, NULL);
        return false;
    }
    T3DModel *t = t3d_model_load(path);

    // Count what the module keeps per part and material, and refuse what it cannot draw
    int parts = 0, mats = 0;
    const char *absent = NULL;      // a texture the ROM does not hold (its path is in t)
    for (uint32_t i = 0; i < t->chunkCount && !fail; i++) {
        const char type = t->chunkOffsets[i].type;
        const T3DMaterial *mat = (const T3DMaterial *)((const char *)t + (t->chunkOffsets[i].offset & 0x00FFFFFF));
        if (type == T3D_CHUNK_TYPE_OBJECT) {
            parts++;
        } else if (type == T3D_CHUNK_TYPE_MATERIAL) {
            absent = missing_texture(&mat->textureA);
            if (!absent) absent = missing_texture(&mat->textureB);
            if (absent) fail = FAIL_TEXTURE;
            mats++;
        } else if (type == T3D_CHUNK_TYPE_SKELETON || type == T3D_CHUNK_TYPE_ANIM) {
            fail = FAIL_SKELETON;
        }
    }
    if (!fail && mats > MODEL_MAX_MATERIALS) fail = FAIL_MATERIALS;
    ModelData *d = NULL;
    const size_t table = sizeof(ModelData) + sizeof(ModelMat) * (size_t)mats + sizeof(ModelPart) * (size_t)parts;
    if (!fail) {
        d = malloc(table);
        if (!d) fail = FAIL_HEAP;
    }
    if (fail) {
        // Nothing of it has been recorded: back to the heap at once (after
        // the log, which reads the texture's path from it)
        log_load(path, fail, absent);
        t3d_model_free(t);
        return false;
    }
    memset(d, 0, table);
    d->t3d = t;
    d->part = (ModelPart *)&d->mat[mats];

    // The materials, then the parts, each recorded into a block of its own.
    // The textured materials first: recording one loads its textures, which
    // say whether the model has mip levels that an untextured material must
    // turn off (in file order in mat[]: the parts find theirs by pointer)
    uint32_t hashes[2 * MODEL_MAX_MATERIALS];
    int textures = 0;
    bool has_mips = false;
    const bool log_blocks = log_blocks_of(path);
    T3DModelIter it;
    for (int with_texture = 1; with_texture >= 0; with_texture--) {
        it = t3d_model_iter_create(t, T3D_CHUNK_TYPE_MATERIAL);
        for (int i = 0; t3d_model_iter_next(&it); i++) {
            T3DMaterial *mat = it.material;
            if (textured(mat) != (with_texture == 1)) continue;
            ModelMat *mm = &d->mat[i];
            mm->mat = mat;
            mm->translucent = mat->blendMode != 0;
            mm->unshaded = !(mat->renderFlags & T3D_FLAG_SHADED);
            mm->fogless = model_combiner_reads_shade_alpha(mat->colorCombiner, alpha_used(mat));
            mm->mip_off = !with_texture && has_mips;
            if (mm->fogless) {
                log_fogless(path, mat);
                need_fog_on(d);
            }
            mat_extra(mm);
            mm->block = record_material(mat, mm->translucent, mm->fogless, mm->mip_off, false);
            // Its textures are loaded now: a mipmapped one is recorded again
            // with the mode frozen (record_material(); never run, freed at once)
            const bool leveled = material_mips(mat);
            if (leveled) {
                rspq_block_free(mm->block);
                mm->block = record_material(mat, mm->translucent, mm->fogless, mm->mip_off, true);
            }
            has_mips |= leveled;
            if (log_blocks) log_block(path, mat, leveled || mm->translucent || mm->fogless || mm->mip_off);
            if (mat->vertexFxFunc != T3D_VERTEX_FX_NONE) d->vertex_fx = true;
            const uint32_t h[2] = {mat->textureA.texPath ? mat->textureA.textureHash : 0,
                                   mat->textureB.texPath ? mat->textureB.textureHash : 0};
            for (int k = 0; k < 2; k++) {
                bool seen = h[k] == 0;
                for (int j = 0; j < textures && !seen; j++) seen = hashes[j] == h[k];
                if (!seen) hashes[textures++] = h[k];
            }
        }
    }
    d->mat_count = (uint16_t)mats;
    // The parts in the file's order, but the opaque decals after every other
    // part: a decal draws only where the surface under it is drawn already,
    // and the importer orders objects by name alone (TINY3D_FINDINGS I10)
    uint32_t tris = 0, verts = 0;
    for (int decals = 0; decals < 2; decals++) {
        it = t3d_model_iter_create(t, T3D_CHUNK_TYPE_OBJECT);
        while (t3d_model_iter_next(&it)) {
            T3DObject *obj = it.object;
            if (model_mat_opaque_decal(obj->material) != (decals == 1)) continue;
            ModelPart *p = &d->part[d->part_count++];
            p->obj = obj;
            p->mat = (uint8_t)find_material(d, obj->material);
            p->translucent = p->mat != NO_MATERIAL && d->mat[p->mat].translucent;
            for (uint32_t k = 0; k < obj->numParts; k++) p->vertices = (uint16_t)(p->vertices + obj->parts[k].vertLoadCount);
            rspq_block_begin();
            t3d_model_draw_object(obj, NULL);
            p->block = obj->userBlock = rspq_block_end();
            tris += obj->triCount;
            verts += p->vertices;
            if (p->translucent) m->translucent_parts++;
        }
    }

    m->data = d;
    m->bounds = model_box_from_s16(t->aabbMin, t->aabbMax);
    m->parts = d->part_count;
    m->materials = d->mat_count;
    m->textures = (uint16_t)textures;
    m->triangles = tris;
    m->vertices = verts;
    m->file_bytes = bytes;
    return true;
}

void model_free(Model *m) {
    // Frames still queued run its blocks and sample its textures: one call
    // for all of it
    if (m->data) engine_call_after_rdp(free_data, m->data);
    *m = (Model){0};
}

// --- Drawing ---

enum { DRAW_OPAQUE, DRAW_TRANSLUCENT, DRAW_ONE };

// Parts first .. end - 1 of the kind `which` (with a list: the parts
// list[first] .. list[end - 1], whatever their kind) with `matrix`, then the
// pass's state back: the RDP mode (pushed before, popped after: whatever the
// materials changed through rdpq's mode calls), Tiny3D's fog after a fogless
// material, its draw flags and its vertex effect (a scroll's or a
// material's). A material change is the material's block; one that needs
// more (a scroll, fog handling) goes through the cold batch_material_extra()
MODEL_HOT_LOOP static void draw_parts(const Model *m, const T3DMat4FP *matrix, int which, int first, int end, const uint16_t *list) {
    model_frame_sync();
    if (!m->data || !matrix) return;
    if (!model_pass_state.open) {
        model_refuse(MODEL_WHY_NO_PASS);
        return;
    }
    const ModelData *d = m->data;
    const unsigned extra = model_draw_extra_mask();
    t3d_matrix_push(matrix);
    rdpq_mode_push();
    int last = -1;
    unsigned state = 0;
    uint32_t tris = 0, verts = 0;
    for (int i = first; i < end; i++) {
        const int index = list ? list[i] : i;
        if (index >= d->part_count) continue;
        const ModelPart *p = &d->part[index];
        if (which != DRAW_ONE && p->translucent != (which == DRAW_TRANSLUCENT)) continue;
        if (p->mat != last && p->mat != NO_MATERIAL) {
            const ModelMat *mm = &d->mat[p->mat];
            if ((state & MODEL_DRAW_FOG_OFF) || (mm->extra & extra)) state = batch_material_extra(d, mm, state);
            else rspq_block_run(mm->block);
            last = p->mat;
        }
        rspq_block_run(p->block);
        tris += p->obj->triCount;
        verts += p->vertices;
    }
    if (state & MODEL_DRAW_FOG_OFF) rspq_block_run(d->fog_on);
    rdpq_mode_pop();
    t3d_state_set_drawflags((enum T3DDrawFlags)model_pass_state.drawflags);
    if ((state & MODEL_DRAW_OFFSET) || d->vertex_fx) t3d_state_set_vertex_fx(T3D_VERTEX_FX_NONE, 0, 0);
    t3d_matrix_pop(1);
    model_pass_state.triangles += tris;
    model_pass_state.vertices += verts;
    model_pass_state.draws++;
}

// A material change that needs more than the block (model_internal.h), for
// draw_parts() and the batch draw alike. Cold: the common material change of
// a draw is its block alone, run by the marked loop
__attribute__((noinline)) unsigned batch_material_extra(const ModelData *d, const ModelMat *mm, unsigned state) {
    if (state & MODEL_DRAW_FOG_OFF) {
        // The material before turned the pass's fog off: its blender back
        // (the pass's mode, popped and pushed again) and Tiny3D's fog
        rdpq_mode_pop();
        rdpq_mode_push();
        rspq_block_run(d->fog_on);
        state &= ~(unsigned)MODEL_DRAW_FOG_OFF;
    }
    rspq_block_run(mm->block);
    if (model_pass_state.fog) {
        if (mm->fogless) state |= MODEL_DRAW_FOG_OFF;
        // In a fogged pass the blender reads the shade alpha, which a
        // triangle without shade does not have (the RDP's result is
        // undefined, libdragon's validator calls it an error): such a
        // material's triangles are sent shaded there, as the CPU path
        // switches to its shade formats when fog is on
        if (mm->unshaded)
            t3d_state_set_drawflags((enum T3DDrawFlags)(mm->mat->renderFlags | T3D_FLAG_SHADED));
    }
    if (mm->rate[0] || mm->rate[1]) {
        // Before the part's vertex loads, which add it
        const uint64_t now = material_fx_time();
        t3d_state_set_vertex_fx(T3D_VERTEX_FX_UV_OFFSET, (int16_t)model_scroll_offset(mm->rate[0], now, mm->period[0]),
                                (int16_t)model_scroll_offset(mm->rate[1], now, mm->period[1]));
        state |= MODEL_DRAW_OFFSET;
    }
    return state;
}

MODEL_HOT void model_draw(const Model *m, const T3DMat4FP *matrix) {
    if (m->parts > m->translucent_parts) draw_parts(m, matrix, DRAW_OPAQUE, 0, m->parts, NULL);
}

MODEL_HOT void model_draw_translucent(const Model *m, const T3DMat4FP *matrix) {
    if (m->translucent_parts) draw_parts(m, matrix, DRAW_TRANSLUCENT, 0, m->parts, NULL);
}

MODEL_HOT void model_draw_part(const Model *m, int part, const T3DMat4FP *matrix) {
    if (part >= 0 && part < m->parts) draw_parts(m, matrix, DRAW_ONE, part, part + 1, NULL);
}

MODEL_HOT void model_draw_part_list(const Model *m, const uint16_t *parts, int count, const T3DMat4FP *matrix) {
    if (parts && count > 0) draw_parts(m, matrix, DRAW_ONE, 0, count, parts);
}

MODEL_HOT const T3DMat4FP *model_draw_srt(const Model *m, const vec3_t *scale, const vec3_t *rot, const vec3_t *pos) {
    if (!m->data) return NULL;
    T3DMat4FP *slot = model_frame_matrix();
    if (!slot) return NULL;
    model_matrix_srt(slot, scale, rot, pos);
    model_draw(m, slot);
    return slot;
}

// --- Parts and materials ---

static const ModelPart *part_of(const Model *m, int part) {
    return (m->data && part >= 0 && part < m->parts) ? &m->data->part[part] : NULL;
}

int model_part_find(const Model *m, const char *name) {
    for (int i = 0; i < m->parts; i++) {
        const char *n = m->data->part[i].obj->name;
        if (n && strcmp(n, name) == 0) return i;
    }
    return -1;
}

const char *model_part_name(const Model *m, int part) {
    const ModelPart *p = part_of(m, part);
    return (p && p->obj->name) ? p->obj->name : "";
}

bool model_part_bounds(const Model *m, int part, ModelBox *out) {
    const ModelPart *p = part_of(m, part);
    *out = p ? model_box_from_s16(p->obj->aabbMin, p->obj->aabbMax) : (ModelBox){0};
    return p != NULL;
}

bool model_part_translucent(const Model *m, int part) {
    const ModelPart *p = part_of(m, part);
    return p && p->translucent;
}

int model_part_material(const Model *m, int part) {
    const ModelPart *p = part_of(m, part);
    return (p && p->mat != NO_MATERIAL) ? p->mat : -1;
}

int model_part_triangles(const Model *m, int part) {
    const ModelPart *p = part_of(m, part);
    return p ? (int)p->obj->triCount : 0;
}

int model_material_find(const Model *m, const char *name) {
    for (int i = 0; m->data && i < m->materials; i++) {
        const char *n = m->data->mat[i].mat->name;
        if (n && strcmp(n, name) == 0) return i;
    }
    return -1;
}

bool model_set_scroll(Model *m, int material, float s_per_second, float t_per_second) {
    ModelMat *mm = (m->data && material >= 0 && material < m->materials) ? &m->data->mat[material] : NULL;
    const T3DMaterialTexture *tex = mm ? &mm->mat->textureA : NULL;
    const int16_t rate[2] = {MATERIAL_FX_RATE(s_per_second), MATERIAL_FX_RATE(t_per_second)};
    uint16_t period[2] = {0, 0};
    int fail = !mm ? FAIL_SCROLL_INDEX : !tex->texPath ? FAIL_SCROLL_NO_TEXTURE
             : mm->mat->vertexFxFunc != T3D_VERTEX_FX_NONE ? FAIL_SCROLL_VERTEX_FX : FAIL_NONE;
    for (int k = 0; k < 2 && !fail; k++) {
        // A mirrored side repeats every two images
        const T3DMaterialAxis *axis = k ? &tex->t : &tex->s;
        period[k] = (uint16_t)model_scroll_period((k ? tex->texHeight : tex->texWidth) * (axis->mirror ? 2 : 1),
                                                  axis->shift);
        if (rate[k] && (axis->clamp || !period[k])) fail = FAIL_SCROLL_CLAMPED;
    }
    if (fail) {
        ENGINE_LOG("model_set_scroll: material %d: %s\n", material, FAIL_WHY[fail]);
        return false;
    }
    mm->rate[0] = rate[0];
    mm->rate[1] = rate[1];
    mm->period[0] = period[0];
    mm->period[1] = period[1];
    mat_extra(mm);
    return true;
}

// --- Material classes from code ---

static const uint32_t BLENDS[] = {
    [MODEL_BLEND_OPAQUE] = 0, [MODEL_BLEND_ALPHA] = RDPQ_BLENDER_MULTIPLY, [MODEL_BLEND_ADD] = RDPQ_BLENDER_ADDITIVE,
};
static const uint8_t VERTEX_FX[] = {
    [MODEL_VFX_NONE] = T3D_VERTEX_FX_NONE, [MODEL_VFX_SPHERICAL] = T3D_VERTEX_FX_SPHERICAL_UV,
    [MODEL_VFX_CEL_COLOR] = T3D_VERTEX_FX_CELSHADE_COLOR, [MODEL_VFX_CEL_ALPHA] = T3D_VERTEX_FX_CELSHADE_ALPHA,
};

// A colour's source: Tiny3D's material sets a colour only when its flag is on
// (setColorFlags: 1 prim, 2 env), else the draw's colour stays
static void color_source(T3DMaterial *mat, color_t *color, uint8_t flag, int source, color_t value) {
    if (source == MODEL_COLOR_SET) {
        mat->setColorFlags |= flag;
        *color = value;
    } else if (source == MODEL_COLOR_DRAW) {
        mat->setColorFlags &= (uint8_t)~flag;
    }
}

bool model_set_material(Model *m, int material, const ModelMaterialOpts *opts) {
    ModelData *d = m->data;
    ModelMat *mm = (d && material >= 0 && material < m->materials) ? &d->mat[material] : NULL;
    const ModelMaterialOpts o = opts ? *opts : MODEL_MATERIAL_OPTS();
    const bool fx = o.vertex_fx != MODEL_VFX_KEEP && o.vertex_fx != MODEL_VFX_NONE;
    // Recording a block asserts while a frame records
    const int fail = engine_frame_recording_inline() ? FAIL_MAT_RECORDING : !mm ? FAIL_SCROLL_INDEX
                   : (o.blend > MODEL_BLEND_ADD || o.vertex_fx > MODEL_VFX_CEL_ALPHA ||
                      o.prim_source > MODEL_COLOR_DRAW || o.env_source > MODEL_COLOR_DRAW) ? FAIL_MAT_VALUE
                   : (fx && (mm->rate[0] || mm->rate[1])) ? FAIL_MAT_SCROLLS
                   : (fx && !mm->mat->textureA.texPath) ? FAIL_SCROLL_NO_TEXTURE : FAIL_NONE;
    if (fail) {
        log_refusal("model_set_material: material", material, fail);
        return false;
    }
    // The material in the loaded file, then its block from it (a load starts from the file again)
    T3DMaterial *mat = mm->mat;
    if (o.blend != MODEL_BLEND_KEEP) mat->blendMode = BLENDS[o.blend];
    if (o.vertex_fx != MODEL_VFX_KEEP) mat->vertexFxFunc = VERTEX_FX[o.vertex_fx];
    color_source(mat, &mat->primColor, 1, o.prim_source, o.prim);
    color_source(mat, &mat->envColor, 2, o.env_source, o.env);
    rspq_block_t *old = mm->block;
    mm->translucent = mat->blendMode != 0;
    // A blend makes the alpha count: what it reads may now be the fog's in a
    // fogged pass (model_load())
    mm->fogless = model_combiner_reads_shade_alpha(mat->colorCombiner, alpha_used(mat));
    if (mm->fogless) need_fog_on(d);
    mat_extra(mm);
    mm->block = record_material(mat, mm->translucent, mm->fogless, mm->mip_off, material_mips(mat));
    engine_call_after_rdp(free_block, old);      // frames still queued may run it
    // The parts follow their material between model_draw() and
    // model_draw_translucent(); in their place (an opaque decal that turns
    // translucent, or the other way round, keeps it). A part that changes
    // kind makes the tables built from the model stale (ModelData.generation)
    d->vertex_fx = false;
    for (int i = 0; i < d->mat_count; i++) d->vertex_fx |= d->mat[i].mat->vertexFxFunc != T3D_VERTEX_FX_NONE;
    m->translucent_parts = 0;
    bool moved = false;
    for (int i = 0; i < d->part_count; i++) {
        ModelPart *p = &d->part[i];
        const bool translucent = p->mat != NO_MATERIAL && d->mat[p->mat].translucent;
        moved |= translucent != p->translucent;
        p->translucent = translucent;
        m->translucent_parts += p->translucent;
    }
    if (moved) d->generation++;
    return true;
}

// The outline's largest offset (Tiny3D's units); beyond it the shell detaches
#define OUTLINE_SIZE_MAX 64

void model_draw_outline(const Model *m, int part, const T3DMat4FP *matrix, color_t color, int size) {
    model_frame_sync();
    const ModelData *d = m->data;
    if (!d || !matrix) return;
    const int fail = size < 1 ? FAIL_OUTLINE_SIZE : (part < MODEL_ALL_PARTS || part >= m->parts) ? FAIL_OUTLINE_PART
                   : size > OUTLINE_SIZE_MAX ? FAIL_OUTLINE_CLAMPED : FAIL_NONE;
    if (fail) {
        log_refusal("model_draw_outline: part", part, fail);
        if (fail != FAIL_OUTLINE_CLAMPED) return;
    }
    if (!model_pass_state.open) {
        model_refuse(MODEL_WHY_NO_PASS);
        return;
    }
    const int first = part == MODEL_ALL_PARTS ? 0 : part, end = part == MODEL_ALL_PARTS ? d->part_count : part + 1;
    t3d_matrix_push(matrix);
    rdpq_mode_push();
    // The pass's mode with one flat colour; shaded only for the fog blender,
    // which reads the shade alpha (as draw_parts() sends unshaded materials)
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_set_prim_color(color);
    t3d_state_set_drawflags((enum T3DDrawFlags)(T3D_FLAG_DEPTH | T3D_FLAG_CULL_FRONT |
                                                (model_pass_state.fog ? T3D_FLAG_SHADED : 0)));
    const int16_t px = (int16_t)(size > OUTLINE_SIZE_MAX ? OUTLINE_SIZE_MAX : size);
    t3d_state_set_vertex_fx(T3D_VERTEX_FX_OUTLINE, px, px);
    uint32_t tris = 0, verts = 0;
    for (int i = first; i < end; i++) {
        const ModelPart *p = &d->part[i];
        if (p->translucent && part == MODEL_ALL_PARTS) continue;
        rspq_block_run(p->block);       // the part's loads and triangles: no material in it
        tris += p->obj->triCount;
        verts += p->vertices;
    }
    rdpq_mode_pop();
    t3d_state_set_drawflags((enum T3DDrawFlags)model_pass_state.drawflags);
    t3d_state_set_vertex_fx(T3D_VERTEX_FX_NONE, 0, 0);
    t3d_matrix_pop(1);
    model_pass_state.triangles += tris;
    model_pass_state.vertices += verts;
    model_pass_state.draws++;
}

// A table built from a model before its parts changed: model_set_material()
// moved a part between opaque and translucent, or model_hide_parts() hid parts
// (model_internal.h)
void model_table_stale(const char *who) {
#if ENGINE_DEBUG
    static bool logged;
    if (logged) return;
    logged = true;
    ENGINE_LOG("%s: built before its model's parts changed (model_set_material() made parts translucent or opaque, "
               "or model_hide_parts() hid parts): rebuild it (set materials and hide parts before building tables "
               "from a model; docs/MATERIALS.md, docs/MODELS.md section 17; logged once)\n", who);
#else
    (void)who;
#endif
}

// --- Matrices ---

// The engine's matrix and Tiny3D's are the same sixteen floats. The builder
// writes into one and the conversion reads the other, with no copy and no
// pattern fill of the local between them: this runs once per object that turns
_Static_assert(sizeof(mat4_t) == sizeof(T3DMat4), "mat4_t and T3DMat4: one layout");
MODEL_HOT void model_matrix_srt(T3DMat4FP *out, const vec3_t *scale, const vec3_t *rot, const vec3_t *pos) {
    union { mat4_t engine; T3DMat4 t3d; } m ENGINE_NOINIT;
    mat4_from_srt(&m.engine, scale, rot->x, rot->y, rot->z, pos);
    t3d_mat4_to_fixed_3x4(out, &m.t3d);
}

MODEL_HOT void model_matrix_st(T3DMat4FP *out, const vec3_t *scale, const vec3_t *pos) {
    const T3DMat4 t = {{{scale->x, 0.0f, 0.0f, 0.0f}, {0.0f, scale->y, 0.0f, 0.0f},
                        {0.0f, 0.0f, scale->z, 0.0f}, {pos->x, pos->y, pos->z, 1.0f}}};
    t3d_mat4_to_fixed_3x4(out, &t);
}

T3DMat4FP *model_matrix_alloc(void) {
    T3DMat4FP *m = malloc_uncached(sizeof(T3DMat4FP));
    if (m) t3d_mat4fp_identity(m);
    return m;
}

static void free_matrix(void *p) { free_uncached(p); }

void model_matrix_free(T3DMat4FP *matrix) {
    if (matrix) engine_call_after_rdp(free_matrix, matrix);
}
