// Radio probe on Pico 2 W: one firmware, two USB “personalities” (iPod over USB or PL2303 Y-cable),
// all control — commands over UART0 (GP0 TX log, GP1 RX commands, 115200).
// Defaults are set at build time (targets in CMakeLists.txt); the flash startup script overrides them.
#include "console.h"
#if PROBE_BT
#include "bt.h"
#endif
#include "ext.h"
#include "ipod_usb.h"
#include "log.h"
#include "hardware/watchdog.h"
#include "pico/stdlib.h"
#include "pl2303.h"
#include "rules.h"
#include "tusb.h"
#include "usbmode.h"

#ifndef PROBE_RESPOND
#define PROBE_RESPOND 0
#endif
#ifndef PROBE_POKE
#define PROBE_POKE 0
#endif
#ifndef PROBE_MODE
#define PROBE_MODE 0  // 0 — ipod, 1 — pl2303
#endif
#ifndef PROBE_BT
#define PROBE_BT 0
#endif
#ifndef PROBE_NAME
#define PROBE_NAME "probe"
#endif

static uint64_t clock_us(void) { return time_us_64(); }

// Car actions (PlayControl etc.) — string for the tools/music_bridge.py bridge.
static void on_ctrl(const char *action, uint32_t arg) {
    log_line("MARK CTRL %s %lu", action, (unsigned long)arg);
#if PROBE_BT
    bt_on_ctrl(action, arg);
#endif
}

int main(void) {
    log_init();
    bool wd_reset = watchdog_caused_reboot();
    log_line("==== iPod probe %s | build %s %s | UART 115200 | help — list of commands ====", PROBE_NAME, __DATE__,
             __TIME__);
    rules_init(clock_us);
    ext_init(on_ctrl);
    ipod_usb_init(PROBE_RESPOND != 0, PROBE_POKE != 0);
    pl_init(PROBE_RESPOND != 0, PROBE_POKE != 0);
    usbmode_set(PROBE_MODE ? USBMODE_PL2303 : USBMODE_IPOD);

    // Startup script from flash: executed before USB starts, so mode/ descriptors take effect immediately.
    console_load_boot();
    console_run_boot();
    if (wd_reset) log_line("MARK WATCHDOG: last launch hung — restart by watchdog timer");
    log_line("USB start: mode=%s respond=%d poke=%d", usbmode_name(), usbmode_get_respond(), usbmode_get_poke());
    tud_init(0);
#if PROBE_BT
    bt_init();
#endif

    // Watchdog timer: if the main loop stalls for longer than 3 s (for example, after a power failure)
    // when the ignition is turned off), Pico restarts itself.
    watchdog_enable(3000, true);
    uint64_t next_alive = time_us_64() + 5000000;
    while (true) {
        watchdog_update();
        tud_task();
        usbmode_task();
        console_task();
#if PROBE_BT
        bt_task();
#endif
        log_flush();
        if (time_us_64() >= next_alive) {
            next_alive += 5000000;
            uint32_t rx, tx, drop;
            usbmode_stats(&rx, &tx, &drop);
            log_line("alive mode=%s mounted=%d rx=%lu tx=%lu tx_dropped=%lu log_dropped=%lu", usbmode_name(),
                     tud_mounted(), (unsigned long)rx, (unsigned long)tx, (unsigned long)drop,
                     (unsigned long)log_dropped());
        }
    }
}
