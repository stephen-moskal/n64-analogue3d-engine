#include "debug_menu.h"
#include "engine_debug.h"
#include "../input/action.h"
#include "rdp_debug.h"
#include "testbed.h"

// The Debug tab's engine items, applied once per frame with the menu closed.
// Where each item sits, the Scene item and the game's items:
// debug_menu_items.c.

#define DUMP_SETTLE_FRAMES 120   // ~2 s: under 2 % of the menu frames left in the averages

static OverlayPage overlay_page     = OVERLAY_OFF;
static bool        profiler_enabled = ENGINE_DEBUG;   // compiled out of release builds
static bool        rdp_check_active = false;   // validator state actually applied
static bool        dump_requested   = false;
static int         dump_countdown   = 0;      // closed-menu frames until the dump fires
static bool        reset_requested  = false;

// A self-resetting "--- / Do it!" item: true once when it was set
static bool one_shot(DebugMenuItem item) {
    if (debug_menu_item_value(item) != 1) return false;
    debug_menu_set_item(item, 0);
    return true;
}

void debug_menu_update(void) {
    Menu *menu = debug_menu_menu();
    if (!menu || menu->is_open) return;   // apply only after the menu closes

    // Shortcuts: the debug context's actions (a context above that uses the
    // button, or a menu or dialog, takes it first)
    if (action_pressed(0, ACTION_DEBUG_OVERLAY)) {
        int next = (debug_menu_item_value(DBG_ITEM_OVERLAY) + 1) % OVERLAY_PAGE_COUNT;
        debug_menu_set_item(DBG_ITEM_OVERLAY, next);
    }
    if (action_pressed(0, ACTION_DEBUG_DUMP)) {
        debug_menu_set_item(DBG_ITEM_DUMP_CSV, 1);
    }

    // Overlay page
    OverlayPage page = (OverlayPage)debug_menu_item_value(DBG_ITEM_OVERLAY);
    if (page != overlay_page) {
        overlay_page = page;
        ENGINE_LOG("[debug] overlay page: %s\n", debug_overlay_page_name(page));
    }

#if ENGINE_DEBUG
    // Profiler collection
    bool prof = (debug_menu_item_value(DBG_ITEM_PROFILER) == 0);
    if (prof != profiler_enabled) {
        profiler_enabled = prof;
        ENGINE_LOG("[debug] profiler %s\n", prof ? "on" : "off");
    }

    // RDP validator: off at boot. Its CPU cost can push frames past 16.7 ms,
    // which shows as flicker on the Analogue 3D (roadmap defect D18).
    bool rdp = (debug_menu_item_value(DBG_ITEM_RDP_CHECK) == 1);
    if (rdp != rdp_check_active) {
        // Toggle only at a clean frame boundary: drain the RSP/RDP first.
        // Stopping while the RSP is paused for a trace fetch can leave it
        // halted (RSP crash in the mixer's rspq_highpri_sync). The validator
        // still starts with the rest of the RDP's current command buffer,
        // seen without its SET_COLOR_IMAGE / scissor / Z image: one frame of
        // errors, then clean frames (DEBUGGING.md).
        rspq_wait();
        if (rdp) rdpq_debug_start();
        else     rdpq_debug_stop();
        rdp_check_active = rdp;
        ENGINE_LOG("[debug] RDP validator %s\n", rdp ? "started" : "stopped");
    }
#endif

    // Self-resetting one-shot items
    // CSV dump: wait until the profiler's ~32-frame averages have settled
    // without the menu (it was just open to pick the item), so the rows show
    // the scene, not the menu. The countdown pauses while the menu is open.
    if (one_shot(DBG_ITEM_DUMP_CSV)) {
        dump_countdown = DUMP_SETTLE_FRAMES;
        ENGINE_LOG("[debug] CSV dump in %d frames\n", DUMP_SETTLE_FRAMES);
    }
    if (dump_countdown > 0 && --dump_countdown == 0) {
        dump_requested = true;
        ENGINE_LOG("[debug] CSV dump requested\n");
    }

    // The Scene item (a request for the game) and the game's items
    debug_menu_poll_items();

    if (one_shot(DBG_ITEM_RDP_LOG)) {
        rdp_debug_request_capture();
        ENGINE_LOG("[debug] one-frame RDP capture requested\n");
    }
    if (one_shot(DBG_ITEM_RESET_SOAK)) {
        testbed_request_reset_soak();
        ENGINE_LOG("[debug] reset soak requested\n");
    }
    if (one_shot(DBG_ITEM_MENU_SWEEP)) {
        testbed_request_menu_sweep();
        ENGINE_LOG("[debug] menu sweep requested\n");
    }
    if (one_shot(DBG_ITEM_CRASH_TEST)) {
        rdp_debug_crash_test();
    }
    if (one_shot(DBG_ITEM_RESET_PEAKS)) {
        reset_requested = true;
        ENGINE_LOG("[debug] reset peaks requested\n");
    }
}

OverlayPage debug_overlay_page(void) { return overlay_page; }

bool debug_profiler_enabled(void)  { return profiler_enabled; }
bool debug_rdp_check_enabled(void) { return rdp_check_active; }

bool debug_consume_dump_request(void) {
    bool r = dump_requested;
    dump_requested = false;
    return r;
}

bool debug_consume_reset_peaks_request(void) {
    bool r = reset_requested;
    reset_requested = false;
    return r;
}
