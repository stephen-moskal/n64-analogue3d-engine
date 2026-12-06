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

#define NO_MATERIAL 0xFF        // a part without a material (ModelPart.mat)
_Static_assert(MODEL_MAX_MATERIALS < NO_MATERIAL, "a material index is a byte below NO_MATERIAL");

typedef struct {
    rspq_block_t *block;        // the material's whole state (and Z writes off for a translucent one)
    T3DMaterial  *mat;          // in the file
    int16_t       rate[2];      // scroll along S, T: MATERIAL_FX_RATE units (0: still)
    uint16_t      period[2];    // Texture 0's repeat along S, T in 1/32 texels (model_scroll_period)
    bool          translucent;
    bool          unshaded;     // its triangles carry no shade (the importer: a combiner without SHADE)
} ModelMat;

typedef struct {
    rspq_block_t *block;        // the part's vertex loads and triangles; also its object's userBlock,
                                // which t3d_model_free() frees
    T3DObject    *obj;          // in the file: name, box, triangle count
    uint16_t      vertices;     // what its loads transform
    uint8_t       mat;          // index into ModelData.mat, NO_MATERIAL: none
    bool          translucent;
} ModelPart;

struct ModelData {
    T3DModel  *t3d;
    ModelPart *part;            // part_count entries, after mat[] in the same allocation
    uint16_t   part_count, mat_count;
    bool       vertex_fx;       // a material sets a vertex effect of its own (Fast64's texture generation)
    ModelMat   mat[];
};

// Why a load or a scroll was refused: named in debug builds' log only (a
// release build keeps no string of it)
enum {
    FAIL_NONE, FAIL_NO_FILE, FAIL_VERSION, FAIL_NOT_T3DM, FAIL_TEXTURE, FAIL_SKELETON, FAIL_MATERIALS, FAIL_HEAP,
    FAIL_SCROLL_INDEX, FAIL_SCROLL_NO_TEXTURE, FAIL_SCROLL_VERTEX_FX, FAIL_SCROLL_CLAMPED, FAIL_COUNT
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

// A material's block with its whole state: Tiny3D's draw state made to
// differ from the material in every value it compares, so that each is set.
// Its vertex effect too, "none" included: the material before it in a draw
// may have had one (Fast64's texture generation), and a scroll is set after
// the block. Its fog is left to the pass (the bridge decides; a material's
// Fast64 fog switch is not used)
static rspq_block_t *record_material(T3DMaterial *mat, bool translucent) {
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
    rspq_block_begin();
    t3d_model_draw_material(mat, &st);
    // The importer's material leaves Z writes to the frame's mode (its mode
    // mask has no Z-update bit, TINY3D_FINDINGS R3): a translucent one turns
    // them off here, and the draw's mode pop turns them back on
    if (translucent) rdpq_mode_zbuf(true, false);
    return rspq_block_end();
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

    // The materials, then the parts, each recorded into a block of its own
    uint32_t hashes[2 * MODEL_MAX_MATERIALS];
    int textures = 0;
    T3DModelIter it = t3d_model_iter_create(t, T3D_CHUNK_TYPE_MATERIAL);
    while (t3d_model_iter_next(&it)) {
        T3DMaterial *mat = it.material;
        ModelMat *mm = &d->mat[d->mat_count++];
        mm->mat = mat;
        mm->translucent = mat->blendMode != 0;
        mm->unshaded = !(mat->renderFlags & T3D_FLAG_SHADED);
        mm->block = record_material(mat, mm->translucent);
        if (mat->vertexFxFunc != T3D_VERTEX_FX_NONE) d->vertex_fx = true;
        const uint32_t h[2] = {mat->textureA.texPath ? mat->textureA.textureHash : 0,
                               mat->textureB.texPath ? mat->textureB.textureHash : 0};
        for (int k = 0; k < 2; k++) {
            bool seen = h[k] == 0;
            for (int j = 0; j < textures && !seen; j++) seen = hashes[j] == h[k];
            if (!seen) hashes[textures++] = h[k];
        }
    }
    uint32_t tris = 0, verts = 0;
    it = t3d_model_iter_create(t, T3D_CHUNK_TYPE_OBJECT);
    while (t3d_model_iter_next(&it)) {
        T3DObject *obj = it.object;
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
// materials changed through rdpq's mode calls), Tiny3D's draw flags and its
// vertex effect (a scroll's or a material's)
MODEL_HOT_LOOP static void draw_parts(const Model *m, const T3DMat4FP *matrix, int which, int first, int end, const uint16_t *list) {
    model_frame_sync();
    if (!m->data || !matrix) return;
    if (!model_pass_state.open) {
        model_refuse(MODEL_WHY_NO_PASS);
        return;
    }
    const ModelData *d = m->data;
    t3d_matrix_push(matrix);
    rdpq_mode_push();
    int last = -1;
    bool offset = false;
    uint32_t tris = 0, verts = 0;
    for (int i = first; i < end; i++) {
        const int index = list ? list[i] : i;
        if (index >= d->part_count) continue;
        const ModelPart *p = &d->part[index];
        if (which != DRAW_ONE && p->translucent != (which == DRAW_TRANSLUCENT)) continue;
        if (p->mat != last && p->mat != NO_MATERIAL) {
            const ModelMat *mm = &d->mat[p->mat];
            rspq_block_run(mm->block);
            // In a fogged pass the blender reads the shade alpha, which a
            // triangle without shade does not have (the RDP's result is
            // undefined, libdragon's validator calls it an error): such a
            // material's triangles are sent shaded there, as the CPU path
            // switches to its shade formats when fog is on
            if (mm->unshaded && model_pass_state.fog)
                t3d_state_set_drawflags((enum T3DDrawFlags)(mm->mat->renderFlags | T3D_FLAG_SHADED));
            if (mm->rate[0] || mm->rate[1]) {
                // Before the part's vertex loads, which add it
                const uint64_t now = material_fx_time();
                t3d_state_set_vertex_fx(T3D_VERTEX_FX_UV_OFFSET,
                                        (int16_t)model_scroll_offset(mm->rate[0], now, mm->period[0]),
                                        (int16_t)model_scroll_offset(mm->rate[1], now, mm->period[1]));
                offset = true;
            }
            last = p->mat;
        }
        rspq_block_run(p->block);
        tris += p->obj->triCount;
        verts += p->vertices;
    }
    rdpq_mode_pop();
    t3d_state_set_drawflags((enum T3DDrawFlags)model_pass_state.drawflags);
    if (offset || d->vertex_fx) t3d_state_set_vertex_fx(T3D_VERTEX_FX_NONE, 0, 0);
    t3d_matrix_pop(1);
    model_pass_state.triangles += tris;
    model_pass_state.vertices += verts;
    model_pass_state.draws++;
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
    return true;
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
