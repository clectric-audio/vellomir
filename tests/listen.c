/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* Listens to recordings of vellomir (16-bit stereo WAVs from the host simulator) for docs/DESIGN.md's rule: left alone,
 * nothing in it stands out; touched, it answers at once.
 *
 *   listen calm FILE.wav FROM [L O...]   from FROM seconds to the end: how much it moves, from minute to minute and from
 *                                        moment to moment; 1 when one of the limits below is passed. With how loud it
 *                                        should be, L, and each octave, O, as this prints them: how far off it is
 *   listen level FILE.wav FROM TO        how loud it is there
 *   listen differ A.wav B.wav FROM TO D  two recordings of the same music, one with a control used: how far apart they
 *                                        are there; 1 when under D dB
 *   listen between A.wav B.wav FROM TO D the same between the notes: in each octave the level that a quarter of the
 *                                        moments stay under (what always sounds and never strikes is heard there)
 *
 * Loudness as ITU-R BS.1770 has it (LUFS, ungated); a colour is ten octave bands' levels. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FS = 44100, BANDS = 10, HOP = FS / 10 };       /* everything in steps of 100 ms */
typedef struct { uint32_t frames, hops; int16_t *pcm; double *loud, (*band)[BANDS]; double peak, dc[2], jump; } rec_t;
typedef struct { double b0, b1, b2, a1, a2, x1, x2, y1, y2; } bq_t;

static double run(bq_t *f, double x)
{
    double y = f->b0 * x + f->b1 * f->x1 + f->b2 * f->x2 - f->a1 * f->y1 - f->a2 * f->y2;
    f->x2 = f->x1, f->x1 = x, f->y2 = f->y1, f->y1 = y;
    return y;
}
static bq_t shelf(void)                               /* BS.1770's two filters, worked out for 44.1 kHz */
{
    double k = tan(M_PI * 1681.974450955533 / FS), vh = pow(10.0, 3.999843853973347 / 20.0), vb = pow(vh, 0.4996667741545416);
    double q = 0.7071752369554196, a = 1.0 + k / q + k * k;
    return (bq_t){(vh + vb * k / q + k * k) / a, 2.0 * (k * k - vh) / a, (vh - vb * k / q + k * k) / a,
                  2.0 * (k * k - 1.0) / a, (1.0 - k / q + k * k) / a, 0, 0, 0, 0};
}
static bq_t high(void)
{
    double k = tan(M_PI * 38.13547087602444 / FS), q = 0.5003270373238773, a = 1.0 + k / q + k * k;
    return (bq_t){1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a, (1.0 - k / q + k * k) / a, 0, 0, 0, 0};
}
static bq_t octave(double hz)                         /* a band an octave wide, 0 dB in its middle: three in a row, so
                                                       * that a loud bass is not heard in the bands above it */
{
    double w = 2.0 * M_PI * hz / FS, al = sin(w) * sinh(log(2.0) / 2.0 * w / sin(w)), a = 1.0 + al;
    return (bq_t){al / a, 0.0, -al / a, -2.0 * cos(w) / a, (1.0 - al) / a, 0, 0, 0, 0};
}
static double lufs(double power) { return power > 1e-12 ? -0.691 + 10.0 * log10(power) : -120.0; }
static double db(double power) { return power > 1e-12 ? 10.0 * log10(power) : -120.0; }

static rec_t load(const char *path)
{
    rec_t r = {0};
    uint8_t h[44];
    FILE *f = fopen(path, "rb");
    if (!f || fread(h, 1, 44, f) != 44 || memcmp(h, "RIFF", 4) || h[22] != 2 || h[34] != 16) {
        fprintf(stderr, "%s: not a 16-bit stereo WAV\n", path);
        exit(2);
    }
    fseek(f, 0, SEEK_END);
    r.frames = (uint32_t)(ftell(f) - 44) / 4u;
    fseek(f, 44, SEEK_SET);
    r.pcm = malloc(r.frames * 4u + 4u);
    r.frames = (uint32_t)fread(r.pcm, 4, r.frames, f);
    fclose(f);
    r.hops = r.frames / HOP;
    r.loud = calloc(r.hops + 1u, sizeof *r.loud);
    r.band = calloc(r.hops + 1u, sizeof *r.band);
    for (int c = 0; c < 2; c++) {
        bq_t s = shelf(), h1 = high(), b[BANDS][3];
        double p1 = 0.0, p2 = 0.0;
        for (int k = 0; k < BANDS; k++)
            b[k][0] = b[k][1] = b[k][2] = octave(fmin(31.25 * (double)(1 << k), 14000.0));
        for (uint32_t i = 0; i < r.hops * HOP; i++) {
            double x = r.pcm[2u * i + (uint32_t)c] / 32768.0, y = run(&h1, run(&s, x)), j = fabs(x - 2.0 * p1 + p2);
            r.loud[i / HOP] += y * y / HOP;
            for (int k = 0; k < BANDS; k++)
                y = run(&b[k][2], run(&b[k][1], run(&b[k][0], x))), r.band[i / HOP][k] += y * y / HOP;
            r.dc[c] += x / (r.hops * (double)HOP);
            r.peak = fmax(r.peak, fabs(x));
            if (i > 2u)
                r.jump = fmax(r.jump, j);
            p2 = p1, p1 = x;
        }
    }
    return r;
}
static double loud(const rec_t *r, uint32_t from, uint32_t n)     /* n hops from there */
{
    double p = 0.0;
    for (uint32_t i = from; i < from + n && i < r->hops; i++)
        p += r->loud[i] / n;
    return lufs(p);
}
static void colour(const rec_t *r, uint32_t from, uint32_t n, double out[BANDS])
{
    for (int k = 0; k < BANDS; k++) {
        double p = 0.0;
        for (uint32_t i = from; i < from + n && i < r->hops; i++)
            p += r->band[i][k] / n;
        out[k] = db(p);
    }
}
static int up_from(const void *a, const void *b) { return (*(const double *)a > *(const double *)b) - (*(const double *)a < *(const double *)b); }
static void between(const rec_t *r, uint32_t from, uint32_t n, double out[BANDS])
{
    double *p = calloc(n + 1u, sizeof *p);
    for (int k = 0; k < BANDS; k++) {
        for (uint32_t i = 0; i < n; i++)
            p[i] = from + i < r->hops ? r->band[from + i][k] : 0.0;
        qsort(p, n, sizeof *p, up_from);
        out[k] = db(p[n / 4u]);
    }
    free(p);
}
static int bad;
static void limit(const char *what, double v, double lo, double hi, const char *unit)
{
    int ok = v >= lo && v <= hi;
    printf("  %s %-58s %7.2f %s (%g to %g)\n", ok ? "ok  " : "FAIL", what, v, unit, lo, hi);
    bad |= !ok;
}

static int calm(const char *path, double from, int argc, char **should)
{
    rec_t r = load(path);
    uint32_t a = (uint32_t)(from * 10.0), n = r.hops - a, i, minutes = n / 600u;
    double all[BANDS], c[BANDS], lo = 99.0, hi = -99.0, up = 0.0, step = 0.0, off = 0.0;
    if (r.hops <= a + 1200u) {
        fprintf(stderr, "%s: too short\n", path);
        return 2;
    }
    for (i = a; i + 100u <= r.hops; i += 10u) {       /* ten seconds at a time: the whole's level */
        double l = loud(&r, i, 100u);
        lo = fmin(lo, l), hi = fmax(hi, l);
        if (i + 200u <= r.hops)
            step = fmax(step, fabs(loud(&r, i + 100u, 100u) - l));
    }
    for (i = a + 100u; i + 4u <= r.hops; i++)         /* the loudest moment against the ten seconds before it */
        up = fmax(up, loud(&r, i, 4u) - loud(&r, i - 100u, 100u));
    colour(&r, a, n, all);
    for (i = 0; i < minutes; i++) {                   /* each minute's colour against the whole's */
        colour(&r, a + 600u * i, 600u, c);
        for (int k = 0; k < BANDS; k++)
            if (all[k] > all[1] - 45.0 && all[k] > -75.0)
                off = fmax(off, fabs(c[k] - all[k]));
    }
    printf("%s: LUFS, and each octave from 31 Hz in dB\n       %.1f", path, loud(&r, a, n));
    for (int k = 0; k < BANDS; k++)
        printf(" %.1f", all[k]);
    printf("\n");
    if (argc == 1 + BANDS) {
        double far = fabs(loud(&r, a, n) - atof(should[0]));
        for (int k = 0; k < BANDS; k++)
            far = fmax(far, fabs(all[k] - atof(should[k + 1])));
        limit("the approved sound: the farthest from it, in any octave", far, 0.0, 0.2, "dB");
    }
    limit("ten seconds, the loudest against the softest", hi - lo, 0.3, 6.0, "LU");
    limit("the biggest change from ten seconds to the next ten", step, 0.0, 3.5, "LU");
    limit("a moment (0.4 s) over the ten seconds before it", up, 0.0, 6.5, "LU");
    limit("a minute's colour against the whole's, in any octave", off, 0.0, 4.0, "dB");
    limit("the peak", 20.0 * log10(r.peak + 1e-9), -40.0, -0.5, "dBFS");
    limit("the sharpest corner of the wave", r.jump, 0.0, 0.25, "");
    limit("DC", 20.0 * log10(fmax(fabs(r.dc[0]), fabs(r.dc[1])) + 1e-9), -200.0, -60.0, "dBFS");
    return bad;
}

int main(int argc, char **argv)
{
    if (argc >= 4 && !strcmp(argv[1], "calm"))
        return calm(argv[2], atof(argv[3]), argc - 4, argv + 4);
    if (argc == 5 && !strcmp(argv[1], "level")) {
        rec_t r = load(argv[2]);
        uint32_t a = (uint32_t)(atof(argv[3]) * 10.0), b = (uint32_t)(atof(argv[4]) * 10.0);
        printf("%.1f\n", loud(&r, a, b - a));
        return 0;
    }
    if (argc == 7 && (!strcmp(argv[1], "differ") || !strcmp(argv[1], "between"))) {
        int gaps = *argv[1] == 'b';
        rec_t x = load(argv[2]), y = load(argv[3]);
        uint32_t a = (uint32_t)(atof(argv[4]) * 10.0), n = (uint32_t)(atof(argv[5]) * 10.0) - a;
        double p[BANDS], q[BANDS], d = 0.0;
        if (gaps)
            between(&x, a, n, p), between(&y, a, n, q);
        else
            colour(&x, a, n, p), colour(&y, a, n, q);
        for (int k = 0; k < BANDS; k++)               /* (a band both hardly have: floored, so it counts little) */
            d = fmax(d, fabs(fmax(p[k], -70.0) - fmax(q[k], -70.0)));
        d = gaps ? d : fmax(d, fabs(loud(&x, a, n) - loud(&y, a, n)));
        printf("  %s %-58s %7.2f dB (at least %s)\n", d >= atof(argv[6]) ? "ok  " : "FAIL", argv[3], d, argv[6]);
        return d < atof(argv[6]);
    }
    fprintf(stderr, "listen calm FILE FROM [LUFS OCTAVE...] | level FILE FROM TO | differ or between A B FROM TO DB\n");
    return 2;
}
