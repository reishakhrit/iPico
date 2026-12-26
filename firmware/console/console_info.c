// Commands help and status.
#include "console_internal.h"

#include <unistd.h>  // sbrk: the heap break for the status line

#include "bt.h"
#include "ext.h"
#include "log.h"
#include "pl2303.h"
#include "rules.h"
#include "usb_descriptors.h"
#include "usbmode.h"
#include "version.h"

// The makeup switch is listed only when it is compiled in (PROBE_MAKEUP_GAIN, audio_out.h).
#if PROBE_MAKEUP_GAIN
#define HELP_MAKEUP " | vol auto on|off (makeup gain for a quiet phone, default off)"
#else
#define HELP_MAKEUP ""
#endif

void help(void) {
    log_line("HELP general: status | mode ipod|pl2303|combo | reconnect [ms] | quiet on|off | respond on|off");
    log_line("HELP Bluetooth Log: tools/blelog.py on Mac connects to MINI iPod (Nordic UART service); lines typed there are the same commands");
    log_line("HELP sound: aactest (diagnosis of decoder AAC) | codec (SBC/AAC now) | aac on|off (offer AAC; for comparison with SBC) | audio (state) | pins (I2S pin check) | pat <hex>|off (ring = constant word)");
    log_line("HELP sound (cont.): tone <Hz>|0 (test: sine into I2S without Bluetooth) | vol <0..100>" HELP_MAKEUP " | amp 0|1|z (GP22 of the Audio Pack board by hand; z — release)");
    log_line("HELP log: log level 0|1|2 (0 car, default; 1 extended info; 2 debug: STAT, alive, USB dumps)");
    log_line("HELP diagnostics: rec [on|off|test fault|hang] (recorder) | crashlog [N|clear] (flash log of failures) | adjfreeze off|<ppm> (freeze frequency adjustment, for ADJ-0)");
    log_line("HELP bt: bt [status] | bt forget | bt autoplay on|off | bt cmd <0 play,1 pause,2 toggle,3 next,4 prev>;  iAP: mini on|off | meta [field value] | poke on|off | id | send <hex lingo cmd …> | raw <hex bytes as is>");
    log_line("HELP rules: rule <prefix> => <packet> [| <packet>…] [delay <ms>] [once] [+std] | rule list|del <n>|clear");
    log_line("HELP descriptors: vid|pid|bcd|bcdusb <hex> | serial on|off|<text> | str <n> <text>");
    log_line("HELP combo: combo first pl|ipod; ipod: profile gadget|nano | onlyipod on|off | hid fs|hs | rep <hex HID report>");
    log_line("HELP pl2303: vid|bcdusb <hex> | lines <hex DCD01 DSR02 RI08 CTS80> | delay <ms> | vreg <wValue> <byte>|clear");
    log_line("HELP startup: boot add <command> | boot list | boot del <n> | boot clear | boot save | boot load | boot erase | boot run");
    log_line("HELP changes descriptors and mode - after reconnect");
}

// Linker symbol: the end of the heap region (the stack lies above it, in the SDK memory map).
extern char __HeapLimit;

void status(void) {
    uint32_t rx, tx, drop;
    // Heap left between the current break and the limit: the AAC decoder and other malloc() users are below the break.
    log_line("STATUS heap free=%lu bytes (break to heap limit; stack above the limit, 8 KB)",
             (unsigned long)((uintptr_t)&__HeapLimit - (uintptr_t)sbrk(0)));
    usbmode_stats(&rx, &tx, &drop);
    log_line("STATUS mode=%s respond=%d poke=%d quiet=%d rules=%d pending=%d boot=%d rx=%lu tx=%lu drop=%lu",
             usbmode_name(), usbmode_get_respond(), usbmode_get_poke(), log_get_quiet(), rules_count(),
             rules_pending(), boot.n, (unsigned long)rx, (unsigned long)tx, (unsigned long)drop);
    if (usbmode_get() != USBMODE_IPOD) pl_print();
    if (usbmode_get() != USBMODE_PL2303) usbdesc_print();
    log_line("STATUS version %s build %s %s", PROBE_VERSION, __DATE__, __TIME__);
    log_line("STATUS seekreply=%s", ext_seek_reply_name());
    int pv = bt_phone_volume();
    if (pv < 0) log_line("STATUS phone volume: unknown");
    else log_line("STATUS phone volume=%d permille", pv);
}
