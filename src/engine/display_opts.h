#ifndef DISPLAY_OPTS_H
#define DISPLAY_OPTS_H

/*
 * Display options (Phase 3 S11a, docs/DISPLAY.md): the video interface's
 * output filter and gamma, chosen at run time. The resolution, depth and
 * buffer count stay what engine_init() sets (engine_config.h).
 *
 * This file is the pure part (host-tested): what each choice asks of
 * libdragon, the VI_CTRL bits that produces at 16 bpp, and the tracker that
 * follows a change until the VI has it. engine.c makes the libdragon calls
 * (display_change, vi_read) behind engine_set_vi_filter() / engine_set_gamma()
 * (engine.h). A change goes through display_change(), libdragon's supported
 * way: its vblank handler applies the whole preset with the first frame drawn
 * after the call and keeps the 320-pixel workaround of the unfiltered mode
 * (X_SCALE 0x201) at every vblank; bits set by hand with vi_set_*() would lose
 * that workaround and be overwritten by its next change.
 */

#include <stdbool.h>
#include <stdint.h>

// The filters libdragon offers at 320x240, 16 bpp: its presets, less
// FILTERS_DEDITHER, which asserts at widths up to 320 (display.c). The AA
// ones resample bilinearly too.
typedef enum {
    DISPLAY_FILTER_OFF,          // no resampling: each pixel shown twice, sharp (FILTERS_DISABLED)
    DISPLAY_FILTER_BILINEAR,     // bilinear resampling to the 640-dot line (FILTERS_RESAMPLE)
    DISPLAY_FILTER_AA,           // + the anti-alias pass and the divot filter (FILTERS_RESAMPLE_ANTIALIAS)
    DISPLAY_FILTER_AA_DEDITHER,  // + de-dither (FILTERS_RESAMPLE_ANTIALIAS_DEDITHER)
    DISPLAY_FILTER_COUNT
} DisplayFilter;

// The VI's gamma correction, without or with its dither. Not libdragon's
// gamma_t names: at this pin GAMMA_CORRECT sets only the dither bit, so On is
// passed as the bit itself (display_gamma_bits; docs/DISPLAY.md)
typedef enum {
    DISPLAY_GAMMA_OFF,           // GAMMA_NONE
    DISPLAY_GAMMA_ON,            // VI_CTRL bit 3 alone
    DISPLAY_GAMMA_DITHER,        // GAMMA_CORRECT_DITHER: bits 3 and 2
    DISPLAY_GAMMA_COUNT
} DisplayGamma;

// What display_init() sets in engine_init(), and every benchmark before S11a
// ran in
#define DISPLAY_FILTER_DEFAULT  DISPLAY_FILTER_BILINEAR
#define DISPLAY_GAMMA_DEFAULT   DISPLAY_GAMMA_OFF

// libdragon's filter_options_t (display.h) and VI_CTRL bits (vi.h), mirrored
// so this file builds without libdragon; engine.c checks them against it.
// The two gamma bits are the hardware's (libultra's VI_CTRL_GAMMA_ON 0x8,
// VI_CTRL_GAMMA_DITHER_ON 0x4; libdragon before ce46e61e0): vi.h's
// VI_GAMMA_ENABLE is bit 2, the dither bit, since that commit.
#define DISPLAY_LD_FILTERS_DISABLED                     0
#define DISPLAY_LD_FILTERS_RESAMPLE                     1
#define DISPLAY_LD_FILTERS_DEDITHER                     2
#define DISPLAY_LD_FILTERS_RESAMPLE_ANTIALIAS           3
#define DISPLAY_LD_FILTERS_RESAMPLE_ANTIALIAS_DEDITHER  4

#define DISPLAY_CTRL_GAMMA_DITHER       (1u << 2)                 // vi.h: VI_GAMMA_ENABLE (sic)
#define DISPLAY_CTRL_GAMMA              (1u << 3)
#define DISPLAY_CTRL_GAMMA_BITS         (DISPLAY_CTRL_GAMMA | DISPLAY_CTRL_GAMMA_DITHER)   // VI_GAMMA_DITHER_ENABLE
#define DISPLAY_CTRL_DIVOT              (1u << 4)                 // VI_DIVOT_ENABLE
#define DISPLAY_CTRL_AA_MASK            (3u << 8)                 // VI_AA_MODE_MASK
#define DISPLAY_CTRL_AA_FETCH_ALWAYS    (0u << 8)                 // VI_AA_MODE_RESAMPLE_FETCH_ALWAYS
#define DISPLAY_CTRL_AA_FETCH_NEEDED    (1u << 8)                 // VI_AA_MODE_RESAMPLE_FETCH_NEEDED
#define DISPLAY_CTRL_AA_RESAMPLE        (2u << 8)                 // VI_AA_MODE_RESAMPLE
#define DISPLAY_CTRL_AA_NONE            (3u << 8)                 // VI_AA_MODE_NONE
#define DISPLAY_CTRL_DEDITHER           (1u << 16)                // VI_DEDITHER_FILTER_ENABLE
// The VI_CTRL bits the options set; the rest (pixel advance, type) are libdragon's
#define DISPLAY_CTRL_MASK  (DISPLAY_CTRL_AA_MASK | DISPLAY_CTRL_DIVOT | DISPLAY_CTRL_DEDITHER | \
                            DISPLAY_CTRL_GAMMA_BITS)

// The libdragon preset for a filter (filter_options_t), the gamma argument
// for display_init / display_change (gamma_t is the VI_CTRL bits: vi_set_gamma
// writes it under VI_GAMMA_DITHER_ENABLE), and the VI_CTRL bits (under
// DISPLAY_CTRL_MASK) libdragon sets for both on a 16-bit framebuffer. Out of
// range: the defaults'.
int      display_filter_preset(DisplayFilter f);
uint32_t display_gamma_bits(DisplayGamma g);
uint32_t display_ctrl_bits(DisplayFilter f, DisplayGamma g);

// VI_X_SCALE for the 320-pixel framebuffer on the 640-dot line: 0x200, or
// 0x201 unfiltered (libdragon's workaround for a VI bug of NTSC consoles with
// 16-bit framebuffers 320 or fewer pixels wide, issue #66)
uint32_t display_x_scale(DisplayFilter f);

// Names: for CSV rows ("bilinear", "dither") and for a HUD line ("AA+divot",
// "on+dither"). Out of range: "?".
const char *display_filter_name(DisplayFilter f);
const char *display_gamma_name(DisplayGamma g);
const char *display_filter_words(DisplayFilter f);
const char *display_gamma_words(DisplayGamma g);

// --- Following a change to the VI ---

// Frames a change may take to show in VI_CTRL before it is reported and
// dropped. libdragon applies it with the first frame drawn after the request,
// behind the frames already queued: 2-4 frames with triple buffering.
#define DISPLAY_APPLY_TIMEOUT 30

typedef enum {
    DISPLAY_EV_NONE,        // nothing to do
    DISPLAY_EV_REQUEST,     // hand req_filter / req_gamma to libdragon (display_change) now
    DISPLAY_EV_WAITING,     // handed over; VI_CTRL does not show it yet
    DISPLAY_EV_APPLIED,     // VI_CTRL shows it, `wait` frames after the request
    DISPLAY_EV_TIMEOUT,     // it did not show within DISPLAY_APPLY_TIMEOUT frames: no longer followed
} DisplayEvent;

typedef struct {
    DisplayFilter filter;       // wanted (the setters)
    DisplayGamma  gamma;
    DisplayFilter req_filter;   // last handed to libdragon
    DisplayGamma  req_gamma;
    bool          pending;      // handed over, not yet seen in VI_CTRL
    int           wait;         // frames since it was handed over
    int           applied_after;  // frames the last change took to show; -1: pending or timed out
} DisplayTracker;

// The state display_init() left: f and g wanted, requested and on screen
void display_tracker_init(DisplayTracker *t, DisplayFilter f, DisplayGamma g);

// The frame loop's per-frame test: anything to request or to wait for
static inline bool display_tracker_busy(const DisplayTracker *t) {
    return t->pending || t->filter != t->req_filter || t->gamma != t->req_gamma;
}

// One frame while busy, with libdragon's copy of VI_CTRL (vi_read): requests
// a wanted change that differs from the last request (a new one replaces a
// pending one, as display_change() does), else checks the pending one
DisplayEvent display_tracker_step(DisplayTracker *t, uint32_t vi_ctrl);

#endif
