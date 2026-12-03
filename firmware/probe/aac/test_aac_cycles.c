// Test on Mac under ASan: series of cycles “start decoder → decode → close” (as on each stop or reconnect of the A2DP stream).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aac_dec.h"
#include "aac_latm.h"

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s in.aac cycles\n", argv[0]); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 2;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = calloc(1, (size_t)n + 64);
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) return 1;
    fclose(f);
    int cycles = atoi(argv[2]);
    int fuzz = argc > 3;
    if (fuzz) srand((unsigned)atoi(argv[3]));
    static const uint32_t rates[] = {96000,88200,64000,48000,44100,32000,24000,22050,16000,12000,11025,8000,7350};
    int sri = (buf[2] >> 2) & 15, ch = ((buf[2] & 1) << 2) | (buf[3] >> 6);
    static uint8_t rtp[4096];
    static int16_t pcm[1024 * 2];
    long frames_total = 0;
    for (int c = 0; c < cycles; c++) {
        if (!aac_dec_init(rates[sri], ch)) { fprintf(stderr, "cycle %d: init failed\n", c); return 1; }
        long pos = 0; int frames = 0;
        while (pos + 7 <= n && frames < (fuzz ? 400 : 60)) {  // The first 60 frames of each cycle
            int len = ((buf[pos + 3] & 3) << 11) | (buf[pos + 4] << 3) | (buf[pos + 5] >> 5);
            int hdr = (buf[pos + 1] & 1) ? 7 : 9;
            if (len < hdr || pos + len > n) break;
            uint32_t plen = aac_latm_wrap_for_test(buf + pos + hdr, (uint32_t)(len - hdr), rtp);
            const uint8_t *raw; uint32_t rlen;
            if (aac_latm_from_rtp(rtp, plen, &raw, &rlen)) {
                if (fuzz) {  // frame corruption: several random bytes and a random truncated length (as after losses over the air)
                    static uint8_t tmp[2112];
                    memcpy(tmp, raw, rlen);
                    int k = 1 + rand() % 6;
                    for (int q = 0; q < k; q++) tmp[rand() % rlen] ^= (uint8_t)(1 + rand() % 255);
                    uint32_t l2 = (rand() % 5 == 0) ? 1 + (uint32_t)rand() % rlen : rlen;
                    aac_dec_decode(tmp, l2, pcm, 1024);
                } else {
                    aac_dec_decode(raw, rlen, pcm, 1024);
                }
            }
            frames++; pos += len;
        }
        frames_total += frames;
        aac_dec_close();
    }
    fprintf(stderr, "cycles %d, frames %ld: no memory errors\n", cycles, frames_total);
    return 0;
}
