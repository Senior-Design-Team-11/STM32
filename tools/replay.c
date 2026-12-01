/*
 * ctrlf_replay: run the scanner's DSP code (Stages 4-7) on a capture file.
 *
 *   ctrlf_replay capture.bin                  per-channel table + range per sweep
 *   ctrlf_replay capture.bin --list           just list the records
 *   ctrlf_replay capture.bin --csv out.csv    also write per-channel results
 *   ctrlf_replay capture.bin --cal-ns 50      scanner internal delay to subtract
 *   ctrlf_replay capture.bin --expect-range 3.0 --tol 0.1
 *                                             exit 1 unless every sweep is valid
 *                                             and within tol (used by the tests)
 *
 * Records are grouped the way the firmware marks them: CAPTURE_REC_HOP_START
 * begins a new channel, CAPTURE_REC_SWEEP_START begins a new ranging sweep.
 * A channel can span several records (DMA-sized blocks).
 *
 * Built by tests/CMakeLists.txt (build/host-tests/ctrlf_replay).
 */
#include "capture.h"
#include "dsp_detect.h"
#include "dsp_measure.h"
#include "ranging.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static dsp_fe_t fe;
static dsp_dwell_t dw;
static int16_t blk[2u * 65536u];

typedef struct {
    float tone_hz;
    bool  tone_found;
    uint32_t n_pts;
    ranging_point_t pts[RANGING_MAX_POINTS];
    uint32_t sweep;
    uint32_t n_valid_sweeps, n_sweeps;
    int   bad_expect;
} state_t;

static struct {
    const char *path, *csv;
    bool list;
    float cal_s;
    bool expect;
    float expect_m, tol_m;
} opt;

static FILE *csv;
static uint32_t cur_rf;
static int16_t cur_heading;
static bool have_channel;

static uint8_t *read_file(const char *path, uint32_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return NULL; }
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)n);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) {
        fprintf(stderr, "%s: read failed\n", path);
        fclose(f);
        free(buf);
        return NULL;
    }
    fclose(f);
    *len = (uint32_t)n;
    return buf;
}

static void finish_channel(state_t *s)
{
    if (!have_channel) return;
    have_channel = false;

    dsp_detect_cfg_t dcfg;
    dsp_detect_default_cfg(&dcfg);
    dsp_tone_t tone = {0};
    if (!s->tone_found && dsp_detect_tone(&dcfg, &dw, &tone)) {
        s->tone_found = true;
        s->tone_hz = tone.freq_hz;
        printf("  tone found: %.1f Hz (SNR %.0f, 2nd harmonic SNR %.0f)\n",
               tone.freq_hz, tone.snr, tone.harm_snr);
    }

    dsp_meas_t m = {0};
    if (s->tone_found) {
        dsp_meas_cfg_t mcfg;
        dsp_measure_default_cfg(&mcfg);
        dsp_measure(&mcfg, &dw, s->tone_hz, &m);
    }
    printf("  %9.3f MHz  n=%4u  clip=%-3u SNR=%8.1f  phase=%7.1f deg  amp=%7.3f mV  w=%7.1f  flags=0x%02x\n",
           cur_rf / 1e6, dw.n, dw.clipped, m.snr, m.phase_rad * 180.0 / M_PI,
           m.amp_v * 1e3, m.weight, m.flags);
    if (csv) {
        fprintf(csv, "%u,%u,%.6f,%.6f,%.3f,%.6g,%u,%.2f,%.2f\n", s->sweep, cur_rf, m.phase_rad,
                m.weight, m.snr, m.amp_v, m.flags, cur_heading / 100.0, s->tone_hz);
    }
    if (s->n_pts < RANGING_MAX_POINTS) {
        s->pts[s->n_pts++] = dsp_meas_to_point(&m, (float)cur_rf);
    }
}

static void finish_sweep(state_t *s)
{
    finish_channel(s);
    if (s->n_pts == 0) return;
    ranging_cfg_t rcfg;
    ranging_default_cfg(&rcfg);
    rcfg.cal_delay_s = opt.cal_s;
    ranging_result_t r;
    static const char *names[] = {"OK", "BAD_INPUT", "TOO_FEW_POINTS", "POOR_FIT", "UNCERTAIN"};
    ranging_estimate(&rcfg, s->pts, s->n_pts, &r);
    printf("SWEEP %u: range %.3f m +/- %.3f m  (delay %.2f ns, %u/%u channels used, resid %.2f rad)  %s\n\n",
           s->sweep, r.range_m, r.range_std_m, r.delay_s * 1e9, r.n_used, r.n_input,
           r.resid_rms_rad, names[r.status]);
    s->n_sweeps++;
    if (r.valid) s->n_valid_sweeps++;
    if (opt.expect && (!r.valid || fabsf(r.range_m - opt.expect_m) > opt.tol_m)) s->bad_expect++;
    s->n_pts = 0;
    s->tone_found = false;
    s->sweep++;
}

static int usage(void)
{
    fprintf(stderr, "usage: ctrlf_replay capture.bin [--list] [--csv out.csv] [--cal-ns N]\n"
                    "                    [--expect-range M --tol M]\n");
    return 2;
}

int main(int argc, char **argv)
{
    opt.cal_s = CTRLF_RANGE_CAL_DELAY_S;
    opt.tol_m = 0.1f;
    for (int a = 1; a < argc; a++) {
        if (!strcmp(argv[a], "--list")) opt.list = true;
        else if (!strcmp(argv[a], "--csv") && a + 1 < argc) opt.csv = argv[++a];
        else if (!strcmp(argv[a], "--cal-ns") && a + 1 < argc) opt.cal_s = strtof(argv[++a], NULL) * 1e-9f;
        else if (!strcmp(argv[a], "--expect-range") && a + 1 < argc) { opt.expect = true; opt.expect_m = strtof(argv[++a], NULL); }
        else if (!strcmp(argv[a], "--tol") && a + 1 < argc) opt.tol_m = strtof(argv[++a], NULL);
        else if (argv[a][0] != '-' && !opt.path) opt.path = argv[a];
        else return usage();
    }
    if (!opt.path) return usage();

    uint32_t len;
    uint8_t *buf = read_file(opt.path, &len);
    if (!buf) return 1;
    capture_reader_t r;
    if (capture_open(&r, buf, len) != CAPTURE_OK) {
        fprintf(stderr, "%s: not a CTRL+F capture (or unsupported version)\n", opt.path);
        return 1;
    }
    printf("%s: %u records, ADC %u S/s, %s\n\n", opt.path, r.count, r.adc_rate_hz,
           r.complete ? "complete" : "INCOMPLETE (capture stopped early)");

    if (opt.csv) {
        csv = fopen(opt.csv, "w");
        if (!csv) { perror(opt.csv); return 1; }
        fprintf(csv, "sweep,rf_hz,phase_rad,weight,snr,amp_v,flags,heading_deg,tone_hz\n");
    }

    dsp_fe_init(&fe, (float)r.adc_rate_hz);
    state_t s = {0};
    capture_rec_t rec;
    const uint8_t *iq;
    capture_status_t st;
    uint32_t n_rec = 0;
    while ((st = capture_next(&r, &rec, &iq)) == CAPTURE_OK) {
        n_rec++;
        if (opt.list) {
            printf("#%-4u t=%10u us  %9.3f MHz  n=%5u  flags=0x%02x  atten=%.2f dB  fwd=%u  hdg=%.2f\n",
                   rec.seq, rec.time_us, rec.rf_hz / 1e6, rec.n_pairs, rec.flags,
                   rec.tx_atten_qdb / 4.0, rec.fwd_det_raw, rec.heading_cdeg / 100.0);
            continue;
        }
        if (rec.flags & CAPTURE_REC_SWEEP_START) finish_sweep(&s);
        if (rec.flags & (CAPTURE_REC_HOP_START | CAPTURE_REC_SWEEP_START)) {
            finish_channel(&s);
            if (rec.flags & CAPTURE_REC_SETTLED) dsp_fe_reset_settled(&fe);
            else dsp_fe_reset(&fe);
            dsp_dwell_clear(&dw, (float)r.adc_rate_hz / DSP_FE_DECIM);
            have_channel = true;
            cur_rf = rec.rf_hz;
            cur_heading = rec.heading_cdeg;
        }
        if (!have_channel) continue;   /* data before the first hop: no settle reference */
        const uint32_t n = rec.n_pairs - rec.n_pairs % DSP_FE_DECIM;
        for (uint32_t k = 0; k < n; k++) capture_sample(iq, k, &blk[2u * k], &blk[2u * k + 1u]);
        dsp_fe_process(&fe, blk, n, (rec.flags & CAPTURE_REC_BLANK) != 0u, &dw);
    }
    if (!opt.list) finish_sweep(&s);
    if (st == CAPTURE_BAD_RECORD) {
        fprintf(stderr, "stopped at record %u: bad record (CRC/length)\n", n_rec);
    }
    if (csv) fclose(csv);
    free(buf);

    if (opt.list) {
        printf("%u records read%s\n", n_rec, st == CAPTURE_BAD_RECORD ? ", then a bad record" : ", all CRCs good");
        return st == CAPTURE_BAD_RECORD;
    }
    printf("%u/%u sweeps gave a valid range\n", s.n_valid_sweeps, s.n_sweeps);
    if (opt.expect) {
        if (s.bad_expect || s.n_sweeps == 0) {
            printf("EXPECT FAILED: %d sweep(s) not within %.3f m of %.3f m\n", s.bad_expect, opt.tol_m, opt.expect_m);
            return 1;
        }
        printf("EXPECT OK: all sweeps within %.3f m of %.3f m\n", opt.tol_m, opt.expect_m);
    }
    return 0;
}
