// The RSP span's bookkeeping (rsp_span_track.h). Pure C, host-tested.

#include "rsp_span_track.h"
#include <string.h>

// Keeps the compiler from moving a store across it: a mark is complete
// before the interrupt can see it counted
#define COMPILER_BARRIER() __asm__ volatile("" ::: "memory")

void rsp_span_track_init(RspSpanTrack *t, int32_t done) {
    memset(t, 0, sizeof(*t));
    // Every log entry names an id that was reached before: never a frame's
    for (int k = 0; k < RSP_SPAN_LOG; k++) t->log_id[k] = done;
    t->logged = done;
}

void rsp_span_track_reached(RspSpanTrack *t, int32_t reached, uint32_t now) {
    int32_t ahead = rsp_span_id_diff(reached, t->logged);
    if (ahead <= 0) return;
    // libdragon raises one interrupt per syncpoint, so this is normally one
    // id; ids passed while interrupts were off get the time they are seen at
    if (ahead > RSP_SPAN_LOG) ahead = RSP_SPAN_LOG;
    for (uint32_t id = (uint32_t)reached - (uint32_t)ahead + 1; ahead > 0; id++, ahead--) {
        const int k = (int)(id & (RSP_SPAN_LOG - 1));
        t->log_t[k] = now;
        COMPILER_BARRIER();
        t->log_id[k] = (int32_t)id;
    }
    t->logged = reached;
}

void rsp_span_track_submit(RspSpanTrack *t, int32_t start_id, int32_t end_id, uint32_t serial, uint32_t now) {
    if (t->head - t->tail >= RSP_SPAN_MARKS) {
        t->tail++;
        t->dropped++;
    }
    RspSpanMark *m = &t->mark[t->head & (RSP_SPAN_MARKS - 1)];
    m->start_id = start_id;
    m->end_id = end_id;
    m->serial = serial;
    m->t_submit = now;
    COMPILER_BARRIER();
    t->head++;
}

RspSpanPop rsp_span_track_pop(RspSpanTrack *t, int32_t done, RspSpanFrame *out) {
    if (t->tail == t->head) return RSP_SPAN_EMPTY;
    const RspSpanMark *m = &t->mark[t->tail & (RSP_SPAN_MARKS - 1)];
    if (rsp_span_id_diff(done, m->end_id) < 0) return RSP_SPAN_PENDING;
    const int ks = m->start_id & (RSP_SPAN_LOG - 1), ke = m->end_id & (RSP_SPAN_LOG - 1);
    const bool timed = t->log_id[ks] == m->start_id && t->log_id[ke] == m->end_id;
    if (timed) {
        out->serial = m->serial;
        out->t_submit = m->t_submit;
        out->t_start = t->log_t[ks];
        out->t_end = t->log_t[ke];
    }
    COMPILER_BARRIER();
    t->tail++;
    return timed ? RSP_SPAN_TIMED : RSP_SPAN_LOST;
}

bool rsp_span_track_in_span(const RspSpanTrack *t, int32_t done) {
    for (uint32_t i = t->tail; i != t->head; i++) {
        const RspSpanMark *m = &t->mark[i & (RSP_SPAN_MARKS - 1)];
        if (rsp_span_id_diff(done, m->start_id) >= 0 && rsp_span_id_diff(done, m->end_id) < 0) return true;
    }
    return false;
}

// ---- Windows ----

void rsp_span_window_reset(RspSpanWindow *w) {
    memset(w, 0, sizeof(*w));
}

void rsp_span_window_add(RspSpanWindow *w, const RspSpanFrame *f, uint32_t span_us, uint32_t lag_us) {
    if (w->n == 0) w->t_first_start = f->t_start;
    w->t_last_end = f->t_end;
    w->us[w->n & (RSP_SPAN_WINDOW - 1)] = (uint16_t)(span_us > 0xFFFF ? 0xFFFF : span_us);
    w->n++;
    w->sum_us += span_us;
    w->lag_sum_us += lag_us;
}

void rsp_span_window_summary(const RspSpanWindow *w, uint32_t wall_us, RspSpanSummary *out) {
    memset(out, 0, sizeof(*out));
    out->n = w->n;
    out->lost = w->lost;
    if (w->n == 0) return;
    out->avg_us = (uint32_t)((w->sum_us + w->n / 2) / w->n);
    out->lag_avg_us = (uint32_t)((w->lag_sum_us + w->n / 2) / w->n);
    // The 99th percentile as frametime.c takes it: in descending order, the
    // value at index n / 100; with at most RSP_SPAN_WINDOW spans that is one
    // of the top three, kept here without sorting
    const uint32_t have = w->n < RSP_SPAN_WINDOW ? w->n : RSP_SPAN_WINDOW;
    const uint32_t k = have / 100;              // 0..2
    uint32_t top[3] = {0, 0, 0};
    for (uint32_t i = 0; i < have; i++) {
        uint32_t v = w->us[i];
        for (uint32_t j = 0; j <= k; j++) {
            if (v > top[j]) {
                const uint32_t moved = top[j];
                top[j] = v;
                v = moved;
            }
        }
    }
    out->max_us = top[0];
    out->p99_us = top[k];
    out->busy_permille = wall_us ? (uint32_t)((w->sum_us * 1000u + wall_us / 2) / wall_us) : 0;
}

// ---- The sampler ----

// The RDP has work while its pipeline runs, while it loads TMEM (a load
// handed over last, with nothing behind it, may leave the pipeline idle),
// while it has commands left before DP_END, or while a second buffer waits
// (the probe's test, profiler.c, plus the load and the pending buffer)
static bool rdp_work(uint32_t dp_status, uint32_t dp_current, uint32_t dp_end) {
    return (dp_status & (RSP_SPAN_DP_TMEM_BUSY | RSP_SPAN_DP_PIPE_BUSY | RSP_SPAN_DP_END_VALID)) ||
           (dp_current & 0xFFFFFF) != (dp_end & 0xFFFFFF);
}

RspSampleClass rsp_span_classify(uint32_t sp_status, uint32_t dp_status, uint32_t dp_current, uint32_t dp_end) {
    // A high-priority sequence open is the mixer's time, halted or not: the
    // RSP halts in it when it has caught up with the CPU still writing the job
    if (sp_status & RSP_SPAN_SP_SIG_HIGHPRI) return RSP_SAMPLE_AUDIO;
    if (sp_status & RSP_SPAN_SP_HALTED) return RSP_SAMPLE_IDLE;
    return rdp_work(dp_status, dp_current, dp_end) ? RSP_SAMPLE_WITH_RDP : RSP_SAMPLE_ALONE;
}

void rsp_span_sampler_count(RspSamplerCounts *c, bool in_span, uint32_t sp_status, uint32_t dp_status,
                            uint32_t dp_current, uint32_t dp_end) {
    const RspSampleClass k = rsp_span_classify(sp_status, dp_status, dp_current, dp_end);
    c->samples++;
    if (in_span) {
        c->in_span[k]++;
        if (k == RSP_SAMPLE_ALONE || k == RSP_SAMPLE_WITH_RDP) {
            if (dp_status & RSP_SPAN_DP_END_VALID) c->rdp_full++;
            if (sp_status & RSP_SPAN_SP_SIG_SYNCFULL) c->syncfull_pending++;
        }
    } else {
        c->outside[k]++;
    }
    if (rdp_work(dp_status, dp_current, dp_end)) c->rdp_busy++;
}
