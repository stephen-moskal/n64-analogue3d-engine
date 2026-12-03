#include "ui_blit.h"

int ui_blit_strip_rows(int width) {
    if (width <= 0) return 0;
    int pitch = (width * 2 + 7) & ~7;                // RGBA16 bytes per TMEM row
    return UI_BLIT_TMEM_BYTES / pitch;
}

int ui_blit_plan(int width, int t0, int rows, UiBlitPart out[2]) {
    if (rows <= 0 || width <= 0) return 0;
    int strip = ui_blit_strip_rows(width);
    // Strips of fewer than three rows (layers over 682 texels wide) have
    // nothing to move a row to
    if (strip >= 3 && rows > 1 && rows % strip == 1) {
        out[0] = (UiBlitPart){ t0, rows - 2 };
        out[1] = (UiBlitPart){ t0 + rows - 2, 2 };
        return 2;
    }
    out[0] = (UiBlitPart){ t0, rows };
    return 1;
}
