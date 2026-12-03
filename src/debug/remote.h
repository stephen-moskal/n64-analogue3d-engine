#ifndef REMOTE_H
#define REMOTE_H

/*
 * Remote restart of a running debug ROM from the PC, and pictures of the
 * screen sent to it (SummerCart64 only).
 *
 * `sc64deployer upload --reboot <rom>` asks the running program to stop, puts
 * the new ROM on the cart and asks the program to restart into it, over the
 * cart's AUX register (a 32-bit mailbox with an interrupt). With this module a
 * debug ROM answers, so a chain of ROMs runs on the console with nobody at
 * the reset button (tools/a3d_run.ps1, docs/WORKFLOW.md).
 *
 *   Halt    0xFF000001   answered, then everything stops: the handler never
 *                        returns, so no code reads the ROM while the PC
 *                        overwrites it
 *   Reboot  0xFF000002   answered, then the hardware is put back into the
 *                        state boot code expects and the cart's IPL3 is run
 *                        again (a warm boot: RDRAM stays initialised)
 *   Ping    0xFF000000   answered
 *
 * The messages arrive as the cart interrupt, so the engine pays nothing per
 * frame. remote_init() tests that interrupt once (the cart raises it on
 * request); on a console that does not deliver it the engine polls the cart
 * once per frame instead (one bus read). The log row
 * `REMOTE,sc64,reset_type=<n>,mode=irq|poll` says which, and how the run
 * started: a remote restart is a warm boot (1); on the Analogue 3D the reset
 * button is a cold one (0).
 *
 * Without an SC64 (ares, another cart) and in release builds the module does
 * nothing. The ROM that is running when an upload happens must already
 * contain it: the first ROM of a sitting is started by hand, and so is the
 * ROM after a crash screen (a crashed program cannot answer).
 */

#include <stdbool.h>

void remote_init(void);             // engine_init(), right after the debug channels
void remote_poll(void);             // the frame loop's top: nothing unless the interrupt test failed
bool remote_available(void);        // an SC64 answered and its messages are being watched

// Sends the picture that is on screen to the PC: a `SHOT,<label>,<w>,<h>` log
// row, then the framebuffer, which `sc64deployer debug` saves as
// screenshot-<time>.png in its working directory (tools/usb_capture.ps1 runs
// it in the log's folder; tools/a3d_shots.ps1 renames the files by label).
// Blocks for the transfer (~0.1-0.2 s), so not inside a measurement, and not
// while a frame records. False without an SC64 or when the transfer failed.
bool remote_screenshot(const char *label);

#endif
