// Radio probe on Pico 2 W: one firmware, two USB “personalities” (iPod over USB or PL2303 Y-cable),
// all control — commands over UART0 (GP0 TX log, GP1 RX commands, 115200).
// Defaults are set at build time (targets in CMakeLists.txt); the flash startup script overrides them.
#include "console.h"
#include "version.h"
#include "loglevel.h"
#if PROBE_BT
#include "a2dp.h"
#include "rec.h"
#include "aac_dec.h"
#include "audio_out.h"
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
    log_line("==== iPod probe %s | version %s | build %s %s | UART 115200 | help — list of commands ====", PROBE_NAME,
             PROBE_VERSION, __DATE__, __TIME__);
    log_line("LOGLEVEL %u (%s)", (unsigned)loglevel_get(), loglevel_name(loglevel_get()));
    rec_init(wd_reset);  // report on the previous launch, if it ended with a reset
    rules_init(clock_us);
    ext_init(on_ctrl);
    ipod_usb_init(PROBE_RESPOND != 0, PROBE_POKE != 0);
    pl_init(PROBE_RESPOND != 0, PROBE_POKE != 0);
    usbmode_set(PROBE_MODE ? USBMODE_PL2303 : USBMODE_IPOD);

    // Startup script from flash: executed before USB starts, so mode/ descriptors take effect immediately.
    console_load_boot();
    console_run_boot();
    if (watchdog_hw->scratch[3] != 0x57445447u) {  // power was turned on again: registers are random, zero them
        watchdog_hw->scratch[1] = watchdog_hw->scratch[2] = 0;
        watchdog_hw->scratch[3] = 0x57445447u;
    }
    if (wd_reset) {
        watchdog_hw->scratch[1] = watchdog_hw->scratch[0];  // remember the failure mark: survives the next restarts, read by the “mark” command
        watchdog_hw->scratch[2]++;
#if PROBE_BT
        a2dp_note_watchdog(watchdog_hw->scratch[0]);
#endif                          // number of watchdog resets since power-on
        log_line("MARK WATCHDOG: last launch hung — restart by watchdog timer");
#if PROBE_BT
        log_line("MARK WATCHDOG: last AAC decoder mark = 0x%lX (0x101 init entry, 0x102 before FFmpeg init, 0x103 after init, 0x104 init ready, 0x110 frame buffer, 0x111 element allocation, 0x201/0x202 frame start and end)", (unsigned long)aac_dec_last_mark());
#endif
    }
    log_line("USB start: mode=%s respond=%d poke=%d", usbmode_name(), usbmode_get_respond(), usbmode_get_poke());
    tud_init(0);
#if PROBE_BT
    audio_out_init();  // I2S on Pico Audio Pack: Silence as long as there is no flow
    bt_init();
#endif

    // Watchdog timer: if the main loop stalls for longer than 3 s (for example, after a power failure)
    // when the ignition is turned off), Pico restarts itself.
    watchdog_enable(3000, true);
    uint64_t next_alive = time_us_64() + 5000000;
#if PROBE_BT
    // main loop metrics and STAT output every 10 s
    uint64_t next_stat = time_us_64() + 10000000, stat_start = time_us_64();
    uint32_t t_prev = time_us_32(), loop_n = 0, loop_max = 0, loop_slow = 0;
    uint64_t loop_sum = 0;
#endif
    while (true) {
#if PROBE_BT
        uint32_t t_now = time_us_32();
        uint32_t gap = t_now - t_prev;  // duration of the previous loop pass
        t_prev = t_now;
        loop_n++;
        loop_sum += gap;
        if (gap > loop_max) loop_max = gap;
        if (gap > 20000) loop_slow++;
#endif
        watchdog_update();
        tud_task();
        usbmode_task();
        console_task();
#if PROBE_BT
        bt_task();
        audio_out_task();
#endif
        log_flush();
#if PROBE_BT
        if (time_us_64() >= next_stat) {
            uint64_t now64 = time_us_64();
            a2dp_stat_print((uint32_t)(now64 - stat_start), loop_n, loop_n ? (uint32_t)(loop_sum / loop_n) : 0, loop_max,
                            loop_slow);
            audio_out_stat_print();
            stat_start = now64;
            next_stat = now64 + 10000000;
            loop_n = loop_max = loop_slow = 0;
            loop_sum = 0;
        }
#endif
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
