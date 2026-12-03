#ifndef UI_BLIT_H
#define UI_BLIT_H

/*
 * How a UiLayer blit is split into rdpq_tex_blit() calls (pure, host-tested:
 * tests/host/test_ui_blit.c; docs/UI.md, "Blits and the RDP validator").
 *
 * rdpq_tex_blit() loads a surface taller than TMEM in strips of
 * 4096 / pitch rows (libdragon rdpq_tex.c, ltd_texloader: the pitch is the
 * RGBA16 row rounded up to 8 bytes), the last strip shorter, and draws each
 * strip with one copy-mode texture rectangle. A strip of one row is drawn
 * right by the RDP (copy mode's bounds are inclusive both ways), but
 * libdragon's validator widens only the width for that and counts the
 * height one row short, so it reports the rectangle as reading texel row
 * t0 - 1, outside the strip's tile (D42: the text box's reveal of a 14-row
 * line 145-156 pixels wide, strips of 13 + 1 rows). The same holds for the
 * sky band's pieces (docs/SKY.md).
 *
 * A blit whose last strip would be one row is made as two: all but its last
 * two rows, then those two. The strips are as many as before (the first
 * part's last strip has strip_rows - 1 rows, the second part is one strip),
 * so the RDP loads the same texels; the CPU sends one more texture image and
 * tile setting. A blit of one row in all cannot be split: no caller makes
 * one, and it would still be reported (validator noise only).
 */

#define UI_BLIT_TMEM_BYTES 4096         // an RGBA16 strip may fill all of TMEM

typedef struct {
    int t0;                             // first row of the layer
    int rows;
} UiBlitPart;

// Rows per strip of an RGBA16 blit `width` texels wide, as libdragon's
// loader computes them (tex_loader_calc_max_height)
int ui_blit_strip_rows(int width);

// The parts of a blit of `rows` rows from row `t0`, `width` texels wide:
// one, or two when the last strip would be a single row. Returns the count
// (0 for an empty blit).
int ui_blit_plan(int width, int t0, int rows, UiBlitPart out[2]);

#endif
