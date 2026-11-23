#include "bootcfg.h"

#include <string.h>

bool bootcfg_add(bootcfg_t *c, const char *text) {
    size_t n = strlen(text);
    if (c->n >= BOOT_LINES_MAX || n == 0 || n > BOOT_LINE_MAX || strchr(text, '\n')) return false;
    memcpy(c->line[c->n], text, n + 1);
    c->n++;
    return true;
}

bool bootcfg_del(bootcfg_t *c, int index) {
    if (index < 0 || index >= c->n) return false;
    memmove(c->line[index], c->line[index + 1], (size_t)(c->n - index - 1) * sizeof(c->line[0]));
    c->n--;
    return true;
}

uint32_t bootcfg_crc32(const uint8_t *d, size_t n) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        crc ^= d[i];
        for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

#define HDR 12

size_t bootcfg_pack(const bootcfg_t *c, uint8_t *buf, size_t size) {
    if (size < HDR) return 0;
    size_t len = 0;
    for (int i = 0; i < c->n; i++) {
        size_t l = strlen(c->line[i]);
        if (HDR + len + l + 1 > size) return 0;
        memcpy(buf + HDR + len, c->line[i], l);
        len += l;
        buf[HDR + len++] = '\n';
    }
    memcpy(buf, "PRB1", 4);
    buf[4] = (uint8_t)c->n;
    buf[5] = (uint8_t)(c->n >> 8);
    buf[6] = (uint8_t)len;
    buf[7] = (uint8_t)(len >> 8);
    uint32_t crc = bootcfg_crc32(buf + HDR, len);
    for (int k = 0; k < 4; k++) buf[8 + k] = (uint8_t)(crc >> (8 * k));
    return HDR + len;
}

bool bootcfg_unpack(const uint8_t *buf, size_t size, bootcfg_t *c) {
    c->n = 0;
    if (size < HDR || memcmp(buf, "PRB1", 4) != 0) return false;
    int n = buf[4] | buf[5] << 8;
    size_t len = (size_t)(buf[6] | buf[7] << 8);
    uint32_t crc = (uint32_t)buf[8] | (uint32_t)buf[9] << 8 | (uint32_t)buf[10] << 16 | (uint32_t)buf[11] << 24;
    if (n > BOOT_LINES_MAX || HDR + len > size || bootcfg_crc32(buf + HDR, len) != crc) return false;
    const uint8_t *p = buf + HDR, *end = p + len;
    while (p < end) {
        const uint8_t *nl = memchr(p, '\n', (size_t)(end - p));
        if (!nl) return false;
        size_t l = (size_t)(nl - p);
        if (l == 0 || l > BOOT_LINE_MAX || c->n >= BOOT_LINES_MAX) return false;
        memcpy(c->line[c->n], p, l);
        c->line[c->n][l] = 0;
        c->n++;
        p = nl + 1;
    }
    return c->n == n;
}
