#include "console.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "ipod_usb.h"
#include "pico/bootrom.h"
#include "pico/time.h"
#include "log.h"
#include "usb_descriptors.h"

#define CON_LINE_MAX 200
#define DEFAULT_SERIAL "0123456789abcdef0123456789abcdef01234567"  // 40 characters, like the UDID of iPhone

static char line[CON_LINE_MAX + 1];
static int line_len;

// "55 02 00" or "550200" → bytes. Returns the number of bytes, or -1 on error.
static int parse_hex(const char *s, uint8_t *out, int max) {
    int n = 0, half = -1;
    for (; *s; s++) {
        if (isspace((unsigned char)*s) || *s == ',') continue;
        int v;
        if (*s >= '0' && *s <= '9') v = *s - '0';
        else if (*s >= 'a' && *s <= 'f') v = *s - 'a' + 10;
        else if (*s >= 'A' && *s <= 'F') v = *s - 'A' + 10;
        else return -1;
        if (half < 0) {
            half = v;
        } else {
            if (n >= max) return -1;
            out[n++] = (uint8_t)(half << 4 | v);
            half = -1;
        }
    }
    return half < 0 ? n : -1;
}

static bool parse_onoff(const char *a, bool *v) {
    if (!strcmp(a, "on") || !strcmp(a, "1")) { *v = true; return true; }
    if (!strcmp(a, "off") || !strcmp(a, "0")) { *v = false; return true; }
    return false;
}

static void help(void) {
    log_line("CMD help: status | respond on|off | poke on|off | id | send <hex lingo cmd data>");
    log_line("CMD help: rep <hex report with ID> | pid <hex> | bcd <hex> | serial on|off|<text>");
    log_line("CMD help: profile gadget|nano | onlyipod on|off | hid fs|hs | str <1..5> <text> | lines <hex> | delay <ms> | ack13 <hex> | extra13 <hex> | reconnect [ms] | bootsel   (pid/bcd/serial/str/profile/hid — after reconnect)");
}

static void status(void) {
    log_line("CMD status: respond=%d poke=%d", ipod_usb_get_respond(), ipod_usb_get_poke());
    usbdesc_print();
}

static void execute(char *cmd) {
    while (*cmd == ' ') cmd++;
    if (!*cmd) return;
    log_line("CMD> %s", cmd);
    char *arg = strchr(cmd, ' ');
    if (arg) {
        *arg++ = 0;
        while (*arg == ' ') arg++;
    } else {
        arg = cmd + strlen(cmd);
    }
    bool on;
    uint8_t buf[256];

    if (!strcmp(cmd, "help")) {
        help();
    } else if (!strcmp(cmd, "status")) {
        status();
    } else if (!strcmp(cmd, "respond") && parse_onoff(arg, &on)) {
        ipod_usb_set_respond(on);
        log_line("CMD ok respond=%d", on);
    } else if (!strcmp(cmd, "profile") && (!strcmp(arg, "nano") || !strcmp(arg, "gadget"))) {
        usbdesc_set_profile(arg[0] == 'n');
        log_line("CMD ok profile=%s (effective after reconnect)", arg);
        usbdesc_print();
    } else if (!strcmp(cmd, "onlyipod") && parse_onoff(arg, &on)) {
        usbdesc_set_only_ipod(on);
        log_line("CMD ok onlyipod=%d (effective after reconnect)", on);
    } else if (!strcmp(cmd, "hid") && (!strcmp(arg, "fs") || !strcmp(arg, "hs"))) {
        ipod_usb_set_hid_hs(arg[0] == 'h');
        log_line("CMD ok hid=%s (effective after reconnect)", arg);
    } else if (!strcmp(cmd, "poke") && parse_onoff(arg, &on)) {
        ipod_usb_set_poke(on);
        log_line("CMD ok poke=%d", on);
    } else if (!strcmp(cmd, "id")) {
        ipod_usb_send_identify();
    } else if (!strcmp(cmd, "send")) {
        int n = parse_hex(arg, buf, sizeof(buf));
        if (n < 2 || !ipod_usb_send_payload(buf, (uint16_t)n)) log_line("CMD error: send <hex: lingo cmd [data]>");
    } else if (!strcmp(cmd, "rep")) {
        int n = parse_hex(arg, buf, 64);
        if (n < 2) log_line("CMD error: rep <hex: report ID, link ctl, data>");
        else ipod_usb_send_report(buf, (uint16_t)n);
    } else if (!strcmp(cmd, "pid") || !strcmp(cmd, "bcd")) {
        char *end;
        unsigned long v = strtoul(arg, &end, 16);
        if (end == arg || v > 0xFFFF) {
            log_line("CMD error: %s <hex>", cmd);
            return;
        }
        uint16_t pid = usbdesc_get_pid(), bcd = usbdesc_get_bcd();
        if (cmd[0] == 'p') pid = (uint16_t)v; else bcd = (uint16_t)v;
        usbdesc_set_ids(pid, bcd);
        log_line("CMD ok pid=%04X bcd=%04X (will take effect after reconnect)", pid, bcd);
    } else if (!strcmp(cmd, "serial")) {
        const char *s = !strcmp(arg, "on") ? DEFAULT_SERIAL : !strcmp(arg, "off") ? "" : arg;
        usbdesc_set_serial(s);
        log_line("CMD ok serial=\"%s\" (to come into force after reconnect)", s);
    } else if (!strcmp(cmd, "str")) {
        char *text = strchr(arg, ' ');
        int idx = atoi(arg);
        if (!text || idx < 1 || idx > 5 || !usbdesc_set_string((uint8_t)idx, text + 1)) {
            log_line("CMD error: str <1..4> <text>");
            return;
        }
        log_line("CMD ok str[%d]=\"%s\" (to come into force after reconnect)", idx, text + 1);
    } else if (!strcmp(cmd, "ack13")) {
        ipod_usb_set_ack13((uint8_t)strtoul(arg, NULL, 16));
    } else if (!strcmp(cmd, "extra13")) {
        int n = parse_hex(arg, buf, 64);
        if (n < 0) log_line("CMD error: extra13 <hex lingo cmd data> | extra13 (empty — off)");
        else ipod_usb_set_extra13(buf, (uint8_t)n);
    } else if (!strcmp(cmd, "delay")) {
        ipod_usb_set_delay((uint32_t)strtoul(arg, NULL, 10));
    } else if (!strcmp(cmd, "lines")) {
        char *end;
        unsigned long v = strtoul(arg, &end, 16);
        if (end == arg || v > 0xFF) log_line("CMD error: lines <hex: DCD 01, DSR 02, RI 08, CTS 80>");
        else ipod_usb_set_lines((uint8_t)v);
    } else if (!strcmp(cmd, "bootsel")) {
        // Reboot into BOOTSEL mode (RP2350 disk) — firmware without a button.
        log_line("CMD ok bootsel: reboot in BOOTSEL");
        uint64_t until = time_us_64() + 200000;
        while (time_us_64() < until) log_flush();
        reset_usb_boot(0, 0);
    } else if (!strcmp(cmd, "reconnect")) {
        unsigned long ms = *arg ? strtoul(arg, NULL, 10) : 1000;
        if (ms < 100) ms = 100;
        if (ms > 10000) ms = 10000;
        ipod_usb_reconnect((uint32_t)ms);
    } else {
        log_line("CMD error: Unknown command, see help");
    }
}

void console_task(void) {
    int c;
    while ((c = log_getc()) >= 0) {
        if (c == '\r' || c == '\n') {
            line[line_len] = 0;
            execute(line);
            line_len = 0;
        } else if (c == 0x08 || c == 0x7F) {
            if (line_len) line_len--;
        } else if (c >= 0x20 && c < 0x7F && line_len < CON_LINE_MAX) {
            line[line_len++] = (char)c;
        }
    }
}
