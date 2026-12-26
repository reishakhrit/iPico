#include "console_internal.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "a2dp.h"
#include "aac_dec.h"
#include "audio_out.h"
#include "bt.h"
#include "ext.h"
#include "hardware/watchdog.h"
#include "ipod_usb.h"
#include "log.h"
#include "loglevel.h"
#include "pl2303.h"
#include "rec.h"
#include "usb_descriptors.h"
#include "usbmode.h"

#define CON_LINE_MAX 200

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

// Hexadecimal number 0..max; false — error.
bool parse_hexnum(const char *a, unsigned long max, unsigned long *v) {
    char *end;
    *v = strtoul(a, &end, 16);
    return end != a && *v <= max;
}

void console_exec(const char *text) {
    char buf[CON_LINE_MAX + 1];
    size_t l = strlen(text);
    if (l > CON_LINE_MAX) l = CON_LINE_MAX;
    memcpy(buf, text, l);
    buf[l] = 0;
    char *cmd = buf;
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
    unsigned long v, w;
    uint8_t bytes[256];
    bool pl = usbmode_get() == USBMODE_PL2303;

    if (!strcmp(cmd, "help")) {
        help();
    } else if (!strcmp(cmd, "status")) {
        status();
    } else if (!strcmp(cmd, "mode") && (!strcmp(arg, "ipod") || !strcmp(arg, "pl2303") || !strcmp(arg, "combo"))) {
        usbmode_set(arg[0] == 'p' ? USBMODE_PL2303 : arg[0] == 'c' ? USBMODE_COMBO : USBMODE_IPOD);
        log_line("CMD ok mode=%s (after reconnect)", usbmode_name());
    } else if (!strcmp(cmd, "reconnect")) {
        unsigned long ms = *arg ? strtoul(arg, NULL, 10) : 1000;
        usbmode_reconnect((uint32_t)(ms < 100 ? 100 : ms > 10000 ? 10000 : ms));
    } else if (!strcmp(cmd, "log") && !strncmp(arg, "level ", 6) && arg[6] >= '0' && arg[6] <= '2') {
        loglevel_set((uint8_t)(arg[6] - '0'));
        log_line("CMD ok log level=%u (0 car, 1 field, 2 bench)", (unsigned)loglevel_get());
        log_line("LOGLEVEL %u (%s)", (unsigned)loglevel_get(), loglevel_name(loglevel_get()));
    } else if (!strcmp(cmd, "quiet") && parse_onoff(arg, &on)) {
        log_set_quiet(on);
        log_line("CMD ok quiet=%d", on);
    } else if (!strcmp(cmd, "respond") && parse_onoff(arg, &on)) {
        usbmode_set_respond(on);
        log_line("CMD ok respond=%d", on);
    } else if (!strcmp(cmd, "poke") && parse_onoff(arg, &on)) {
        usbmode_set_poke(on);
        log_line("CMD ok poke=%d", on);
    } else if (!strcmp(cmd, "id")) {
        usbmode_send_identify();
    } else if (!strcmp(cmd, "send")) {
        int n = parse_hex(arg, bytes, sizeof(bytes));
        if (n < 2 || !usbmode_send_payload(bytes, (uint16_t)n)) log_line("CMD error: send <hex: lingo cmd [data]>");
    } else if (!strcmp(cmd, "raw") || !strcmp(cmd, "rep")) {
        int n = parse_hex(arg, bytes, 64);
        if (n < 1) log_line("CMD error: %s <hex>", cmd);
        else if (pl) pl_send_raw(bytes, (uint16_t)n);
        else ipod_usb_send_report(bytes, (uint16_t)n);  // in ipod mode — raw HID report (with report ID)
    } else if (!strcmp(cmd, "seekreply")) {
        if (ext_set_seek_reply(arg)) log_line("CMD ok seekreply=%s", ext_seek_reply_name());
        else log_line("CMD error: seekreply pos|stop|both");
    } else if (!strcmp(cmd, "radio")) {
        // feeds the bytes to the iAP handler as if the head unit had sent them (IPICO-190); the bytes are logged at level 2
        int n = parse_hex(arg, bytes, 64);
        if (n < 2) {
            log_line("CMD error: radio <hex> (at least 2 bytes: lingo, command)");
        } else {
            char hx[3 * 64 + 8];
            size_t k = 0;
            for (int i = 0; i < n && k + 3 < sizeof hx; i++) k += (size_t)snprintf(hx + k, sizeof hx - k, "%02X ", bytes[i]);
            log_line("TRACE radio in: %s", hx);
            iap_ctx_t *ctx = pl ? pl_iap() : ipod_usb_iap();
            bool ok = ext_handle(ctx, bytes, (size_t)n);
            log_line("CMD ok radio: %s", ok ? "handled" : "not handled");
        }
    } else if (!strcmp(cmd, "combo") && (!strcmp(arg, "first pl") || !strcmp(arg, "first ipod"))) {
        usbmode_set_combo_pl_first(!strcmp(arg, "first pl"));
        log_line("CMD ok combo: the first %s interface (after reconnect)", usbmode_get_combo_pl_first() ? "PL2303" : "iPod");
    } else if (!strcmp(cmd, "mini") && parse_onoff(arg, &on)) {
        pl_iap()->ext = on ? ext_handle : NULL;
        ipod_usb_iap()->ext = on ? ext_handle : NULL;
        log_line("CMD ok mini=%d (built-in iPod emulation for MINI)", on);
#if PROBE_BT
    } else if (!strcmp(cmd, "bt")) {
        if (!strcmp(arg, "forget")) bt_forget();
        else if (!strcmp(arg, "autoplay on") || !strcmp(arg, "autoplay off")) {
            bt_set_autoplay(!strcmp(arg, "autoplay on"));
            log_line("CMD ok bt autoplay=%d", bt_get_autoplay());
        }
        else if (!strncmp(arg, "cmd ", 4)) log_line(bt_send_command((uint8_t)atoi(arg + 4)) ? "CMD ok bt cmd" : "CMD error: AMS is not ready");
        else bt_status();
#endif
    } else if (!strcmp(cmd, "aac") && parse_onoff(arg, &on)) {
        a2dp_set_aac(on);
        log_line("CMD ok aac=%d (acts on new connection; codec now: %s)", on, a2dp_codec_name());
    } else if (!strcmp(cmd, "aacbr")) {
        uint32_t v = !strcmp(arg, "auto") ? 0xFFFFFFFFu : (uint32_t)strtoul(arg, NULL, 10);
        if (v != 0xFFFFFFFFu && v > 0x7FFFFFu) {  // bitrate field in AVDTP — 23 bits
            log_line("CMD error aacbr: %s value is greater than 8388607 (23 bit field), command not executed", arg);
            return;
        }
        a2dp_set_aac_bitrate(v);
        log_line("CMD ok aacbr=%s (in SetConfiguration; sound reconnects)", !strcmp(arg, "auto") ? "auto" : arg);
    } else if (!strcmp(cmd, "aacvbr")) {
        a2dp_set_aac_vbr(!strcmp(arg, "auto") ? -1 : atoi(arg) ? 1 : 0);
        log_line("CMD ok aacvbr=%s (VBR flag in SetConfiguration; sound reconnects)", arg);
    } else if (!strcmp(cmd, "aacobj")) {
        int v = !strcmp(arg, "auto") ? 0 : atoi(arg);
        if (v != 0 && v != 1 && v != 2) {
            log_line("CMD error aacobj: allowed 1 (MPEG-2 LC), 2 (MPEG-4 LC) or auto, command not executed");
            return;
        }
        a2dp_set_aac_obj(v);
        log_line("CMD ok aacobj=%s (AAC object type; sound reconnects)", arg);
    } else if (!strcmp(cmd, "aacfs")) {
        if (strcmp(arg, "auto") && strcmp(arg, "44100") && strcmp(arg, "48000")) {
            log_line("CMD error aacfs: 44100, 48000, or auto is permissible, the command is not executed");
            return;
        }
        a2dp_set_aac_fs(!strcmp(arg, "auto") ? 0 : (uint32_t)strtoul(arg, NULL, 10));
        log_line("CMD ok aacfs=%s (AAC frequency; sound reconnects)", arg);
    } else if (!strcmp(cmd, "trace") && parse_onoff(arg, &on)) {
        a2dp_set_trace(on);
        log_line("CMD ok trace=%d", on);
    } else if (!strcmp(cmd, "rec")) {
        if (!strncmp(arg, "test ", 5)) {
            rec_test(arg + 5);
            return;
        }
        if (!strcmp(arg, "on")) rec_enable(true);
        else if (!strcmp(arg, "off")) rec_enable(false);
        rec_report();
    } else if (!strcmp(cmd, "crashlog")) {
        rec_crashlog_show(arg);
    } else if (!strcmp(cmd, "mark")) {
        log_line("CMD ok mark=0x%lX (last label AAC); last reset by watchdog timer: label 0x%lX, resets since power-on: %lu", (unsigned long)aac_dec_last_mark(), (unsigned long)watchdog_hw->scratch[1], (unsigned long)watchdog_hw->scratch[2]);
    } else if (!strcmp(cmd, "aactest")) {
        a2dp_aac_selftest();
    } else if (!strcmp(cmd, "codec")) {
        log_line("CMD ok codec=%s", a2dp_codec_name());
    } else if (!strcmp(cmd, "audio")) {
        audio_out_status();
    } else if (!strcmp(cmd, "pat") && *arg) {
        unsigned long pv = 0;
        if (!strcmp(arg, "off")) audio_out_pattern(false, 0);
        else if (parse_hexnum(arg, 0xFFFFFFFFu, &pv)) audio_out_pattern(true, (uint32_t)pv);
        else log_line("CMD error: pat <hex word> | pat off");
    } else if (!strcmp(cmd, "scan")) {
        audio_out_scan();
    } else if (!strcmp(cmd, "p22")) {
        audio_out_probe22();
    } else if (!strcmp(cmd, "pins")) {
        audio_out_pins();
    } else if (!strcmp(cmd, "adjfreeze") && *arg) {  // adjfreeze off | adjfreeze <ppm> (0 — no correction)
        if (!strcmp(arg, "off")) audio_out_adj_freeze(false, 0);
        else audio_out_adj_freeze(true, atoi(arg));
    } else if (!strcmp(cmd, "tone") && *arg) {
        audio_out_tone((uint32_t)atoi(arg));
    } else if (!strcmp(cmd, "vol") && !strncmp(arg, "auto", 4)) {
        // "vol auto ..." never falls through to "vol <n>" (atoi would give 0 % and silence).
#if PROBE_MAKEUP_GAIN
        if (!strcmp(arg, "auto on") || !strcmp(arg, "auto off")) {
            audio_out_set_makeup(!strcmp(arg, "auto on"));
            log_line("CMD ok vol auto=%s", audio_out_get_makeup() ? "on" : "off");
        } else {
            log_line("CMD error vol auto: use vol auto on|off");
        }
#else
        log_line("CMD error vol auto: not in this build (PROBE_MAKEUP_GAIN=0), volume unchanged");
#endif
    } else if (!strcmp(cmd, "vol") && *arg) {
        if (arg[0] < '0' || arg[0] > '9') {  // atoi("abc") is 0: a non-number must not silence the box
            log_line("CMD error vol: use vol 0..100");
        } else {
            audio_out_set_volume((uint32_t)atoi(arg));
            log_line("CMD ok vol=%lu%%", (unsigned long)audio_out_get_volume());
        }
    } else if (!strcmp(cmd, "amp") && (!strcmp(arg, "0") || !strcmp(arg, "1") || !strcmp(arg, "z"))) {
        audio_out_amp(arg[0] == 'z' ? -1 : arg[0] == '1');
    } else if (!strcmp(cmd, "meta")) {
        meta_cmd(arg);
    } else if (!strcmp(cmd, "rule")) {
        rule_cmd(arg);
    } else if (!strcmp(cmd, "boot")) {
        boot_cmd(arg);
    } else if (desc_cmd(cmd, arg)) {
        // parsed
    } else if (!strcmp(cmd, "profile") && (!strcmp(arg, "nano") || !strcmp(arg, "gadget"))) {
        usbdesc_set_profile(arg[0] == 'n');
        log_line("CMD ok profile=%s (after reconnect)", arg);
    } else if (!strcmp(cmd, "onlyipod") && parse_onoff(arg, &on)) {
        usbdesc_set_only_ipod(on);
        log_line("CMD ok onlyipod=%d (after reconnect)", on);
    } else if (!strcmp(cmd, "hid") && (!strcmp(arg, "fs") || !strcmp(arg, "hs"))) {
        ipod_usb_set_hid_hs(arg[0] == 'h');
        log_line("CMD ok hid=%s (after reconnect)", arg);
    } else if (!strcmp(cmd, "lines") && parse_hexnum(arg, 0xFF, &v)) {
        pl_set_lines((uint8_t)v);
    } else if (!strcmp(cmd, "delay") && *arg) {
        v = strtoul(arg, NULL, 10);
        pl_set_delay((uint32_t)(v > 2000 ? 2000 : v));
        log_line("CMD ok delay=%lu ms (pl2303 mode)", (unsigned long)pl_get_delay());
    } else if (!strcmp(cmd, "vreg")) {
        char *sp = strchr(arg, ' ');
        if (!strcmp(arg, "clear")) {
            pl_clear_vregs();
            log_line("CMD ok vreg clear");
        } else if (sp && (*sp = 0, parse_hexnum(arg, 0xFFFF, &w)) && parse_hexnum(sp + 1, 0xFF, &v)) {
            log_line(pl_set_vreg((uint16_t)w, (uint8_t)v) ? "CMD ok vreg %04lX -> %02lX" : "CMD error: vreg - the table is full",
                     w, v);
        } else {
            log_line("CMD error: vreg <wValue hex> <byte hex> | vreg clear");
        }
    } else {
        log_line("CMD error: unknown command or parameter, see help");
    }
}

void console_task(void) {
    int c;
    while ((c = log_getc()) >= 0) {
        if (c == '\r' || c == '\n') {
            line[line_len] = 0;
            console_exec(line);
            line_len = 0;
        } else if (c == 0x08 || c == 0x7F) {
            if (line_len) line_len--;
        } else if (c >= 0x20 && c < 0x7F && line_len < CON_LINE_MAX) {
            line[line_len++] = (char)c;
        }
    }
}
