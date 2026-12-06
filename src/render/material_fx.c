#include "material_fx.h"
#include <assert.h>

// Material effects, the pure half (material_fx.h). Host-tested.

// Rates are 1/16 texel per second
#define MATERIAL_FX_RATE_SHIFT 4
_Static_assert(MATERIAL_FX_RATE_ONE == 1 << MATERIAL_FX_RATE_SHIFT, "rates are 2^MATERIAL_FX_RATE_SHIFT per texel");

static uint64_t fx_time;
static bool     fx_paused;
static uint32_t fx_generation;

uint32_t material_fx_generation(void) { return fx_generation; }
void material_fx_records_changed(void) { fx_generation++; }

uint64_t material_fx_time(void) { return fx_time; }
void material_fx_time_reset(void) { fx_time = 0; fx_paused = false; }
void material_fx_time_pause(bool paused) { fx_paused = paused; }
bool material_fx_time_paused(void) { return fx_paused; }
void material_fx_time_set(uint64_t t) { fx_time = t; }

// The bits of 1024.0f: a step of 2^42 units or more is no step
#define TIME_STEP_MAX_BITS 0x44800000u

uint64_t material_fx_time_units(float dt) {
    union { float f; uint32_t u; } x = {dt};
    // Positive floats order as their bits; zero, negatives, NaN and infinity
    // fall outside (0, 1024)
    if (x.u - 1u >= TIME_STEP_MAX_BITS - 1u) return 0;
    int shift = (int)(x.u >> 23) - 150 + MATERIAL_FX_TIME_SHIFT;   // exponent - 127 - 23, times 2^32
    uint64_t m = (x.u & 0x7FFFFFu) | 0x800000u;
    if (shift >= 0) return m << shift;
    return shift > -24 ? m >> -shift : 0;
}

void material_fx_time_advance(float dt) {
    if (!fx_paused) fx_time += material_fx_time_units(dt);
}

int material_fx_log2(int n) {
    if (n <= 0 || (n & (n - 1))) return -1;
    int k = 0;
    while ((1 << k) < n) k++;
    return k;
}

// rate x time in units of 2^-(TIME_SHIFT + RATE_SHIFT) texel, kept modulo
// 2^64: unsigned multiplication wraps, and the low bits of a product do not
// depend on the bits that wrapped, so the result modulo the texture's period
// (a power of two well below 2^64 of those units) is exact at any time. A
// negative rate is its two's complement: the shift then floors, as it does
// for a positive one.
uint32_t material_fx_phase(int16_t rate, uint64_t time, int size) {
    int log2 = material_fx_log2(size);
    if (log2 < 0) return 0;
    uint64_t p = (uint64_t)(int64_t)rate * time;
    return (uint32_t)(p >> (MATERIAL_FX_TIME_SHIFT + MATERIAL_FX_RATE_SHIFT - 2)) & ((4u << log2) - 1u);
}

void material_fx_tile(MaterialFxTile *out, int w, int h, int shift, uint32_t phase_s, uint32_t phase_t) {
    int ms = material_fx_log2(w), mt = material_fx_log2(h);
    if (ms <= 0) phase_s = 0;
    if (mt <= 0) phase_t = 0;
    *out = (MaterialFxTile){
        .mask_s = (uint8_t)(ms > 0 ? ms : 0), .mask_t = (uint8_t)(mt > 0 ? mt : 0),
        .shift_s = (int8_t)shift, .shift_t = (int8_t)shift,
        .s0 = (uint16_t)phase_s, .t0 = (uint16_t)phase_t,
        .s1 = (uint16_t)(phase_s + 4u * (uint32_t)w), .t1 = (uint16_t)(phase_t + 4u * (uint32_t)h),
    };
}

void material_fx_level_tile(MaterialFxTile *out, int w, int h, int k, uint32_t phase_s, uint32_t phase_t) {
    int lw = w >> k, lh = h >> k;
    material_fx_tile(out, lw > 0 ? lw : 1, lh > 0 ? lh : 1, k, phase_s >> k, phase_t >> k);
}

// fps x time from whole seconds and the fraction apart (no product past
// 2^40), floored, modulo the frames
int material_fx_flip_frame(int fps, int frames, uint64_t time) {
    if (fps <= 0 || frames < 2) return 0;
    const uint64_t secs = time >> MATERIAL_FX_TIME_SHIFT;
    const uint64_t frac = time & ((1ull << MATERIAL_FX_TIME_SHIFT) - 1);
    const uint64_t n = (uint64_t)fps * secs + (((uint64_t)fps * frac) >> MATERIAL_FX_TIME_SHIFT);
    return (int)(n % (uint64_t)frames);
}

MaterialFxFlipStatus material_fx_flip_at(MaterialFxFlip *out, uint8_t grid, int w, int h, int bits, int pitch,
                                         int frame) {
    const int cols = MATERIAL_FX_GRID_COLS(grid), rows = MATERIAL_FX_GRID_ROWS(grid);
    *out = (MaterialFxFlip){0, 0, 0};
    if (!(bits == 4 || bits == 8 || bits == 16)) return MATERIAL_FX_FLIP_DEPTH;
    if (w <= 0 || h <= 0 || w % cols || h % rows) return MATERIAL_FX_FLIP_DIVIDE;
    const int fw = w / cols, fh = h / rows;
    if (cols > 1 && (fw * bits) % 64) return MATERIAL_FX_FLIP_WORD;     // one column always starts at 0
    if (rows > 1 && (fh & 1)) return MATERIAL_FX_FLIP_ODD_ROWS;
    frame %= cols * rows;
    if (frame < 0) frame += cols * rows;
    const int offset = (frame / cols) * fh * pitch + (frame % cols) * fw * bits / 8;
    *out = (MaterialFxFlip){ (uint16_t)fw, (uint16_t)fh, (uint16_t)offset };
    return MATERIAL_FX_FLIP_OK;
}

#if !defined(N64)
// The host tests' handles: a table of records, the handle an index past
// MATERIAL_FX_HANDLE_MIN (pointers are 8 bytes there)
#define HOST_HANDLES 1024
static const MaterialFx *host_records[HOST_HANDLES];
static int host_count;

int material_fx_handle(const MaterialFx *fx) {
    for (int i = 0; i < host_count; i++)
        if (host_records[i] == fx) return MATERIAL_FX_HANDLE_MIN + i;
    assert(host_count < HOST_HANDLES);
    host_records[host_count] = fx;
    return MATERIAL_FX_HANDLE_MIN + host_count++;
}

const MaterialFx *material_fx_record(int handle) {
    int i = handle - MATERIAL_FX_HANDLE_MIN;
    return i >= 0 && i < host_count ? host_records[i] : NULL;
}
#endif
