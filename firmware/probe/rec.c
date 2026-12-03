#include "rec.h"

#include <stdio.h>
#include <string.h>

#include "hardware/irq.h"
#include "hardware/timer.h"
#include "hardware/watchdog.h"
#include "log.h"
#include "pico/time.h"

#ifndef REC_DEFAULT
#define REC_DEFAULT 0  // 0: off (turned on by “rec on” or the startup script); 1: on from boot
#endif

#define REC_MAGIC 0x52454332u  // 'REC2'
#define REC_TEXT 4096u
#define REC_MARKS 32u
#define REC_PCS 16u

typedef struct {
    uint32_t magic;
    uint32_t was_on;                      // recording was turned on
    uint32_t uptime_ms;                   // the last update from the timer interrupt (the moment of failure)
    uint32_t stream_ms;                   // start time of the last stream (0 — none)
    uint32_t pkts;                        // AAC frames since the start of the stream
    uint32_t pkt_size, pkt_ms;            // last frame given to the decoder
    uint8_t pkt_head[16];
    uint32_t mark_n, mark_id[REC_MARKS], mark_t[REC_MARKS];
    uint32_t pc_n, pc[REC_PCS], lr[REC_PCS];  // sampling of the command address once per 1 ms
    uint32_t fault, f_pc, f_lr, f_sp, f_psr, f_cfsr, f_hfsr, f_mmfar, f_bfar;
    uint32_t text_n;                      // total bytes written to the text
    char text[REC_TEXT];
} rec_t;

static rec_t R __attribute__((section(".uninitialized_data.rec")));
static rec_t prev;  // snapshot of the previous launch (ordinary memory)
static bool have_prev, on;
static int alarm_num = -1;

// Hardware failure: save registers and restart immediately
void rec_fault_c(uint32_t *sp) {
    R.fault = 1;
    R.f_sp = (uint32_t)sp;
    R.f_pc = sp[6];
    R.f_lr = sp[5];
    R.f_psr = sp[7];
    R.f_cfsr = *(volatile uint32_t *)0xE000ED28u;
    R.f_hfsr = *(volatile uint32_t *)0xE000ED2Cu;
    R.f_mmfar = *(volatile uint32_t *)0xE000ED34u;
    R.f_bfar = *(volatile uint32_t *)0xE000ED38u;
    watchdog_reboot(0, 0, 0);
    for (;;) {
    }
}

void __attribute__((naked)) isr_hardfault(void) {
    __asm volatile(
        "tst lr, #4\n"
        "ite eq\n"
        "mrseq r0, msp\n"
        "mrsne r0, psp\n"
        "b rec_fault_c\n");
}

// Sampling the address of the command once in 1 ms (will show exactly where the program hung)
void rec_irq_c(uint32_t *sp) {
    timer_hw->intr = 1u << (uint)alarm_num;
    timer_hw->alarm[alarm_num] = timer_hw->timerawl + 1000u;
    R.uptime_ms = (uint32_t)(time_us_64() / 1000u);
    uint32_t i = R.pc_n % REC_PCS;
    R.pc[i] = sp[6];
    R.lr[i] = sp[5];
    R.pc_n++;
}

static void __attribute__((naked)) rec_irq(void) {
    __asm volatile(
        "tst lr, #4\n"
        "ite eq\n"
        "mrseq r0, msp\n"
        "mrsne r0, psp\n"
        "b rec_irq_c\n");
}

void rec_enable(bool enable) {
    if (enable == on) return;
    if (enable) {
        if (alarm_num < 0) alarm_num = hardware_alarm_claim_unused(true);
        R.was_on = 1;
        on = true;
        uint irq = TIMER0_IRQ_0 + (uint)alarm_num;
        irq_set_exclusive_handler(irq, rec_irq);
        irq_set_priority(irq, 0);  // highest: will interrupt also a hung handler of another interrupt
        hw_set_bits(&timer_hw->inte, 1u << (uint)alarm_num);
        irq_set_enabled(irq, true);
        timer_hw->alarm[alarm_num] = timer_hw->timerawl + 1000u;
    } else {
        on = false;
        R.was_on = 0;
        if (alarm_num >= 0) {
            hw_clear_bits(&timer_hw->inte, 1u << (uint)alarm_num);
            irq_set_enabled(TIMER0_IRQ_0 + (uint)alarm_num, false);
        }
    }
}

bool rec_enabled(void) { return on; }

void rec_text(const char *s, uint32_t n) {
    if (!on) return;
    uint32_t w = R.text_n;
    for (uint32_t i = 0; i < n; i++) R.text[(w + i) % REC_TEXT] = s[i];
    R.text_n = w + n;
}

void rec_mark(uint32_t id) {
    if (!on) return;
    uint32_t i = R.mark_n % REC_MARKS;
    R.mark_id[i] = id;
    R.mark_t[i] = time_us_32();
    R.mark_n++;
}

void rec_pkt(uint32_t size, const uint8_t *head) {
    if (!on) return;
    R.pkt_size = size;
    R.pkt_ms = (uint32_t)(time_us_64() / 1000u);
    memset(R.pkt_head, 0, sizeof R.pkt_head);
    memcpy(R.pkt_head, head, size < sizeof R.pkt_head ? size : sizeof R.pkt_head);
    R.pkts++;
}

void rec_stream_start(void) {
    if (!on) return;
    R.stream_ms = (uint32_t)(time_us_64() / 1000u);
    R.pkts = 0;
}

static void print_report(const rec_t *p, const char *title) {
    log_line("REC ===== %s: recording was %s; uptime at failure %lu ms =====", title, p->was_on ? "enabled" : "switched off",
             (unsigned long)p->uptime_ms);
    if (!p->was_on) return;
    log_line("REC stream started at %lu ms (%lu ms before the failure), frames: %lu", (unsigned long)p->stream_ms,
             p->stream_ms ? (unsigned long)(p->uptime_ms - p->stream_ms) : 0ul, (unsigned long)p->pkts);
    log_line("REC last frame to decoder: %lu bytes at %lu ms; first 16 bytes: %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X",
             (unsigned long)p->pkt_size, (unsigned long)p->pkt_ms, p->pkt_head[0], p->pkt_head[1], p->pkt_head[2], p->pkt_head[3],
             p->pkt_head[4], p->pkt_head[5], p->pkt_head[6], p->pkt_head[7], p->pkt_head[8], p->pkt_head[9], p->pkt_head[10],
             p->pkt_head[11], p->pkt_head[12], p->pkt_head[13], p->pkt_head[14], p->pkt_head[15]);
    if (p->fault)
        log_line("REC Hardware failure: PC=0x%08lX LR=0x%08lX SP=0x%08lX PSR=0x%08lX CFSR=0x%08lX HFSR=0x%08lX MMFAR=0x%08lX BFAR=0x%08lX",
                 (unsigned long)p->f_pc, (unsigned long)p->f_lr, (unsigned long)p->f_sp, (unsigned long)p->f_psr,
                 (unsigned long)p->f_cfsr, (unsigned long)p->f_hfsr, (unsigned long)p->f_mmfar, (unsigned long)p->f_bfar);
    else
        log_line("REC: no hardware failure: this is a hang or a watchdog reset");
    {   // tags and PC, one line each (the report must fit into the 4 KB of log history)
        uint32_t cnt = p->mark_n < 12 ? p->mark_n : 12;
        char b[260];
        int len = 0;
        if (cnt) {
            uint32_t last = p->mark_t[(p->mark_n - 1) % REC_MARKS];
            for (uint32_t k = 0; k < cnt; k++) {
                uint32_t idx = (p->mark_n - cnt + k) % REC_MARKS;
                len += snprintf(b + len, sizeof b - (size_t)len, "%lX@-%lu ", (unsigned long)p->mark_id[idx], (unsigned long)(last - p->mark_t[idx]));
            }
        }
        log_line("REC last marks (code @us to the last): %s", len ? b : "no");
        uint32_t pc_cnt = p->pc_n < 8 ? p->pc_n : 8;
        len = 0;
        for (uint32_t j = 0; j < pc_cnt; j++) {
            uint32_t idx = (p->pc_n - pc_cnt + j) % REC_PCS;
            len += snprintf(b + len, sizeof b - (size_t)len, "%lX ", (unsigned long)p->pc[idx]);
        }
        log_line("REC PC samples (old → new): %s", pc_cnt ? b : "no");
    }
    // log text tail: last lines before the crash (including those that did not get out over Bluetooth)
    uint32_t n = p->text_n < REC_TEXT ? p->text_n : REC_TEXT;
    uint32_t start = p->text_n - n;
    char line[160];
    uint32_t ll = 0, shown = 0, lines_total = 0;
    for (uint32_t i = start; i < start + n; i++)
        if (p->text[i % REC_TEXT] == '\n') lines_total++;
    uint32_t skip = lines_total > 10 ? lines_total - 10 : 0, seen = 0;
    for (uint32_t i = start; i < start + n; i++) {
        char c = p->text[i % REC_TEXT];
        if (c == '\n') {
            line[ll] = 0;
            if (seen++ >= skip) {
                log_line("REC T| %s", line);
                shown++;
            }
            ll = 0;
        } else if (c != '\r' && ll < sizeof line - 1) {
            line[ll++] = c;
        }
    }
    log_line("REC ===== end of report, log lines shown by %lu =====", (unsigned long)shown);
}

void rec_report(void) {
    log_line("REC state: recording %s; frames in stream %lu; tags %lu; samples %lu", on ? "enabled" : "switched off", (unsigned long)R.pkts,
             (unsigned long)R.mark_n, (unsigned long)R.pc_n);
    if (have_prev)
        print_report(&prev, "Previous launch (watchdog reset or failure)");
    else
        log_line("REC: no data about the previous launch (power was cycled or the recorder was off)");
}

void rec_test(const char *what) {
    if (!on) {
        log_line("REC Test: Recorder turned off, first \"rec on\"");
        return;
    }
    if (!strcmp(what, "fault")) {
        log_line("REC Test: Intentional hardware failure (read at wrong 0x00015006 address), Pico will reboot");
        rec_mark(0x998);
        __asm volatile("" ::: "memory");
        volatile uint32_t *p = (volatile uint32_t *)0x00015006u;
        (void)*p;
    } else if (!strcmp(what, "hang")) {
        log_line("REC Test: intentional hang (endless loop), watchdog reset in ~3 s");
        rec_mark(0x999);
        __asm volatile("" ::: "memory");  // otherwise the compiler discards the label record as “dead” before the infinite loop
        for (;;) {
        }
    } else {
        log_line("REC Test: unknown test \"%s\" (fault | hang)", what);
    }
}

void rec_init(bool wd_reset) {
    bool valid = R.magic == REC_MAGIC;
    have_prev = false;
    if (valid && wd_reset) {
        prev = R;
        have_prev = true;
    }
    memset(&R, 0, sizeof R);
    R.magic = REC_MAGIC;
    on = false;
    if (have_prev)
        print_report(&prev, "Previous launch (watchdog reset or failure)");
    else if (wd_reset)
        log_line("REC reset by watchdog timer, but recorder data is invalid (0x%08lX magic): RAM did not survive", 0ul);
    rec_enable(REC_DEFAULT != 0);
}
