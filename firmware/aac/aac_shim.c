// Thin layer instead of the rest of libavcodec/libavutil for the AAC decoder from FFmpeg: only what the decoder needs.
#include <errno.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "libavcodec/aac/aacdec.h"
#include "libavcodec/aacsbr.h"
#include "libavcodec/adts_header.h"
#include "libavcodec/avcodec.h"
#include "libavcodec/packet.h"
#include "libavutil/channel_layout.h"
#include "libavutil/error.h"
#include "libavutil/frame.h"
#include "libavutil/internal.h"
#include "libavutil/log.h"
#include "libavutil/tx_priv.h"

#include "aac_dec_priv.h"
#include "aac_dec.h"

void av_log(void *avcl, int level, const char *fmt, ...) { (void)avcl; (void)level; (void)fmt; }
const char *av_default_item_name(void *ptr) { (void)ptr; return "aac"; }
void avpriv_report_missing_feature(void *avc, const char *msg, ...) { (void)avc; (void)msg; }
void avpriv_request_sample(void *avc, const char *msg, ...) { (void)avc; (void)msg; }

size_t av_strlcpy(char *dst, const char *src, size_t size) {
    size_t n = strlen(src);
    if (size) {
        size_t c = n >= size ? size - 1 : n;
        memcpy(dst, src, c);
        dst[c] = 0;
    }
    return n;
}

// Output frame buffer — static (decoder asks for 2048 samples per channel: margin for SBR; 2 channels, int32): no memory allocation per frame
static int32_t pcm32[2][2048];

int ff_get_buffer(AVCodecContext *avctx, AVFrame *frame, int flags) {
    (void)flags;
    aac_dec_mark(0x110);
    int ch = avctx->ch_layout.nb_channels;
    if (frame->nb_samples > 2048 || ch > 2) {
#ifdef AAC_SHIM_DEBUG
        { AACDecContext *ac = avctx->priv_data; fprintf(stderr, "ff_get_buffer: nb_samples=%d ch=%d sbr=%d ps=%d obj=%d frame_length_short=%d\n", frame->nb_samples, ch, ac->oc[1].m4ac.sbr, ac->oc[1].m4ac.ps, ac->oc[1].m4ac.object_type, 0); }
#endif
        return AVERROR(EINVAL);
    }
    frame->extended_data = frame->data;
    for (int c = 0; c < ch; c++) frame->data[c] = (uint8_t *)pcm32[c];
    frame->linesize[0] = frame->nb_samples * 4;
    return 0;
}
void av_frame_unref(AVFrame *f) { (void)f; }
uint8_t *av_packet_get_side_data(const AVPacket *p, enum AVPacketSideDataType t, size_t *sz) {
    (void)p; (void)t;
    if (sz) *sz = 0;
    return NULL;
}
int av_get_cpu_flags(void) { return 0; }
int64_t av_gettime(void) { return 0; }

int av_channel_layout_compare(const AVChannelLayout *a, const AVChannelLayout *b) {
    return !(a->nb_channels == b->nb_channels && a->order == b->order && a->u.mask == b->u.mask);
}
int av_channel_layout_copy(AVChannelLayout *d, const AVChannelLayout *s) { *d = *s; return 0; }
int av_channel_layout_from_mask(AVChannelLayout *l, uint64_t mask) {
    memset(l, 0, sizeof *l);
    l->order = AV_CHANNEL_ORDER_NATIVE;
    l->u.mask = mask;
    l->nb_channels = __builtin_popcountll(mask);
    return 0;
}
void av_channel_layout_uninit(AVChannelLayout *l) { (void)l; }

// SBR/PS (HE-AAC) is not needed: iPhone sends AAC-LC. All you need is the function: select the channel element.
static uint32_t heap_used;
uint32_t aac_shim_heap_bytes(void) { return heap_used; }
void ff_aac_sbr_init_fixed(void) {}
int ff_aac_sbr_ctx_alloc_init_fixed(AACDecContext *ac, ChannelElement **che, int id_aac) {
    (void)ac; (void)id_aac;
    aac_dec_mark(0x111);
    *che = calloc(1, sizeof(ChannelElement));
    if (*che) heap_used += sizeof(ChannelElement);
    return *che ? 0 : AVERROR(ENOMEM);
}
// The channel element is released by FFmpeg itself (av_freep after sbr_ctx_close): here free() gave a double free and heap corruption.
void ff_aac_sbr_ctx_close_fixed(ChannelElement *che) {
    if (che) heap_used -= sizeof(ChannelElement);
}
int ff_aac_sbr_decode_extension_fixed(AACDecContext *ac, ChannelElement *che, GetBitContext *gb, int crc, int cnt, int id_aac,
                                      int fl960) {
    (void)ac; (void)che; (void)gb; (void)crc; (void)cnt; (void)id_aac; (void)fl960;
    return cnt;
}
void ff_aac_sbr_apply_fixed(AACDecContext *ac, ChannelElement *che, int id_aac, int fl960, void *L, void *R) {
    (void)ac; (void)che; (void)id_aac; (void)fl960; (void)L; (void)R;
}
void ff_ps_init_common(void) {}
int ff_adts_header_parse(struct GetBitContext *gbc, AACADTSHeaderInfo *hdr) { (void)gbc; (void)hdr; return -1; }

// Only int32 (integer MDCT) is required from the transformation module.
const FFTXCodelet *const ff_tx_codelet_list_float_c[] = {NULL};
const FFTXCodelet *const ff_tx_codelet_list_double_c[] = {NULL};
