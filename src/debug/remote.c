#include "remote.h"
#include "engine_debug.h"

#if ENGINE_DEBUG

// --- SummerCart64 registers (PI bus addresses) ---
#define SC64_SCR            0x1FFF0000      // status
#define SC64_IDENTIFIER     0x1FFF000C
#define SC64_KEY            0x1FFF0010      // register lock
#define SC64_IRQ            0x1FFF0014      // interrupt clear and enable (write only)
#define SC64_AUX            0x1FFF0018      // the mailbox: a write sends the value to the PC
#define SC64_ID_V2          0x53437632      // "SCv2"

#define SCR_CMD_BUSY        (1u << 31)
#define SCR_BTN_PENDING     (1u << 29)
#define SCR_CMD_PENDING     (1u << 27)
#define SCR_USB_PENDING     (1u << 25)
#define SCR_AUX_PENDING     (1u << 23)
#define SCR_CMD_IRQ_REQUEST (1u << 8)       // written with a command: interrupt when it has finished
#define SC64_CMD_USB_WRITE_STATUS  'U'      // a status query with no effect (libdragon polls it too)
#define IRQ_BTN_CLEAR       (1u << 31)
#define IRQ_CMD_CLEAR       (1u << 30)
#define IRQ_USB_CLEAR       (1u << 29)
#define IRQ_AUX_CLEAR       (1u << 28)
#define IRQ_AUX_ENABLE      (1u << 8)

#define AUX_PING            0xFF000000
#define AUX_HALT            0xFF000001
#define AUX_REBOOT          0xFF000002

// --- Console registers the restart touches ---
#define HW(addr)            (*(volatile uint32_t *)(addr))
#define SP_STATUS_REG       HW(0xA4040010)
#define SP_DMA_FULL_REG     HW(0xA4040014)
#define SP_DMA_BUSY_REG     HW(0xA4040018)
#define SP_SEMAPHORE_REG    HW(0xA404001C)
#define SP_PC_REG           HW(0xA4080000)
#define DP_STATUS_REG       HW(0xA410000C)
#define MI_MODE_REG         HW(0xA4300000)
#define MI_MASK_REG         HW(0xA430000C)
#define VI_V_INTR_REG       HW(0xA440000C)
#define VI_CURRENT_REG      HW(0xA4400010)
#define VI_H_VIDEO_REG      HW(0xA4400024)
#define AI_DRAM_ADDR_REG    HW(0xA4500000)
#define AI_LEN_REG          HW(0xA4500004)
#define AI_CONTROL_REG      HW(0xA4500008)
#define AI_STATUS_REG       HW(0xA450000C)
#define PI_STATUS_REG       HW(0xA4600010)
#define SI_STATUS_REG       HW(0xA4800018)

#define IPL3_CART           0xB0000040      // the boot code in the ROM, after the 64-byte header
#define IPL3_DMEM           0xA4000040      // where the console's boot ROM puts it and enters it
#define IPL3_SIZE           0xFC0

static bool available;
static bool polling;                    // the interrupt line is dead: remote_poll() looks each frame
static volatile uint32_t irq_count;     // cart interrupts taken
// make REMOTE_POLL=1: poll even where the interrupt works. A variable in .data,
// so both builds have the same code (like HEAP_PAD)
#ifndef ENGINE_REMOTE_POLL
#define ENGINE_REMOTE_POLL 0
#endif
static volatile uint32_t force_poll __attribute__((section(".data"))) = ENGINE_REMOTE_POLL;

static void sc64_unlock(void) {
    io_write(SC64_KEY, 0);
    io_write(SC64_KEY, 0x5F554E4C);
    io_write(SC64_KEY, 0x4F434B5F);
}

// Acknowledges whatever the cart has pending (its button raises the same
// interrupt line) and returns true with the value when it was a message
static bool aux_take(uint32_t *msg) {
    uint32_t scr = io_read(SC64_SCR);
    uint32_t clear = 0;
    if (scr & SCR_BTN_PENDING) clear |= IRQ_BTN_CLEAR;
    if (scr & SCR_CMD_PENDING) clear |= IRQ_CMD_CLEAR;
    if (scr & SCR_USB_PENDING) clear |= IRQ_USB_CLEAR;
    bool aux = (scr & SCR_AUX_PENDING) != 0;
    if (aux) {
        *msg = io_read(SC64_AUX);
        clear |= IRQ_AUX_CLEAR;
    }
    if (clear) io_write(SC64_IRQ, clear);
    return aux;
}

static void spin_ms(int ms) {
    uint32_t t0 = TICKS_READ();
    while ((uint32_t)TICKS_DISTANCE(t0, TICKS_READ()) < (uint32_t)ms * (TICKS_PER_SECOND / 1000)) { }
}

// Puts the console into the state the boot ROM leaves it in and enters the
// cart's IPL3 again. Interrupts are off. Nothing below may read the ROM
// through libdragon (its file system, its DMA helpers): the ROM is a new one.
static __attribute__((noreturn)) void reboot_into_cart(void) {
    uint32_t tv = (uint32_t)get_tv_type();

    while (PI_STATUS_REG & 3) { }                   // a transfer in flight

    // RSP: stop it, let its DMA end, clear every flag and signal
    SP_STATUS_REG = 1u << 1;                        // set halt
    while (SP_DMA_BUSY_REG | SP_DMA_FULL_REG) { }
    SP_STATUS_REG = 0x00AAAAAE;                     // halt; clear broke, intr, sstep, intr-on-break, signals 0-7
    SP_SEMAPHORE_REG = 0;
    SP_PC_REG = 0;

    // RDP: the frame in flight ended long ago (a restart follows an upload);
    // back to reading commands from RDRAM, not frozen, not flushing
    DP_STATUS_REG = 0x3D5;                          // clear xbus, freeze, flush and the four counters

    // No interrupt source may fire into the next program before it is ready
    MI_MASK_REG = 0x555;                            // mask SP, SI, AI, VI, PI, DP
    MI_MODE_REG = 1u << 11;                         // clear the DP interrupt
    VI_V_INTR_REG = 0x3FF;
    VI_H_VIDEO_REG = 0;                             // blank picture
    VI_CURRENT_REG = 0;                             // clears the VI interrupt
    AI_CONTROL_REG = 0;                             // audio DMA off
    AI_DRAM_ADDR_REG = 0;
    AI_LEN_REG = 0;
    AI_STATUS_REG = 0;                              // clears the AI interrupt
    SI_STATUS_REG = 0;                              // clears the SI interrupt
    PI_STATUS_REG = 3;                              // reset the controller, clear its interrupt

    // The boot code, from the cart into the RSP's data memory
    volatile uint32_t *dst = (volatile uint32_t *)IPL3_DMEM;
    for (uint32_t off = 0; off < IPL3_SIZE; off += 4) {
        *dst++ = HW(IPL3_CART + off);
    }

    // Enter it as the boot ROM does: s3 = boot device (0: cart), s4 = TV
    // type, s5 = reset type (1: warm), s6 = the CIC seed (6102), s7 = boot
    // ROM version; t1-t3, ra and sp as documented for the end of IPL2
    // (libdragon/boot/boot_trampoline.S relies on t3). Status: FPU and
    // 64-bit FPU registers on, interrupts off, as at power-on.
    __asm__ volatile(
        ".set push\n"
        ".set noreorder\n"
        "move  $s4, %0\n"
        "li    $s3, 0\n"
        "li    $s5, 1\n"
        "li    $s6, 0x3F\n"
        "li    $s7, 1\n"
        "lui   $t0, 0x3400\n"
        "mtc0  $t0, $12\n"
        "li    $t1, 0\n"
        "li    $t2, 0x40\n"
        "lui   $t3, 0xA400\n"
        "ori   $t3, $t3, 0x0040\n"
        "lui   $ra, 0xA400\n"
        "ori   $ra, $ra, 0x1550\n"
        "lui   $sp, 0xA400\n"
        "ori   $sp, $sp, 0x1FF0\n"
        "jr    $t3\n"
        "nop\n"
        ".set pop\n"
        : : "r"(tv));
    __builtin_unreachable();
}

// After a Halt nothing of the program runs any more: this loop, inside the
// interrupt handler with interrupts off, is all that is left. The PC resets
// the cart's state before it uploads, which may lock the registers again.
static __attribute__((noreturn)) void halt_and_wait(void) {
    for (;;) {
        if (io_read(SC64_IDENTIFIER) != SC64_ID_V2) sc64_unlock();
        io_write(SC64_IRQ, IRQ_AUX_ENABLE);     // the state reset may have masked it
        uint32_t msg = 0;
        if (aux_take(&msg)) {
            if (msg == AUX_PING || msg == AUX_HALT || msg == AUX_REBOOT) io_write(SC64_AUX, msg);
            if (msg == AUX_REBOOT) reboot_into_cart();
        }
        spin_ms(1);
    }
}

// Interrupts are off: inside the cart interrupt, or disabled by remote_poll()
static void handle_message(uint32_t msg) {
    switch (msg) {
    case AUX_PING:
        io_write(SC64_AUX, msg);
        break;
    case AUX_HALT:
        io_write(SC64_AUX, msg);        // io_write waits for a ROM transfer in flight first
        halt_and_wait();
    case AUX_REBOOT:                    // without a Halt before it: nothing was uploaded, restart as we are
        io_write(SC64_AUX, msg);
        reboot_into_cart();
    default:
        break;
    }
}

static void on_cart_interrupt(void) {
    irq_count++;
    uint32_t msg = 0;
    if (aux_take(&msg)) handle_message(msg);
}

void remote_poll(void) {
    if (!polling) return;
    uint32_t msg = 0;
    if (!aux_take(&msg)) return;
    disable_interrupts();
    handle_message(msg);
    enable_interrupts();
}

void remote_init(void) {
    sc64_unlock();
    if (io_read(SC64_IDENTIFIER) != SC64_ID_V2) return;     // ares, another cart

    uint32_t stale = 0;
    aux_take(&stale);                   // nothing from before this boot counts
    register_CART_handler(on_cart_interrupt);
    io_write(SC64_IRQ, IRQ_AUX_ENABLE);
    set_CART_interrupt(1);
    available = true;

    // Does the cart's interrupt line reach the CPU on this console? Few
    // cartridges use that pin. The cart raises it on request when a command
    // ends; if nothing arrives the messages are polled once per frame instead.
    io_write(SC64_SCR, SCR_CMD_IRQ_REQUEST | SC64_CMD_USB_WRITE_STATUS);
    uint32_t t0 = TICKS_READ();
    while (!irq_count && (uint32_t)TICKS_DISTANCE(t0, TICKS_READ()) < TICKS_PER_SECOND / 50) { }
    while ((io_read(SC64_SCR) & SCR_CMD_BUSY) &&
           (uint32_t)TICKS_DISTANCE(t0, TICKS_READ()) < TICKS_PER_SECOND / 10) { }
    if (!irq_count || force_poll) {
        set_CART_interrupt(0);
        unregister_CART_handler(on_cart_interrupt);
        aux_take(&stale);               // the request's pending flag
        polling = true;
    }
    debugf("REMOTE,sc64,reset_type=%d,mode=%s\n", (int)sys_reset_type(), polling ? "poll" : "irq");
}

bool remote_available(void) { return available; }

// libdragon's USB debug channel (its usb.h is not installed with the
// library). Data types as sc64deployer reads them: a header packet says what
// the next screenshot packet holds.
extern char usb_write(int datatype, const void *data, int size);
#define USB_DATATYPE_HEADER      0x03
#define USB_DATATYPE_SCREENSHOT  0x04

bool remote_screenshot(const char *label) {
    if (!available) return false;
    // The surface the VI is showing: complete, and not a render target again
    // before the caller's next display_get()
    // (a libdragon preview API: with LIBDRAGON_PREVIEW=1 its use warns)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    surface_t fb = display_get_current_framebuffer();
#pragma GCC diagnostic pop
    uint32_t bytes_pp = (uint32_t)TEX_FORMAT_BITDEPTH(surface_get_format(&fb)) / 8;
    if (fb.stride != fb.width * bytes_pp) return false;
    debugf("SHOT,%s,%d,%d\n", label, fb.width, fb.height);
    uint32_t header[4] = { USB_DATATYPE_SCREENSHOT, bytes_pp, fb.width, fb.height };
    if (usb_write(USB_DATATYPE_HEADER, header, sizeof(header)) != 1) return false;
    return usb_write(USB_DATATYPE_SCREENSHOT, fb.buffer, (int)(fb.stride * fb.height)) == 1;
}

#else

void remote_init(void) { }
bool remote_available(void) { return false; }
void remote_poll(void) { }
bool remote_screenshot(const char *label) { (void)label; return false; }

#endif
