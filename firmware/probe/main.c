// Radio probe: Pico 2 W presents itself as an iPod over USB and writes everything to UART0 (GP0, 115200).
// The mode is set at build time: PROBE_RESPOND=0 — listen only, 1 — respond to General lingo.
#include "console.h"
#include "ipod_usb.h"
#include "log.h"
#include "pico/stdlib.h"
#include "tusb.h"

#ifndef PROBE_RESPOND
#define PROBE_RESPOND 0
#endif
#ifndef PROBE_POKE
#define PROBE_POKE 0
#endif
#ifndef PROBE_PL2303
#define PROBE_PL2303 0
#endif

int main(void) {
    log_init();
    log_line("==== iPod probe %s | build %s %s | UART 115200 ====", PROBE_PL2303 ? "PL2303 (Y-cable, serial iAP)" : PROBE_POKE ? "IDENT (RESPOND + RequestIdentify)" : (PROBE_RESPOND ? "RESPOND" : "SILENT"),
             __DATE__, __TIME__);
    if (PROBE_PL2303)
        log_line("USB: VID 067B PID 2303 (Prolific PL2303), bulk 0x02/0x83, serial iAP");
    else
        log_line("USB: VID 05AC PID 1297, configs: 1=PTP stub, 2=iPod USB Interface");

    ipod_usb_init(PROBE_RESPOND != 0);
    tud_init(0);

    uint64_t next_alive = time_us_64() + 5000000;
    while (true) {
        tud_task();
        ipod_usb_task();
        ipod_usb_poke();
        console_task();
        log_flush();

        if (time_us_64() >= next_alive) {
            next_alive += 5000000;
            uint32_t rx, tx, drop;
            ipod_usb_stats(&rx, &tx, &drop);
            log_line("alive mounted=%d rx_reports=%lu tx_reports=%lu tx_dropped=%lu log_dropped=%lu", tud_mounted(),
                     (unsigned long)rx, (unsigned long)tx, (unsigned long)drop, (unsigned long)log_dropped());
        }
    }
}
