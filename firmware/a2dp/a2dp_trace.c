// Diagnostics of the codec choice: AVDTP signaling in the log (command trace).
#include "a2dp_internal.h"

#include <stdarg.h>
#include <stdio.h>

#include "log.h"

static bool trace_on = false;  // codec selection diagnostics: print AVDTP signaling (trace on|off command)

// HCI packet receiver: from ACL packets we select AVDTP signaling (dynamic L2CAP channel, header: transaction, packet type, type
// messages, then the signal number 1..0x0D) and print to the log. RTP media packets are filtered out by signal number and length.
static void trace_reset(void) {}
static void trace_message(int level, const char *format, va_list argptr) { (void)level; (void)format; (void)argptr; }
static void trace_packet(uint8_t packet_type, uint8_t in, uint8_t *p, uint16_t len) {
    if (!trace_on || packet_type != HCI_ACL_DATA_PACKET || len < 10) return;
    uint16_t cid = (uint16_t)(p[6] | (p[7] << 8));
    if (cid < 0x40) return;
    const uint8_t *d = p + 8;
    uint16_t dl = (uint16_t)(len - 8);
    if (dl < 2 || dl > 56) return;
    uint8_t sig = d[1] & 0x3F;
    if (sig < 1 || sig > 0x0D) return;
    static const char *mt[] = {"request", "?", "reply", "refusal"};
    char hex[3 * 28 + 1];
    uint16_t n = dl > 28 ? 28 : dl, o = 0;
    for (uint16_t i = 0; i < n; i++) o += (uint16_t)snprintf(hex + o, sizeof(hex) - o, "%02X ", d[i]);
    log_line("TRACE AVDTP %s cid=0x%04X %s signal=%u: %s", in ? "from-phone" : "to-phone", cid, mt[d[0] & 3], sig, hex);
}
const hci_dump_t trace_impl = {.reset = trace_reset, .log_packet = trace_packet, .log_message = trace_message};
void a2dp_set_trace(bool on) { trace_on = on; }
