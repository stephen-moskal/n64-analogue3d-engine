#include <stdbool.h>
#include "test.h"
#include "ui/ui_blit.h"

// The split of a UiLayer blit (src/ui/ui_blit.c, D42). Each part is modelled
// as libdragon draws it: rdpq_tex_blit() loads strips of strip_rows rows
// (ltd_texloader, no filtering), each drawn with a copy-mode rectangle whose
// bottom row rdpq makes inclusive (rdpq_rect.c: y1 - 1). For every strip the
// test checks the rows the RDP reads and the rows libdragon's validator
// computes (rdpq_debug.c, TEX_RECT: h = y1 - y0 without copy mode's +1,
// last texel t0 + h - 1) against the strip's tile.

typedef struct {
    int strips;           // rectangles drawn
    int one_row;          // strips of a single row
    int rdp_bad;          // strips whose texel rows leave the tile
    int validator_bad;    // strips the validator reports
    int covered;          // rows drawn, in order without gaps
    int gap;              // a part did not start where the previous ended
} BlitModel;

static void model_part(int width, int t0, int rows, int *next_row, BlitModel *m) {
    int strip = ui_blit_strip_rows(width);
    if (t0 != *next_row) m->gap++;
    for (int t = t0; t < t0 + rows; ) {
        int tn = t + strip < t0 + rows ? t + strip : t0 + rows;
        int n = tn - t;
        // The strip's tile: rows t..tn-1 (SET_TILE_SIZE t0, t1 - 1)
        int tile_t0 = t, tile_t1 = tn - 1;
        // Copy mode: rectangle rows y..y+n-1 inclusive, one texel row per pixel row
        int y1_raw = n - 1;                       // relative to y0, after rdpq's fixup
        int rdp_last = t + y1_raw;
        m->rdp_bad += t < tile_t0 || rdp_last > tile_t1;
        int val_last = t + (y1_raw - 1);           // the validator's h - 1
        m->validator_bad += val_last < tile_t0 || val_last > tile_t1;
        m->one_row += n == 1;
        m->strips++;
        m->covered += n;
        t = tn;
    }
    *next_row = t0 + rows;
}

static BlitModel model_blit(int width, int t0, int rows, bool planned) {
    BlitModel m = {0};
    int next = t0;
    if (!planned) {
        model_part(width, t0, rows, &next, &m);
        return m;
    }
    UiBlitPart part[2];
    int n = ui_blit_plan(width, t0, rows, part);
    for (int i = 0; i < n; i++) model_part(width, part[i].t0, part[i].rows, &next, &m);
    m.gap += next != t0 + rows;
    return m;
}

// libdragon's strip height: TMEM bytes over the 8-byte padded row
static void test_strip_rows(void) {
    CHECK(ui_blit_strip_rows(320) == 6);       // a full-screen layer: 640-byte rows
    CHECK(ui_blit_strip_rows(272) == 7);       // the text box's body (Debug style)
    CHECK(ui_blit_strip_rows(145) == 13);      // 290 bytes, padded to 296
    CHECK(ui_blit_strip_rows(156) == 13);      // 312 bytes
    CHECK(ui_blit_strip_rows(157) == 12);      // 314, padded to 320
    CHECK(ui_blit_strip_rows(4) == 512);       // one 8-byte TMEM line per row
    CHECK(ui_blit_strip_rows(1) == 512);       // padded to 8 bytes
    CHECK(ui_blit_strip_rows(0) == 0);
}

// D42 as Bench = UI step 50 met it: a 14-row line revealed 145-156 pixels
// wide loads 13 + 1 rows, and the validator reports the one-row strip
static void test_reveal_case(void) {
    for (int w = 145; w <= 156; w++) {
        BlitModel before = model_blit(w, 0, 14, false);
        CHECK(before.strips == 2 && before.one_row == 1);
        CHECK(before.validator_bad == 1 && before.rdp_bad == 0);   // the RDP reads the right row

        BlitModel after = model_blit(w, 0, 14, true);
        CHECK(after.strips == 2 && after.one_row == 0);
        CHECK(after.validator_bad == 0 && after.rdp_bad == 0);
        CHECK(after.covered == 14 && after.gap == 0);
    }
    UiBlitPart part[2];
    CHECK(ui_blit_plan(150, 0, 14, part) == 2);
    CHECK(part[0].t0 == 0 && part[0].rows == 12 && part[1].t0 == 12 && part[1].rows == 2);
    CHECK(ui_blit_plan(150, 0, 13, part) == 1 && part[0].rows == 13);
}

// Every width a layer can have on a 320x240 screen, every height and a
// spread of first rows: each row drawn once in order, no strip of one row
// unless the whole blit is one row, nothing the validator reports beyond
// that, and never more strips (TMEM loads) than libdragon's own split
static void test_sweep(void) {
    int bad_cover = 0, bad_one = 0, bad_val = 0, bad_rdp = 0, more_strips = 0, unsplit_reports = 0;
    static const int starts[] = {0, 1, 7, 13, 100};
    for (int w = 1; w <= 320; w++)
        for (int rows = 1; rows <= 240; rows++)
            for (unsigned s = 0; s < sizeof(starts) / sizeof(starts[0]); s++) {
                BlitModel before = model_blit(w, starts[s], rows, false);
                BlitModel m = model_blit(w, starts[s], rows, true);
                bad_cover += m.covered != rows || m.gap != 0;
                bad_one += rows > 1 && m.one_row != 0;
                bad_val += rows > 1 && m.validator_bad != 0;
                bad_rdp += m.rdp_bad != 0;
                more_strips += m.strips > before.strips;
                unsplit_reports += before.validator_bad;
            }
    CHECK(bad_cover == 0);
    CHECK(bad_one == 0);
    CHECK(bad_val == 0);
    CHECK(bad_rdp == 0);
    CHECK(more_strips == 0);
    CHECK(unsplit_reports > 0);                // the case exists without the split
}

// A blit of one row cannot be split (no caller makes one); empty blits draw nothing
static void test_edges(void) {
    UiBlitPart part[2];
    CHECK(ui_blit_plan(100, 5, 1, part) == 1 && part[0].t0 == 5 && part[0].rows == 1);
    CHECK(model_blit(100, 5, 1, true).validator_bad == 1);
    CHECK(ui_blit_plan(100, 0, 0, part) == 0);
    CHECK(ui_blit_plan(0, 0, 10, part) == 0);
    CHECK(ui_blit_plan(100, 0, -3, part) == 0);
    // Wider than 682 texels a strip is two rows: nothing to move a row to
    CHECK(ui_blit_strip_rows(700) == 2);
    CHECK(ui_blit_plan(700, 0, 5, part) == 1);
}

void run_ui_blit_tests(void) {
    RUN_TEST(test_strip_rows);
    RUN_TEST(test_reveal_case);
    RUN_TEST(test_sweep);
    RUN_TEST(test_edges);
}
