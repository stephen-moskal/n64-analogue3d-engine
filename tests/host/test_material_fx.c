#include "test.h"
#include "render/material_fx.h"
#include "render/mesh_load.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Material effects (Phase 3 S11b, src/render/material_fx.h): the clock and
// the scroll arithmetic at 60 and 30 FPS, uneven frames and across the wrap;
// the tiles; the records the builder places in the geometry block and the
// handles the drawn materials carry; the MSH1 effects section.

static float f32(uint32_t bits) {
    float f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}

// --- The clock ---

static void test_fx_time_units(void) {
    const float sixtieth = 1.0f / 60.0f, thirtieth = 1.0f / 30.0f;
    CHECK(material_fx_time_units(1.0f) == MATERIAL_FX_TIME_ONE);
    CHECK(material_fx_time_units(0.5f) == MATERIAL_FX_TIME_ONE / 2);
    // The float itself, exactly: two sixtieths are one thirtieth
    CHECK(2 * material_fx_time_units(sixtieth) == material_fx_time_units(thirtieth));
    CHECK(material_fx_time_units(sixtieth) == (uint64_t)((double)sixtieth * 4294967296.0));
    CHECK(material_fx_time_units(1023.5f) == (uint64_t)(1023.5 * 4294967296.0));
    // No time: zero, negative, NaN, infinite, 1024 s and more, denormal
    CHECK(material_fx_time_units(0.0f) == 0 && material_fx_time_units(-0.0f) == 0);
    CHECK(material_fx_time_units(-sixtieth) == 0);
    CHECK(material_fx_time_units(f32(0x7FC00000u)) == 0 && material_fx_time_units(f32(0x7F800000u)) == 0);
    CHECK(material_fx_time_units(1024.0f) == 0 && material_fx_time_units(1e30f) == 0);
    CHECK(material_fx_time_units(f32(0x00000001u)) == 0);
    CHECK(material_fx_time_units(f32(0x00800000u)) == 0);      // the smallest normal: under one unit
}

// 60 FPS, 30 FPS and uneven frames reach the same clock and the same scroll
static void test_fx_time_frame_rates(void) {
    const float sixtieth = 1.0f / 60.0f, thirtieth = 1.0f / 30.0f;
    material_fx_time_reset();
    for (int i = 0; i < 600; i++) material_fx_time_advance(sixtieth);
    uint64_t at60 = material_fx_time();
    material_fx_time_reset();
    for (int i = 0; i < 300; i++) material_fx_time_advance(thirtieth);
    uint64_t at30 = material_fx_time();
    material_fx_time_reset();
    // Uneven: single frames, doubles, a hitch of four frames (7 sixtieths,
    // 75 times), then halved thirtieths: 600 sixtieths again
    for (int i = 0; i < 75; i++) {
        material_fx_time_advance(sixtieth);
        material_fx_time_advance(thirtieth);
        material_fx_time_advance(sixtieth * 4.0f);
    }
    for (int i = 0; i < 75; i++) material_fx_time_advance(thirtieth * 0.5f);   // == sixtieth
    uint64_t uneven = material_fx_time();
    CHECK(at60 == at30 && at60 == uneven);
    CHECK(at60 == 600 * material_fx_time_units(sixtieth));
    for (int rate = -320; rate <= 320; rate += 37)
        CHECK(material_fx_phase((int16_t)rate, at60, 32) == material_fx_phase((int16_t)rate, at30, 32));

    // Paused: no time passes; reset: 0 and running
    material_fx_time_pause(true);
    material_fx_time_advance(sixtieth);
    CHECK(material_fx_time() == uneven && material_fx_time_paused());
    material_fx_time_reset();
    CHECK(material_fx_time() == 0 && !material_fx_time_paused());
    material_fx_time_advance(f32(0x7FC00000u));             // NaN: no time
    CHECK(material_fx_time() == 0);
}

// --- Scrolls ---

static void test_fx_phase(void) {
    const uint64_t s = MATERIAL_FX_TIME_ONE;
    // One texel per second: four quarter texels a second, wrapping at 32 texels
    CHECK(material_fx_phase(MATERIAL_FX_RATE(1), s, 32) == 4);
    CHECK(material_fx_phase(MATERIAL_FX_RATE(1), 31 * s, 32) == 124);
    CHECK(material_fx_phase(MATERIAL_FX_RATE(1), 32 * s, 32) == 0);
    CHECK(material_fx_phase(MATERIAL_FX_RATE(1), 33 * s, 32) == 4);
    // Backwards: the other way round the period
    CHECK(material_fx_phase(MATERIAL_FX_RATE(-1), s, 32) == 124);
    CHECK(material_fx_phase(MATERIAL_FX_RATE(-1), 32 * s, 32) == 0);
    CHECK(material_fx_phase(MATERIAL_FX_RATE(-1), s / 8, 32) == 127);   // -0.5 quarter texel: floored
    // Quarter-texel steps: a sixteenth of a texel per second shows after 4 s
    CHECK(material_fx_phase(1, 3 * s, 16) == 0 && material_fx_phase(1, 4 * s, 16) == 1);
    // Exact however long the clock runs: 11 days, and near the clock's end
    CHECK(material_fx_phase(MATERIAL_FX_RATE(1), 1000000 * s, 32) == 0);
    CHECK(material_fx_phase(MATERIAL_FX_RATE(1), 1000000 * s + s / 2, 32) == 2);
    CHECK(material_fx_phase(MATERIAL_FX_RATE(3), ((uint64_t)1 << 31) * s + 5 * s, 64) == (4 * 15) % 256);
    CHECK(material_fx_phase(MATERIAL_FX_RATE_MAX, 7 * s, 256) == (uint32_t)((32767ull * 7 * 4 / 16) % 1024));
    CHECK(material_fx_phase(-MATERIAL_FX_RATE_MAX, 7 * s, 256) ==
          (uint32_t)((1024 - (32767ull * 7 * 4 + 15) / 16 % 1024) % 1024));
    // No scroll on a side that is not a power of two (it does not repeat)
    CHECK(material_fx_phase(MATERIAL_FX_RATE(5), 3 * s, 24) == 0 && material_fx_phase(5, s, 0) == 0);

    // Across the wrap, frame by frame: each step moves by the rate's share of
    // the frame modulo the period, never more (no visible jump)
    const uint64_t frame = material_fx_time_units(1.0f / 60.0f);
    const int16_t rate = MATERIAL_FX_RATE(7.5f);
    uint32_t prev = material_fx_phase(rate, 0, 32);
    uint64_t t = 0;
    bool smooth = true, wrapped = false;
    for (int i = 0; i < 60 * 10; i++) {
        t += frame;
        uint32_t p = material_fx_phase(rate, t, 32);
        uint32_t step = (p - prev) & 127;                  // modulo the period of 128 quarter texels
        smooth &= step <= 1;                              // 7.5 texels/s at 60 FPS: half a quarter texel a frame
        wrapped |= p < prev;
        prev = p;
    }
    CHECK(smooth && wrapped);
    CHECK(prev == material_fx_phase(rate, 600 * frame, 32));
}

static void test_fx_tiles(void) {
    CHECK(material_fx_log2(1) == 0 && material_fx_log2(32) == 5 && material_fx_log2(256) == 8);
    CHECK(material_fx_log2(24) == -1 && material_fx_log2(0) == -1 && material_fx_log2(-8) == -1);
    MaterialFxTile t;
    material_fx_tile(&t, 32, 16, 0, 5, 7);
    CHECK(t.mask_s == 5 && t.mask_t == 4 && t.shift_s == 0 && t.shift_t == 0);
    CHECK(t.s0 == 5 && t.t0 == 7 && t.s1 == 5 + 128 && t.t1 == 7 + 64);
    // A detail four times finer: coordinates shifted left by 2
    material_fx_tile(&t, 32, 32, -2, 0, 0);
    CHECK(t.shift_s == -2 && t.s0 == 0 && t.s1 == 128);
    // A side that is not a power of two is clamped and not scrolled
    material_fx_tile(&t, 24, 32, 0, 9, 9);
    CHECK(t.mask_s == 0 && t.s0 == 0 && t.s1 == 96 && t.mask_t == 5 && t.t0 == 9);
    // Mip level 2 of 32x32 scrolled 100 quarter texels: an 8x8 tile, shift 2, 25
    material_fx_level_tile(&t, 32, 32, 2, 100, 3);
    CHECK(t.mask_s == 3 && t.shift_s == 2 && t.s0 == 25 && t.s1 == 25 + 32 && t.t0 == 0);
    // The largest origin and extent stay inside SET_TILE_SIZE's 10.2 range
    material_fx_tile(&t, 256, 256, 0, 1023, 1023);
    CHECK(t.s1 == 1023 + 1024 && t.s1 <= 4096);
}

// --- Records in the mesh ---

static void quad(Mesh *m, int material, float y) {
    mesh_begin_group(m, material);
    int b = m->vertex_count;
    for (int k = 0; k < 4; k++) {
        mesh_add_vertex(m, (MeshVertex){
            .position = {(float)(k == 2 || k == 3), y, (float)(k == 1 || k == 2)}, .normal = {0, 1, 0},
            .uv = {32.0f * (k == 2 || k == 3), 32.0f * (k == 1 || k == 2)},
        });
    }
    mesh_add_triangle(m, b, b + 1, b + 2);
    mesh_add_triangle(m, b, b + 2, b + 3);
    mesh_end_group(m);
}

static void test_fx_mesh_records(void) {
    Mesh m;
    mesh_init(&m);
    const MaterialFx water = MATERIAL_FX_DEF(.scroll_s = MATERIAL_FX_RATE(6), .scroll_t = MATERIAL_FX_RATE(-1.5f),
                                             .detail_slot = 9, .detail_scale = 2,
                                             .detail_scroll_s = MATERIAL_FX_RATE(-3));
    int stone = mesh_add_material(&m, MATERIAL_FLAT(100, 100, 100));
    int wet = mesh_add_material_fx(&m, MATERIAL_TEX(4, .transparency = MATERIAL_TRANSPARENCY(200),
                                                    .shading = MATERIAL_SHADE_SMOOTH), &water);
    int ground = mesh_add_material_fx(&m, MATERIAL_TEX(5), &MATERIAL_FX_DEF(.flags = MATERIAL_FX_MIPMAP));
    CHECK(stone == 0 && wet == 1 && ground == 2 && m.fx_mask == 0x6);
    CHECK(mesh_material_fx(&m, 1) != NULL && mesh_material_fx(&m, 0) == NULL);   // before finalize: the build array
    quad(&m, 0, 0.0f);
    quad(&m, 1, 1.0f);
    quad(&m, 2, 2.0f);
    uint32_t gen = material_fx_generation();
    mesh_finalize(&m);
    CHECK(m.draw != NULL && m.translucent);
    CHECK(material_fx_generation() != gen);                  // records written: the bind keeps no old tiles
    gen = material_fx_generation();

    // The drawn copies name their records, which follow the materials in the block
    const Material *dm = m.draw->materials;
    const MaterialFx *recs = (const MaterialFx *)(dm + m.material_count);
    CHECK(m.fx == recs);
    CHECK(dm[0].texture_slot == -1 && !(dm[0].flags & MATERIAL_FX));
    CHECK((dm[1].flags & MATERIAL_FX) && material_fx_is_handle(dm[1].texture_slot));
    CHECK(material_fx_record(dm[1].texture_slot) == &recs[0]);
    CHECK(material_fx_record(dm[2].texture_slot) == &recs[1]);
    CHECK((const char *)(recs + 2) <= (const char *)m.vertices);   // inside the block, before the vertices
    // A record as the bind reads it: the caller's, the material's slot, shading and opacity
    const MaterialFx *r = mesh_material_fx(&m, 1);
    CHECK(r == &recs[0] && r->scroll_s == 96 && r->scroll_t == -24 && r->detail_slot == 9 && r->detail_scale == 2);
    CHECK(r->base_slot == 4 && r->shading == MATERIAL_SHADE_SMOOTH && r->transparency == 55);
    CHECK(recs[1].flags == MATERIAL_FX_MIPMAP && recs[1].detail_slot == -1 && recs[1].base_slot == 5);
    // The as-built materials keep their texture slots
    CHECK(m.materials[1].texture_slot == 4 && mesh_material_slot(&m, 1) == 4 && mesh_material_slot(&m, 2) == 5);
    CHECK(mesh_material_slot(&m, 0) == -1 && mesh_material_slot(&m, 7) == -1);

    // Effects changed after finalize, in place
    MaterialFx faster = water;
    faster.scroll_s = MATERIAL_FX_RATE(12);
    CHECK(mesh_set_material_fx(&m, 1, MATERIAL_TEX(6), &faster));
    CHECK(recs[0].scroll_s == 192 && recs[0].base_slot == 6 && recs[0].transparency == 0);
    CHECK(material_fx_generation() != gen);
    CHECK(material_fx_record(m.draw->materials[1].texture_slot) == &recs[0] && !m.translucent);
    // A plain material in its place draws plain; the record's room stays
    mesh_set_material(&m, 1, MATERIAL_TEX(6));
    CHECK(m.draw->materials[1].texture_slot == 6 && !(m.draw->materials[1].flags & MATERIAL_FX));
    CHECK(mesh_material_fx(&m, 1) == NULL);
    CHECK(mesh_set_material_fx(&m, 1, MATERIAL_TEX(4), &water));
    CHECK(mesh_material_fx(&m, 1) == &recs[0] && recs[0].scroll_s == 96);
    // A material read back and changed (the demo's LOD tints) keeps its effects,
    // and the same record written again keeps every effect material's tiles
    Material tint = m.materials[1];
    CHECK(tint.flags & MATERIAL_FX);
    tint.base_color[0] = 10;
    gen = material_fx_generation();
    mesh_set_material(&m, 1, tint);
    CHECK(mesh_material_fx(&m, 1) == &recs[0] && m.draw->materials[1].base_color[0] == 10);
    CHECK(material_fx_generation() == gen);
    CHECK(material_fx_is_handle(m.draw->materials[1].texture_slot) && recs[0].base_slot == 4);
    mesh_cleanup(&m);
    CHECK(m.fx == NULL && m.fx_mask == 0);
}

// What cannot be drawn is dropped; the rest stays
static void test_fx_mesh_sanitize(void) {
    Mesh m;
    mesh_init(&m);
    // Effects on an untextured material: none
    int a = mesh_add_material_fx(&m, MATERIAL_FLAT(1, 2, 3), &MATERIAL_FX_DEF(.scroll_s = 16));
    // Mipmaps and a detail: the detail goes; a cut-out goes with either
    int b = mesh_add_material_fx(&m, MATERIAL_TEX(2, .alpha_cutout = true),
                                 &MATERIAL_FX_DEF(.flags = MATERIAL_FX_MIPMAP, .detail_slot = 3, .detail_scale = 1));
    // A scale out of range is clamped (unknown flags assert in debug builds:
    // a record not built with MATERIAL_FX_DEF); a detail scroll without a
    // detail cleared; a rate of -32768 clamped to -MATERIAL_FX_RATE_MAX
    int c = mesh_add_material_fx(&m, MATERIAL_TEX(2), &MATERIAL_FX_DEF(.detail_slot = 3, .detail_scale = 9,
                                                                        .scroll_t = INT16_MIN));
    int d = mesh_add_material_fx(&m, MATERIAL_TEX(2), &MATERIAL_FX_DEF(.detail_scroll_s = 50, .detail_scale = 3));
    CHECK(a == 0 && !(m.materials[0].flags & MATERIAL_FX) && !(m.fx_mask & 1));
    const MaterialFx *rb = mesh_material_fx(&m, b), *rc = mesh_material_fx(&m, c), *rd = mesh_material_fx(&m, d);
    CHECK(rb && rb->detail_slot == -1 && rb->flags == MATERIAL_FX_MIPMAP && !m.materials[b].alpha_cutout);
    CHECK(rc && rc->detail_scale == MATERIAL_FX_DETAIL_SCALE_MAX && rc->flags == 0 &&
          rc->scroll_t == -MATERIAL_FX_RATE_MAX);
    CHECK(rd && rd->detail_scroll_s == 0 && rd->detail_scale == 0);
    // Without geometry nothing is drawn: no block, no effects
    mesh_finalize(&m);
    CHECK(m.draw == NULL && m.fx == NULL && m.fx_mask == 0 && !(m.materials[b].flags & MATERIAL_FX));
    mesh_cleanup(&m);
    // Cleaned up before finalize: the build array goes
    mesh_init(&m);
    mesh_add_material_fx(&m, MATERIAL_TEX(1), &MATERIAL_FX_DEF(.scroll_t = 4));
    CHECK(m.fx != NULL);
    mesh_cleanup(&m);
    CHECK(m.fx == NULL);
}

// MATERIAL_FX_RATE(): the nearest unit, halves away from zero, clamped; a
// constant expression
static void test_fx_rate_macro(void) {
    static const MaterialFx constant = MATERIAL_FX_DEF(.scroll_s = MATERIAL_FX_RATE(2.5), .scroll_t = MATERIAL_FX_RATE(-9));
    CHECK(constant.scroll_s == 40 && constant.scroll_t == -144);
    CHECK(MATERIAL_FX_RATE(6) == 96 && MATERIAL_FX_RATE(-1.5f) == -24 && MATERIAL_FX_RATE(0) == 0);
    CHECK(MATERIAL_FX_RATE(0.1) == 2 && MATERIAL_FX_RATE(-0.1) == -2 && MATERIAL_FX_RATE(0.1f) == 2);
    CHECK(MATERIAL_FX_RATE(0.03) == 0 && MATERIAL_FX_RATE(0.04) == 1);             // 0.48, 0.64 units
    CHECK(MATERIAL_FX_RATE(2.03125) == 33 && MATERIAL_FX_RATE(-2.03125) == -33);   // 32.5 units
    CHECK(MATERIAL_FX_RATE(2047.9) == 32766 && MATERIAL_FX_RATE(2047.95) == MATERIAL_FX_RATE_MAX);
    CHECK(MATERIAL_FX_RATE(3000) == MATERIAL_FX_RATE_MAX && MATERIAL_FX_RATE(-3000) == -MATERIAL_FX_RATE_MAX);
    CHECK(MATERIAL_FX_RATE(1e9) == MATERIAL_FX_RATE_MAX);                          // no int16_t wrap
    float v = 7.5f;
    CHECK(MATERIAL_FX_RATE(v) == 120);
}

// --- The MSH1 effects section ---

#define FX_FILE "build/mesh/test_mesh_fx.mesh"

static int fx_resolve(const char *name, int w, int h, void *ctx) {
    int *fail_detail = ctx;
    if (strcmp(name, "test_fx_water") == 0 && w == 16 && h == 16) return 3;
    if (strcmp(name, "test_fx_ripple") == 0 && w == 8 && h == 8) return fail_detail && *fail_detail ? -1 : 4;
    if (strcmp(name, "test_fx_ground") == 0 && w == 8 && h == 8) return 5;
    return -1;
}

static uint8_t *read_fx_file(size_t *size) {
    *size = 0;
    FILE *f = fopen(FX_FILE, "rb");
    if (!f) return NULL;
    static uint8_t buf[8192];
    size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    uint8_t *copy = malloc(n);
    if (copy) { memcpy(copy, buf, n); *size = n; }
    return copy;
}

static uint32_t crc_bits(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static void fix_crc(uint8_t *d, size_t n) {
    uint32_t c = crc_bits(d + 24, n - 24);
    d[20] = (uint8_t)(c >> 24); d[21] = (uint8_t)(c >> 16); d[22] = (uint8_t)(c >> 8); d[23] = (uint8_t)c;
}

static void test_fx_load(void) {
    Mesh m;
    MeshLoadStatus st = mesh_load(&m, FX_FILE, fx_resolve, NULL);
    CHECK(st == MESH_LOAD_OK);
    if (st != MESH_LOAD_OK) return;
    const MaterialFx *water = mesh_material_fx(&m, 1), *ground = mesh_material_fx(&m, 2), *tiled = mesh_material_fx(&m, 3);
    CHECK(mesh_material_fx(&m, 0) == NULL);
    CHECK(water && water->scroll_s == 96 && water->scroll_t == -24 && water->detail_slot == 4);
    CHECK(water && water->detail_scale == 2 && water->detail_scroll_s == -48 && water->detail_scroll_t == 33);
    CHECK(water && water->base_slot == 3 && water->transparency == 55 && water->shading == MATERIAL_SHADE_SMOOTH);
    CHECK(ground && ground->flags == MATERIAL_FX_MIPMAP && ground->detail_slot == -1 && ground->base_slot == 5);
    // The tool rounds a rate as MATERIAL_FX_RATE() does: 0.1 texels/s (1.6
    // units) to 2, -2.03125 (-32.5 units) away from zero
    CHECK(ground && ground->scroll_s == MATERIAL_FX_RATE(0.1) && ground->scroll_s == 2);
    CHECK(ground && ground->scroll_t == MATERIAL_FX_RATE(-2.03125) && ground->scroll_t == -33);
    CHECK(tiled && tiled->flags == 0 && tiled->scroll_s == 0 && tiled->detail_slot == -1 && tiled->base_slot == 3);
    CHECK(m.translucent && m.fx_mask == 0xE);
    // A flipbook on a loaded mesh (Phase 4 X1): a material the file gave an
    // effect ("repeat": true, material 3) has the record that takes it; a
    // plain one (material 0) has none, and mesh_set_material_fx() refuses it
    CHECK(mesh_material_fx(&m, 0) == NULL);
    if (tiled) {
        MaterialFx flip = *tiled;
        flip.flip_grid = MATERIAL_FX_GRID(4, 2);
        flip.flip_fps = 12;
        Material mat3 = m.materials[3];
        mat3.flags &= (uint8_t)~MATERIAL_FX;            // the builder sets it itself
        CHECK(mesh_set_material_fx(&m, 3, mat3, &flip));
        tiled = mesh_material_fx(&m, 3);
        CHECK(tiled && tiled->flip_grid == MATERIAL_FX_GRID(4, 2) && tiled->flip_fps == 12 && tiled->base_slot == 3);
    }
    mesh_cleanup(&m);

    // A detail texture that does not resolve is left out; the scroll stays
    int fail = 1;
    CHECK(mesh_load(&m, FX_FILE, fx_resolve, &fail) == MESH_LOAD_OK);
    water = mesh_material_fx(&m, 1);
    CHECK(water && water->detail_slot == -1 && water->scroll_s == 96);
    mesh_cleanup(&m);
    // No resolver: every textured material flat, no effects
    CHECK(mesh_load(&m, FX_FILE, NULL, NULL) == MESH_LOAD_OK);
    CHECK(m.fx_mask == 0 && m.fx == NULL && mesh_material_fx(&m, 1) == NULL);
    mesh_cleanup(&m);
}

// Every corruption of the effects section leaves the mesh empty
static void test_fx_load_corrupt(void) {
    size_t n;
    uint8_t *orig = read_fx_file(&n);
    CHECK(orig != NULL && n > 120);
    if (!orig) return;
    const size_t mat = 24, fx = 24 + 4 * 12;                  // four materials, three effect records
    enum { CLEAR_FLAG, RENUMBER, FX_FLAGS, FX_RESERVED, SCALE, MIP_DETAIL, STRAY_DETAIL, FLAT_FX, NAME, CASES };
    for (int c = 0; c < CASES; c++) {
        uint8_t *d = malloc(n);
        memcpy(d, orig, n);
        switch (c) {
        case CLEAR_FLAG:   d[7] &= (uint8_t)~0x02; break;                    // records without the header's flag
        case RENUMBER:     d[mat + 12 + 11] = 2; d[mat + 24 + 11] = 1; break; // not 1, 2 ... in material order
        case FX_FLAGS:     d[fx + 13] |= 0x02; break;
        case FX_RESERVED:  d[fx + 15] = 1; break;
        case SCALE:        d[fx + 12] = 6; break;                             // past MATERIAL_FX_DETAIL_SCALE_MAX
        case MIP_DETAIL:   d[fx + 13] |= 0x01; break;                         // record 0 has a detail
        case STRAY_DETAIL: d[fx + 16 + 10] = 3; break;                        // record 1: a width, no detail
        case FLAT_FX:      d[mat + 11] = 1; d[mat + 12 + 11] = 2; d[mat + 24 + 11] = 3; d[mat + 36 + 11] = 0; break;
        case NAME:         d[fx + 8] = 0x7F; break;                           // outside the string table
        }
        fix_crc(d, n);
        Mesh m;
        MeshLoadStatus st = mesh_parse(&m, d, n, fx_resolve, NULL);
        if (st != MESH_LOAD_FORMAT) printf("  effects corruption %d: %s\n", c, mesh_load_status_name(st));
        CHECK(st == MESH_LOAD_FORMAT && m.draw == NULL && m.fx == NULL && m.fx_mask == 0);
        mesh_cleanup(&m);
        free(d);
    }
    // The untouched file still loads
    Mesh m;
    CHECK(mesh_parse(&m, orig, n, fx_resolve, NULL) == MESH_LOAD_OK && m.fx_mask == 0xE);
    mesh_cleanup(&m);
    free(orig);
}

// Flipbooks (Phase 4 X1): the frame on the clock, a frame's place in TMEM,
// the grids TMEM cannot address, and the builder's rules
static void test_fx_flipbook(void) {
    const uint64_t sec = MATERIAL_FX_TIME_ONE;
    CHECK(material_fx_flip_frame(12, 8, 0) == 0);
    CHECK(material_fx_flip_frame(12, 8, sec / 12 - 1) == 0 && material_fx_flip_frame(12, 8, sec / 12 + 1) == 1);
    CHECK(material_fx_flip_frame(12, 8, sec) == 12 % 8);
    CHECK(material_fx_flip_frame(0, 8, sec) == 0 && material_fx_flip_frame(12, 1, sec) == 0);
    CHECK(material_fx_flip_frame(255, 7, ~0ull - 3 * sec) == material_fx_flip_frame(255, 7, ~0ull - 10 * sec));   // 7 s: 255 * 7 frames
    // 60 and 30 FPS: the same frame at the same moment
    uint64_t t60 = 0, t30 = 0;
    bool same = true;
    for (int f = 0; f < 600; f++) {
        t60 += 2 * material_fx_time_units(1.0f / 60.0f);
        t30 += material_fx_time_units(1.0f / 30.0f);
        same &= material_fx_flip_frame(10, 6, t60) == material_fx_flip_frame(10, 6, t30);
    }
    CHECK(same);

    CHECK(MATERIAL_FX_GRID_COLS(MATERIAL_FX_GRID(4, 2)) == 4 && MATERIAL_FX_GRID_ROWS(MATERIAL_FX_GRID(4, 2)) == 2);
    CHECK(MATERIAL_FX_GRID(16, 16) == 0xFF && MATERIAL_FX_GRID(1, 1) == 0);
    static const uint8_t constant_grid = MATERIAL_FX_GRID(3, 5);        // a constant expression for constants
    CHECK(constant_grid == ((4 << 4) | 2));
    // Run-time values: clamped to 1..16 (MATERIAL_FX_GRID(17, 1) with
    // constants does not build: the negative array size)
    volatile int cols = 17, rows = 0, ok = 6;
    CHECK(MATERIAL_FX_GRID(cols, rows) == MATERIAL_FX_GRID(16, 1));
    CHECK(MATERIAL_FX_GRID(ok, ok) == MATERIAL_FX_GRID(6, 6));
    MaterialFxFlip f;
    // 64x32 CI4 sheet of 4x2 frames of 16x16: rows of 32 bytes in TMEM
    const uint8_t g42 = MATERIAL_FX_GRID(4, 2);
    CHECK(material_fx_flip_at(&f, g42, 64, 32, 4, 32, 0) == MATERIAL_FX_FLIP_OK && f.w == 16 && f.h == 16 && f.offset == 0);
    CHECK(material_fx_flip_at(&f, g42, 64, 32, 4, 32, 1) == MATERIAL_FX_FLIP_OK && f.offset == 8);
    CHECK(material_fx_flip_at(&f, g42, 64, 32, 4, 32, 5) == MATERIAL_FX_FLIP_OK && f.offset == 16 * 32 + 8);
    CHECK(material_fx_flip_at(&f, g42, 64, 32, 4, 32, 13) == MATERIAL_FX_FLIP_OK && f.offset == 16 * 32 + 8);   // modulo 8
    // RGBA16: 4 texels make a word
    CHECK(material_fx_flip_at(&f, MATERIAL_FX_GRID(8, 1), 32, 4, 16, 64, 3) == MATERIAL_FX_FLIP_OK && f.w == 4 &&
          f.offset == 24);
    // Refused, each with its reason: not dividing, frames off a TMEM word (8
    // CI4 texels: 4 bytes), an odd frame height with two rows, an unknown depth
    CHECK(material_fx_flip_at(&f, MATERIAL_FX_GRID(3, 1), 64, 32, 4, 32, 0) == MATERIAL_FX_FLIP_DIVIDE && f.w == 0);
    CHECK(material_fx_flip_at(&f, MATERIAL_FX_GRID(8, 1), 64, 32, 4, 32, 0) == MATERIAL_FX_FLIP_WORD);
    CHECK(material_fx_flip_at(&f, MATERIAL_FX_GRID(2, 2), 32, 30, 8, 32, 0) == MATERIAL_FX_FLIP_ODD_ROWS);
    CHECK(material_fx_flip_at(&f, MATERIAL_FX_GRID(2, 1), 32, 15, 8, 32, 1) == MATERIAL_FX_FLIP_OK && f.offset == 16);   // one row: any height
    CHECK(material_fx_flip_at(&f, MATERIAL_FX_GRID(2, 1), 32, 32, 32, 128, 0) == MATERIAL_FX_FLIP_DEPTH);
    // One column starts at the texture's own address: any width (a 12-texel
    // CI4 sheet is 6 bytes a row in RDRAM), as one row takes any height
    CHECK(material_fx_flip_at(&f, MATERIAL_FX_GRID(1, 4), 12, 48, 4, 8, 3) == MATERIAL_FX_FLIP_OK && f.w == 12 &&
          f.offset == 36 * 8);
    CHECK(material_fx_flip_at(&f, MATERIAL_FX_GRID(1, 1), 12, 7, 4, 8, 0) == MATERIAL_FX_FLIP_OK && f.offset == 0);

    // The builder: a flipbook drops mipmaps; no fps, no grid
    Mesh m;
    mesh_init(&m);
    int a = mesh_add_material_fx(&m, MATERIAL_TEX(2), &MATERIAL_FX_DEF(.flags = MATERIAL_FX_MIPMAP,
                                                                        .flip_grid = MATERIAL_FX_GRID(4, 2), .flip_fps = 12));
    int b = mesh_add_material_fx(&m, MATERIAL_TEX(2), &MATERIAL_FX_DEF(.flip_grid = MATERIAL_FX_GRID(4, 2)));
    const MaterialFx *ra = mesh_material_fx(&m, a), *rb = mesh_material_fx(&m, b);
    CHECK(ra && ra->flags == 0 && ra->flip_fps == 12 && ra->flip_grid == MATERIAL_FX_GRID(4, 2));
    CHECK(rb && rb->flip_grid == 0 && rb->flip_fps == 0);
    mesh_cleanup(&m);
}

void run_material_fx_tests(void) {
    RUN_TEST(test_fx_flipbook);
    RUN_TEST(test_fx_time_units);
    RUN_TEST(test_fx_time_frame_rates);
    RUN_TEST(test_fx_phase);
    RUN_TEST(test_fx_tiles);
    RUN_TEST(test_fx_rate_macro);
    RUN_TEST(test_fx_mesh_records);
    RUN_TEST(test_fx_mesh_sanitize);
    RUN_TEST(test_fx_load);
    RUN_TEST(test_fx_load_corrupt);
}
