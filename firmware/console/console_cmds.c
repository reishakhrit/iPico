// Commands with their own parameters: rule, the descriptors (vid, pid, bcd, bcdusb, serial, str) and meta.
#include "console_internal.h"

#include <stdlib.h>
#include <string.h>

#include "ext.h"
#include "log.h"
#include "pl2303.h"
#include "rules.h"
#include "usb_descriptors.h"
#include "usbmode.h"

#define DEFAULT_SERIAL "0123456789abcdef0123456789abcdef01234567"  // 40 characters, like the UDID of iPhone

void rule_cmd(char *arg) {
    char out[RULES_TEXT_MAX + 48];
    if (!strcmp(arg, "list")) {
        if (!rules_count()) log_line("RULE: no rules");
        for (int i = 0; i < rules_count(); i++)
            if (rules_format(i, out, sizeof(out))) log_line("RULE %s", out);
    } else if (!strcmp(arg, "clear")) {
        rules_clear();
        log_line("CMD ok rules removed");
    } else if (!strncmp(arg, "del ", 4)) {
        log_line(rules_del(atoi(arg + 4)) ? "CMD ok rule deleted" : "CMD error: There is no such rule");
    } else {
        char err[96];
        int i = rules_add(arg, err, sizeof(err));
        if (i < 0) log_line("CMD error: rule: %s", err);
        else log_line("CMD ok rule %d", i);
    }
}

// Descriptor commands, common in meaning, but each mode has its own.
bool desc_cmd(const char *cmd, char *arg) {
    bool pl = usbmode_get() == USBMODE_PL2303;  // in combo, descriptors — iPod
    unsigned long v;
    if (!strcmp(cmd, "pid") || !strcmp(cmd, "bcd") || !strcmp(cmd, "vid") || !strcmp(cmd, "bcdusb")) {
        if (!parse_hexnum(arg, 0xFFFF, &v)) {
            log_line("CMD error: %s <hex>", cmd);
            return true;
        }
        if (pl) {
            uint16_t vid, pid, bcd, bcdusb;
            pl_get_ids(&vid, &pid, &bcd, &bcdusb);
            if (!strcmp(cmd, "vid")) vid = (uint16_t)v;
            else if (!strcmp(cmd, "pid")) pid = (uint16_t)v;
            else if (!strcmp(cmd, "bcd")) bcd = (uint16_t)v;
            else bcdusb = (uint16_t)v;
            pl_set_ids(vid, pid, bcd, bcdusb);
        } else {
            uint16_t pid = usbdesc_get_pid(), bcd = usbdesc_get_bcd();
            uint16_t vid = usbdesc_get_vid(), bcdusb = usbdesc_get_bcdusb();
            if (!strcmp(cmd, "vid")) vid = (uint16_t)v;
            else if (!strcmp(cmd, "pid")) pid = (uint16_t)v;
            else if (!strcmp(cmd, "bcd")) bcd = (uint16_t)v;
            else bcdusb = (uint16_t)v;
            usbdesc_set_ids(pid, bcd);
            usbdesc_set_vid(vid, bcdusb);
        }
        log_line("CMD ok %s=%04lX (after reconnect)", cmd, v);
        return true;
    }
    if (!strcmp(cmd, "serial")) {
        const char *s = !strcmp(arg, "on") ? DEFAULT_SERIAL : !strcmp(arg, "off") ? "" : arg;
        if (pl) pl_set_string(3, s);
        else usbdesc_set_serial(s);
        log_line("CMD ok serial=\"%s\" (after reconnect)", s);
        return true;
    }
    if (!strcmp(cmd, "str")) {
        char *text = strchr(arg, ' ');
        int idx = atoi(arg);
        bool ok = text && (pl ? pl_set_string((uint8_t)idx, text + 1) : usbdesc_set_string((uint8_t)idx, text + 1));
        if (ok) log_line("CMD ok str[%d]=\"%s\" (after reconnect)", idx, text + 1);
        else log_line("CMD error: str <n> <text> (ipod 1..5, pl2303 1..3)");
        return true;
    }
    return false;
}

// meta title|artist|album|genre <text> | meta len|pos <ms> | meta state play|pause|stop | meta track <n> [total]
void meta_cmd(char *arg) {
    char *val = strchr(arg, ' ');
    if (!val) {
        log_line("META \"%s\" / \"%s\" / \"%s\" len=%lu pos=%lu state=%u track=%lu/%lu notify=%d ext=%d",
                 ext_player.title, ext_player.artist, ext_player.album, (unsigned long)ext_player.len_ms,
                 (unsigned long)ext_player.pos_ms, ext_player.state, (unsigned long)ext_player.index,
                 (unsigned long)ext_player.total, ext_player.notify, ext_player.ext_mode);
        return;
    }
    *val++ = 0;
    if (!strcmp(arg, "title")) ext_set_text('t', val);
    else if (!strcmp(arg, "artist")) ext_set_text('a', val);
    else if (!strcmp(arg, "album")) ext_set_text('l', val);
    else if (!strcmp(arg, "genre")) ext_set_text('g', val);
    else if (!strcmp(arg, "len")) ext_set_len((uint32_t)strtoul(val, NULL, 10));
    else if (!strcmp(arg, "pos")) ext_set_pos((uint32_t)strtoul(val, NULL, 10));
    else if (!strcmp(arg, "state")) {
        uint8_t st = !strcmp(val, "play") ? 1 : !strcmp(val, "pause") ? 2 : 0;
        ext_set_state(usbmode_iap(), st);
    } else if (!strcmp(arg, "track")) {
        char *end;
        unsigned long idx = strtoul(val, &end, 10);
        unsigned long tot = strtoul(end, NULL, 10);
        ext_set_track(usbmode_iap(), (uint32_t)idx, (uint32_t)tot);
    } else {
        log_line("CMD error: meta title|artist|album|genre <text> | len|pos <ms> | state play|pause|stop | track <n> [total]");
        return;
    }
    if (!log_get_quiet()) log_line("CMD ok meta %s", arg);
}
