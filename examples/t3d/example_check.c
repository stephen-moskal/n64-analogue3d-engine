// The example's rows in the debug log (debug builds; release builds compile
// this file to nothing). Every 10 s a T3D_EXAMPLE row: frame rate, frames
// shown late, the module's state and the heap, which a console or ares run
// waits for. Built with make TOUR=1 (t3d-debug-tour.z64), the example then
// checks itself unattended: a picture of the screen sent to the PC (an SC64
// only: debug/remote.h), a Reset Soak (debug/testbed.h: ten scene resets, a
// SOAK row with the heap's difference), 300 frames with the RDP validator on
// (its findings are libdragon's lines in the log), 300 frames without it, and
// T3D_EXAMPLE,END.

#include "example.h"
#include "debug/engine_debug.h"

#if ENGINE_DEBUG
#include "engine/engine.h"
#include "debug/debug_menu.h"
#include "debug/frametime.h"
#include "debug/remote.h"
#include "debug/testbed.h"
#include "model/model.h"

#define ROW_PERIOD_S 10.0f          // between two T3D_EXAMPLE rows

static float elapsed, next_row = ROW_PERIOD_S;

static void row(const char *what) {
    FrameTimeStats ft;
    frametime_get(&ft, engine_frame_budget_ms());
    ModelStats ms;
    model_stats(&ms);
    heap_stats_t hs;
    sys_get_heap_stats(&hs);
    debugf("T3D_EXAMPLE,%s,t=%.0f,fps=%.1f,late=%d,torn=%d,cpu_ms=%.2f,t3d=%d,matrices=%u,peak=%u,passes=%u,"
           "refused=%lu,model_heap=%lu,heap=%d\n", what, (double)elapsed, (double)ft.fps, ft.late, ft.torn,
           (double)ft.cpu_avg_ms, ms.running, ms.matrices, ms.matrices_peak, ms.passes,
           (unsigned long)ms.refused, (unsigned long)ms.heap_bytes, hs.used);
}

#if ENGINE_TOUR
// The steps of the unattended run, each after the one before has finished
#define STEP_FRAMES 300             // the validator's run and the settle after it (more than
                                    // the frame statistics' window, FRAMETIME_WINDOW)
enum { STEP_WAIT, STEP_SOAK, STEP_VALIDATOR, STEP_SETTLE, STEP_DONE };
static int step, step_frames;

static void tour_frame(void) {
    step_frames++;
    switch (step) {
    case STEP_WAIT:                     // after the first row: ten scene resets
        if (elapsed < ROW_PERIOD_S) return;
        remote_screenshot("t3d_example");  // the picture on screen, to the PC (an SC64 only)
        testbed_request_reset_soak();
        break;
    case STEP_SOAK:                     // testbed.c logs SOAK,...,delta=; then the validator
        if (step_frames < 2 || testbed_busy()) return;
        debug_menu_set_item(DBG_ITEM_RDP_CHECK, 1);      // started at the next frame boundary
        break;
    case STEP_VALIDATOR:
        if (step_frames < STEP_FRAMES) return;
        debug_menu_set_item(DBG_ITEM_RDP_CHECK, 0);
        row("validator");
        break;
    case STEP_SETTLE:                   // the frame statistics without the validator's tearing (D18)
        if (step_frames < STEP_FRAMES) return;
        row("end");
        debugf("T3D_EXAMPLE,END\n");
        break;
    default:
        return;
    }
    step++;
    step_frames = 0;
}
#endif

void example_check_frame(float dt) {
    elapsed += dt;
    if (elapsed >= next_row) {
        next_row += ROW_PERIOD_S;
        row("row");
    }
#if ENGINE_TOUR
    tour_frame();
#endif
}

#else
void example_check_frame(float dt) { (void)dt; }
#endif
