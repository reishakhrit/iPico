// Mac test: ADTS (afconvert) → RTP+LATM as from the A2DP source → aac_latm_from_rtp → aac_dec → s16le.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aac_dec.h"
#include "aac_latm.h"

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s in.aac out.raw\n", argv[0]); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 2;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = calloc(1, (size_t)n + 64);
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) return 1;
    fclose(f);
    static const uint32_t rates[] = {96000,88200,64000,48000,44100,32000,24000,22050,16000,12000,11025,8000,7350};
    int sri = (buf[2] >> 2) & 15, ch = ((buf[2] & 1) << 2) | (buf[3] >> 6);
    if (!aac_dec_init(rates[sri], ch)) { fprintf(stderr, "init failed \n"); return 1; }
    FILE *o = fopen(argv[2], "wb");
    static uint8_t rtp[4096];
    static int16_t pcm[1024 * 2];
    long pos = 0; int frames = 0, bad = 0, wrap_bad = 0; long total = 0;
    while (pos + 7 <= n) {
        int len = ((buf[pos + 3] & 3) << 11) | (buf[pos + 4] << 3) | (buf[pos + 5] >> 5);
        int hdr = (buf[pos + 1] & 1) ? 7 : 9;
        if (len < hdr || pos + len > n) break;
        uint32_t plen = aac_latm_wrap_for_test(buf + pos + hdr, (uint32_t)(len - hdr), rtp);
        const uint8_t *raw; uint32_t rlen;
        if (!aac_latm_from_rtp(rtp, plen, &raw, &rlen) || rlen != (uint32_t)(len - hdr) || memcmp(raw, buf + pos + hdr, rlen)) wrap_bad++;
        else {
            int k = aac_dec_decode(raw, rlen, pcm, 1024);
            if (k < 0) { if (!bad) fprintf(stderr, "first decoder error: %d\n", k); bad++; }
            else { fwrite(pcm, 4, (size_t)k, o); total += k; }
        }
        frames++; pos += len;
    }
    fclose(o);
    fprintf(stderr, "frames: %d, decoder errors: %d, LATM packing errors: %d, samples per channel: %ld, decoder memory: %u bytes\n",
            frames, bad, wrap_bad, total, aac_dec_heap_bytes());
    return (bad || wrap_bad) ? 1 : 0;
}
