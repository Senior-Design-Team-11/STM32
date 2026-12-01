/*
 * ctrlf_simcap: write a simulated capture file, in the same format the
 * firmware's RAM capture produces. For testing the replay/plot tools (and the
 * DSP) without hardware.
 *
 *   ctrlf_simcap out.bin [--range M] [--amp V] [--noise V] [--clock FRAC]
 *                        [--sweeps N] [--seed N] [--sys-ns N]
 *                        [--hops N --pairs P]
 *
 *   --range   tag distance in m (default 3)
 *   --amp     tag I/Q step at the ADC, volts (default 5e-3)
 *   --noise   noise RMS per sample, volts (default 0.5e-3)
 *   --clock   tag clock error, e.g. -0.02 = 2% slow (default 0)
 *   --sweeps  how many 50-channel sweeps (default 1)
 *   --sys-ns  delay inside the scanner, ns (default 50)
 *   --fs      ADC sample rate, S/s (default CTRLF_ADC_RATE_HZ; the board uses SCANNER_HW_ADC_RATE_HZ)
 *   --hops / --pairs   shape the sweep like the firmware's `sweep` command: N channels
 *             spread evenly over 0..49, in order, P samples each, no settle
 *             (default: all 50 channels shuffled, 10 ms each)
 *
 * One record per channel (settle + measure time, 10 ms of raw samples),
 * channels in shuffled hop order, HOP_START on every record, SWEEP_START on
 * the first of each sweep.
 */
#include "capture.h"
#include "ctrlf_params.h"
#include "sim_signal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int16_t si[20000], sq[20000], iq[40000];

int main(int argc, char **argv)
{
    const char *out = NULL;
    sim_cfg_t base;
    sim_default_cfg(&base);
    uint32_t sweeps = 1, seed = 1, hops = 0, pairs = 0;
    for (int a = 1; a < argc; a++) {
        const bool more = a + 1 < argc;
        if (!strcmp(argv[a], "--range") && more) base.range_m = atof(argv[++a]);
        else if (!strcmp(argv[a], "--amp") && more) base.tag_amp_v = atof(argv[++a]);
        else if (!strcmp(argv[a], "--noise") && more) base.noise_rms_v = atof(argv[++a]);
        else if (!strcmp(argv[a], "--clock") && more) base.pilot_hz *= 1.0 + atof(argv[++a]);
        else if (!strcmp(argv[a], "--sweeps") && more) sweeps = (uint32_t)atoi(argv[++a]);
        else if (!strcmp(argv[a], "--seed") && more) seed = (uint32_t)atoi(argv[++a]);
        else if (!strcmp(argv[a], "--sys-ns") && more) base.sys_delay_s = atof(argv[++a]) * 1e-9;
        else if (!strcmp(argv[a], "--hops") && more) hops = (uint32_t)atoi(argv[++a]);
        else if (!strcmp(argv[a], "--pairs") && more) pairs = (uint32_t)atoi(argv[++a]);
        else if (!strcmp(argv[a], "--fs") && more) base.fs_hz = atof(argv[++a]);
        else if (argv[a][0] != '-' && !out) out = argv[a];
        else { fprintf(stderr, "usage: see tools/simcap.c\n"); return 2; }
    }
    if (!out) { fprintf(stderr, "usage: ctrlf_simcap out.bin [options]\n"); return 2; }

    const bool fw_shape = hops != 0u;
    if (!fw_shape) hops = CTRLF_NUM_CHANNELS;
    if (hops < 2u || hops > CTRLF_NUM_CHANNELS) { fprintf(stderr, "--hops must be 2..50\n"); return 2; }
    const uint32_t last = CTRLF_NUM_CHANNELS - 1u;
    const uint32_t per_ch = (fw_shape && pairs) ? pairs : (uint32_t)(base.fs_hz * CTRLF_HOP_DWELL_MS / 1000.0);
    if (per_ch > 20000u) { fprintf(stderr, "--pairs too large\n"); return 2; }
    const uint32_t cap = CAPTURE_HDR_BYTES + sweeps * hops * capture_record_bytes(per_ch);
    uint8_t *buf = malloc(cap);
    if (!buf) return 1;
    capture_writer_t w;
    capture_begin(&w, buf, cap, (uint32_t)base.fs_hz);

    sim_rng_t rng;
    sim_rng_seed(&rng, seed * 7919u);
    uint32_t t_us = 0;
    for (uint32_t s = 0; s < sweeps; s++) {
        sim_sweep_t sw;
        sim_sweep_init(&sw, &base, seed + s);
        uint32_t order[CTRLF_NUM_CHANNELS];
        for (uint32_t k = 0; k < CTRLF_NUM_CHANNELS; k++) order[k] = k;
        for (uint32_t k = CTRLF_NUM_CHANNELS - 1u; k > 0; k--) {
            const uint32_t j = (uint32_t)(sim_rng_uniform(&rng) * (k + 1u));
            const uint32_t t = order[k]; order[k] = order[j]; order[j] = t;
        }
        for (uint32_t h = 0; h < hops; h++) {
            sim_cfg_t c;
            sim_sweep_channel(&sw, fw_shape ? (h * last + (hops - 1u) / 2u) / (hops - 1u) : order[h], &c);
            if (fw_shape) {
                c.n = per_ch;
                c.leak_prev_i_v = c.leak_i_v;   /* firmware waits for the PLL to settle first */
                c.leak_prev_q_v = c.leak_q_v;
            }
            sim_generate(&c, si, sq);
            sim_interleave(si, sq, c.n, iq);
            capture_rec_t rec = {
                .time_us = t_us, .rf_hz = (uint32_t)c.rf_hz, .n_pairs = (uint16_t)c.n,
                .flags = (uint16_t)(CAPTURE_REC_HOP_START | (h == 0 ? CAPTURE_REC_SWEEP_START : 0)
                                    | (fw_shape ? CAPTURE_REC_SETTLED : 0)),
                .tx_atten_qdb = 0, .fwd_det_raw = 0, .heading_cdeg = 0,
            };
            if (!capture_add(&w, &rec, iq)) { fprintf(stderr, "buffer full\n"); return 1; }
            t_us += CTRLF_HOP_DWELL_MS * 1000u;
        }
    }
    capture_finish(&w);

    FILE *f = fopen(out, "wb");
    if (!f || fwrite(buf, 1, w.used, f) != w.used) { perror(out); return 1; }
    fclose(f);
    printf("wrote %s: %u records, %u bytes (tag at %.2f m, noise %.2g V, amp %.2g V)\n",
           out, w.count, w.used, base.range_m, base.noise_rms_v, base.tag_amp_v);
    free(buf);
    return 0;
}
