/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* app/beat.c by itself: the drums and the air, played without the platform and measured. From the top folder, with
 * nothing but a C compiler:
 *
 *   mkdir -p app/build/tests && cc -std=gnu99 -O2 -ffp-contract=off -Wall -Wextra -Wno-unused-function \
 *       -Iapp -Ifm1-base/include tests/beat_test.c -lm -o app/build/tests/beat_test && \
 *       app/build/tests/beat_test app/build/tests
 *
 * Each line: ok or FAIL, what was measured, what it was, what it may be. It ends with 1 if anything failed. For each
 * environment three WAV files are left in the folder it is given: a pattern (beat1.wav ...), the drums one by one from
 * soft to loud (drums1.wav ...) and the air (air1.wav ...). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define PLAT_POOL
#include "fastmath.h"
#include "vellomir.h"
#include "beat.c"

#define RATE 22050.0
#define MOST (22050u * 160u)
static float outl[MOST], outr[MOST], outf[MOST];     /* what was played: left, right, what the big room gets */
static double work[MOST], weigh[MOST];
static uint32_t len;                     /* frames of it */
static uint32_t broken;                  /* frames that are no number, or far too loud */
static uint32_t tiny;                    /* values so near to 0 that many computers get a hundred times slower */
static int failed;
static char who[32];                     /* whose numbers these are */
static const char *const NAME[NDRUMS] = {"kick", "snare", "rim", "hat", "open hat", "shaker"};

static void now(uint32_t env, const char *what) { snprintf(who, sizeof who, "%u %s", (unsigned)env + 1u, what); }
static void check(const char *what, double v, double lo, double hi)
{
    int ok = v >= lo && v <= hi;         /* (not so when it is no number) */
    printf("%s  %-10s  %-62s %9.3f  (%g .. %g)\n", ok ? "ok  " : "FAIL", who, what, v, lo, hi);
    failed |= !ok;
}
typedef struct { double lo, hi; } span_t;
static const span_t NONE = {1e9, -1e9};
static void widen(span_t *s, double v) { s->lo = fmin(s->lo, v), s->hi = fmax(s->hi, v); }

/* ------------------------------------------------------------- playing it --- */
typedef struct { uint32_t at, drum; float vel; } strike_t;           /* at: a frame */
static uint32_t at(double secs) { return (uint32_t)(secs * RATE + 0.5); }

static void start(uint32_t env, float wear)                          /* a new instrument */
{
    snd.env = env, snd.wear = wear, snd.beat = 60.0f / 68.0f, snd.tone = 0.45f;
    beat_init();
}
static void empty(double secs, uint32_t block)
{
    len = at(secs) / block * block;
    memset(outl, 0, len * sizeof *outl), memset(outr, 0, len * sizeof *outr), memset(outf, 0, len * sizeof *outf);
}
static void sane(void)
{
    for (uint32_t k = 0; k < len; k++)
        broken += !(fabsf(outl[k]) < 1.0f && fabsf(outr[k]) < 1.0f && fabsf(outf[k]) < 2.0f);
}
static void near0(const float *x, uint32_t n)
{
    while (n--)
        tiny += fpclassify(x[n]) == FP_SUBNORMAL;
}
/* after each block: what the drums and the rings keep. (Not bt.top: it goes through there for a block when a hit has no
 * room, which is only so in this test) */
static void slow(void)
{
    near0(&bt.low, 1), near0(bt.damp, 6), near0(bt.last, 2);
    for (uint32_t k = 0; k < 2u * NDRUMS; k++) {
        const bt_hit_t *h = &bt_hit[k / 2u][k % 2u];
        for (uint32_t i = 0; i < 2u * h->on; i++) {
            near0(&h->rise, 4), near0(&h->note[i].ebb.amp, 4);
            near0(&h->noise[i].f.s1, 2), near0(&h->noise[i].ebb.amp, 4);
        }
    }
    for (ar_ping_t *p = ar.ping; p < ar.ping + AR_PINGS; p++)
        near0(&p->u, p->left ? 8 : 0);
}
/* what still sounds, and the hits, which are in the order of their times */
static void play(const strike_t *s, uint32_t n, double secs, uint32_t block)
{
    empty(secs, block);
    for (uint32_t k = 0; k < len; k += block) {
        for (; n && s->at < k + block; s++, n--)
            beat_hit(s->at - k, s->drum, s->vel);
        beat_render(outl + k, outr + k, outf + k, block);
        slow();
    }
    sane();
}
static void one(uint32_t drum, float vel, double secs) { play(&(strike_t){0, drum, vel}, 1, secs, 128); }
static void dry(uint32_t env, uint32_t drum, float vel)              /* a hit without its room, which goes on longer */
{
    start(env, 0.35f);
    beat_hit(0, drum, vel);
    bt_hit[drum][0].room = 0.0f;
}
static void air_for(double secs)                                     /* the air */
{
    empty(secs, 64);
    for (uint32_t k = 0; k < len; k += 64u)
        air_render(outl + k, outr + k, 64), slow();
    sane();
}

/* two slow bars, a character for each sixteenth: the kick on one and just before three, the snare on three, swung hats
 * and ghosts between them, softly */
#define BARS 32u
static strike_t score[BARS * 16u * NDRUMS];
static int sooner(const void *a, const void *b)
{
    return (int)((const strike_t *)a)->at - (int)((const strike_t *)b)->at;
}
static uint32_t pattern(uint32_t env, uint32_t bars, double bpm)
{
    static const float VEL[10] = {0, 0.08f, 0.12f, 0.16f, 0.22f, 0.3f, 0.45f, 0.6f, 0.7f, 0.8f};
    static const char *const TWO[NDRUMS] = {
        "9......9........9......9..6.....", "1....2..8..3.......1....8....3.2", "...........................5....",
        "4.5.4.5.425.4.524.5.4.5.4.5.4...", "..............................5.", ".4.4.4.4.4.4.4.4.4.4.4.4.4.4.4.4",
    };
    uint32_t n = 0;
    for (uint32_t k = 0; k < bars * 16u; k++)
        for (uint32_t d = 0; d < NDRUMS; d++) {
            char c = TWO[d][k % 32u];
            if (c != '.' && !(d == D_SHAKE && env != 1u) && !(d == D_RIM && env != 2u))
                score[n++] = (strike_t){at((k + k % 2u * 0.2) * 15.0 / bpm + (d == D_SNARE) * 0.012), d, VEL[c - '0']};
        }
    qsort(score, n, sizeof *score, sooner);
    return n;
}

static void wav(const char *dir, const char *what, uint32_t env)
{
    char path[512];
    uint32_t hz = (uint32_t)RATE, head[11] = {0x46464952u, 36u + len * 4u, 0x45564157u, 0x20746D66u, 16u, 0x00020001u,
                                              hz, hz * 4u, 0x00100004u, 0x61746164u, len * 4u};
    FILE *f;
    snprintf(path, sizeof path, "%s/%s%u.wav", dir, what, (unsigned)env + 1u);
    if (!(f = fopen(path, "wb"))) {
        printf("FAIL  cannot write %s\n", path);
        exit(1);
    }
    fwrite(head, 4, 11, f);
    for (uint32_t k = 0; k < len; k++) {
        int16_t v[2] = {(int16_t)lrintf(outl[k] * 32767.0f), (int16_t)lrintf(outr[k] * 32767.0f)};
        fwrite(v, 2, 2, f);
    }
    fclose(f);
}

/* -------------------------------------------------------------- measuring --- */
static double dB(double x) { return 20.0 * log10(fabs(x) + 1e-12); }
static double mean(const float *x)
{
    double s = 0.0;
    for (uint32_t k = 0; k < len; k++)
        s += x[k];
    return s / len;
}
static double highest(const float *x, uint32_t a, uint32_t b)
{
    double m = 0.0;
    for (uint32_t k = a; k < b; k++)
        m = fmax(m, fabsf(x[k]));
    return m;
}
static double peak(void) { return fmax(highest(outl, 0, len), highest(outr, 0, len)); }
static double ends(void)                 /* what is left in the last half second */
{
    uint32_t a = len - at(0.5);
    return highest(outl, a, len) + highest(outr, a, len) + highest(outf, a, len);
}
static double strength(const double *x, double t0, double t1)        /* dB, from one time to another */
{
    double s = 0.0;
    for (uint32_t k = at(t0); k < at(t1); k++)
        s += x[k] * x[k];
    return 10.0 * log10(s / (at(t1) - at(t0)) + 1e-24);
}
static void sides(double t0, double t1, double *lean, double *alike)     /* left over right, dB; 1 both the same .. 0 */
{
    double lr = 0.0, ll = 1e-30, rr = 1e-30;
    for (uint32_t k = at(t0); k < at(t1); k++) {
        double l = outl[k], r = outr[k];
        lr += l * r, ll += l * l, rr += r * r;
    }
    *lean = 10.0 * log10(ll / rr), *alike = lr / sqrt(ll * rr);
}

static void biquad(double *x, double b0, double b1, double b2, double a0, double a1, double a2)
{
    double s1 = 0.0, s2 = 0.0;
    for (uint32_t k = 0; k < len; k++) {
        double y = (b0 * x[k] + s1) / a0;
        s1 = b1 * x[k] - a1 * y + s2, s2 = b2 * x[k] - a2 * y, x[k] = y;
    }
}
/* into work: the middle of left and right, and of that only what is between two pitches (0: no limit there) */
static void middle(double lo, double hi)
{
    static const double Q[2] = {0.5412, 1.3066};
    for (uint32_t k = 0; k < len; k++)
        work[k] = 0.5 * ((double)outl[k] + (double)outr[k]);
    for (int i = 0; i < 2; i++) {
        double w = 2.0 * M_PI * lo / RATE, c = cos(w), al = sin(w) / (2.0 * Q[i]);
        if (lo > 0.0)
            biquad(work, (1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
        w = 2.0 * M_PI * hi / RATE, c = cos(w), al = sin(w) / (2.0 * Q[i]);
        if (hi > 0.0)
            biquad(work, (1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
}
/* loudness as the ear weighs it (ITU-R BS.1770): listen() to what was played, then ask for any piece of it, LUFS */
static void listen(void)
{
    double k1 = tan(M_PI * 1681.974450955533 / RATE), k2 = tan(M_PI * 38.13547087602444 / RATE), sum = 0.0;
    double vh = pow(10.0, 3.999843853973347 / 20.0), vb = pow(vh, 0.4996667741545416);
    double q1 = k1 / 0.7071752369554196, q2 = k2 / 0.5003270373238773;
    for (int side = 0; side < 2; side++) {
        for (uint32_t k = 0; k < len; k++)
            work[k] = side ? outr[k] : outl[k];
        biquad(work, vh + vb * q1 + k1 * k1, 2 * (k1 * k1 - vh), vh - vb * q1 + k1 * k1,
               1 + q1 + k1 * k1, 2 * (k1 * k1 - 1), 1 - q1 + k1 * k1);
        biquad(work, 1, -2, 1, 1 + q2 + k2 * k2, 2 * (k2 * k2 - 1), 1 - q2 + k2 * k2);
        for (uint32_t k = 0; k < len; k++)
            weigh[k] = (side ? weigh[k] : 0.0) + work[k] * work[k];
    }
    for (uint32_t k = 0; k < len; k++)
        weigh[k] = sum += weigh[k];
}
static double lufs(double t, double secs)
{
    uint32_t a = at(t), b = a + at(secs);
    return -0.691 + 10.0 * log10((weigh[b - 1u] - (a ? weigh[a - 1u] : 0.0)) / (b - a) + 1e-20);
}

/* of work, its strength taken over pieces of `ms`: the loudest, dB; and how many ms until it stays 20 dB under that */
static double loudest(double ms, double *lasts)
{
    uint32_t w = at(ms / 1000.0) + 1u, last = 0;
    double most = 0.0;
    for (int pass = 0; pass < 2; pass++) {
        double s = 0.0;
        for (uint32_t k = 0; k < len; k++) {
            s += work[k] * work[k] - (k >= w ? work[k - w] * work[k - w] : 0.0);
            if (!pass)
                most = fmax(most, s);
            else if (s > 0.01 * most)
                last = k;
        }
    }
    if (lasts)
        *lasts = fmax(0.0, last - 0.5 * w) * 1000.0 / RATE;
    return 10.0 * log10(most / w + 1e-24);
}
static double colour(void)               /* of work: the pitch that has about as much strength above it as below, Hz */
{
    double s = 1e-30, d = 0.0;
    for (uint32_t k = 1; k < len; k++)
        s += work[k] * work[k], d += pow(work[k] - work[k - 1u], 2.0);
    return RATE / M_PI * asin(fmin(1.0, 0.5 * sqrt(d / s)));
}
static double pitch(double t0, double t1)        /* of work between two times, from where it goes through 0 */
{
    double first = 0.0, last = 0.0;
    uint32_t n = 0;
    for (uint32_t k = at(t0); k < at(t1); k++)
        if ((work[k] <= 0.0) != (work[k + 1u] <= 0.0)) {
            last = k + work[k] / (work[k] - work[k + 1u]);
            first = n++ ? first : last;
        }
    return n > 1u ? 0.5 * RATE * (n - 1u) / (last - first) : 0.0;
}
static double likeness(const float *a, const float *b, uint32_t n)   /* 1: the same but for loudness and 1 ms sooner */
{
    double most = 0.0;
    for (uint32_t shift = 0; shift <= 60u; shift++) {
        double ab = 0.0, aa = 1e-30, bb = 1e-30;
        for (uint32_t k = 30; k < n - 30u; k++) {
            double x = a[k], y = b[k + shift - 30u];
            ab += x * y, aa += x * x, bb += y * y;
        }
        most = fmax(most, ab / sqrt(aa * bb));
    }
    return most;
}
static int up(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

/* -------------------------------------------------------------- the drums --- */
static void beat(uint32_t env, const char *dir)
{
    static const double BPM[ENVS] = {64.0, 74.0, 68.0}, FAR[ENVS] = {-32.5, -40.0, -30.0};
    double two = 480.0 / BPM[env], lean, alike, hz[2] = {0}, grain[2] = {0}, all;      /* two: bars */
    now(env, "beat");
    start(env, 0.35f);
    play(score, pattern(env, 8, BPM[env]), 4.0 * two + 4.0, 128);
    wav(dir, "beat", env);
    check("loudness of whole bars, LUFS", (listen(), lufs(two, 2.0 * two)), -22.5, -19.5);
    check("highest peak, dBFS", dB(peak()), -12.0, -8.0);
    check("mean (DC), dBFS", dB(fmax(fabs(mean(outf)), fmax(fabs(mean(outl)), fabs(mean(outr))))), -200.0, -60.0);
    sides(0.0, 4.0 * two, &lean, &alike);
    check("left over right, dB", lean, -0.5, 0.5);
    check("how alike left and right are: 1 the same", alike, 0.9, 0.999);
    check("the last half second, 3 s after the last hit: 0", ends(), 0.0, 0.0);
    memcpy(outl, outf, len * sizeof *outl), memcpy(outr, outf, len * sizeof *outr);
    check("what the big room gets of it, LUFS", (listen(), lufs(two, 2.0 * two)), FAR[env] - 2.5, FAR[env] + 2.5);
    for (int wear = 0; wear < 2; wear++) {
        start(env, (float)wear);
        for (int k = 0; k < 16; k++) {
            one(D_HAT, 0.4f, 0.5), middle(0.0, 0.0), hz[wear] += colour() / 16.0;
            one(D_KICK, 0.8f, 0.5), middle(0.0, 0.0), all = strength(work, 0.15, 0.3);
            middle(2000.0, 0.0), grain[wear] += (strength(work, 0.15, 0.3) - all) / 16.0;
        }
    }
    check("the middle of a hat at wear 0, Hz", hz[0], 5000.0, 6500.0);
    check("       at wear 1", hz[1], 2500.0, 0.85 * hz[0]);
    check("the worn sampler's grain in a kick (over 2 kHz) at wear 0, dB", grain[0], -60.0, -40.0);
    check("       at wear 1: more, and no fizz", grain[1], grain[0] + 2.0, -34.0);
    for (uint32_t k = 0; k < NDRUMS * 4u; k++)       /* the drums one by one */
        score[k] = (strike_t){at(0.1 + 0.8 * k), k / 4u, 0.15f + 0.28f * (float)(k % 4u)};
    start(env, 0.35f);
    play(score, NDRUMS * 4u, 0.8 * NDRUMS * 4 + 0.5, 128);
    wav(dir, "drums", env);
}

/* ms until many hits together, each with other noise, have 80 % of the greatest height of their first `within` ms */
static double attack(uint32_t env, uint32_t drum, float vel, double within)
{
    static double e[4096];
    const uint32_t w = 12, n = w + at(within / 1000.0);
    double most = 0.0;
    memset(e, 0, sizeof e);
    for (uint32_t i = 0; i < 300u; i++) {
        float l[2048] = {0}, r[2048] = {0}, f[2048] = {0};
        start(env, 0.35f);
        beat_hit(0, drum, vel);
        bt.seed = i * 7919u, bt_hit[drum][0].seed = i * 104729u;
        for (uint32_t k = 0; k < 2048u; k += 128u)
            beat_render(l + k, r + k, f + k, 128);
        for (uint32_t k = 0; k < 2048u; k++)
            e[k + w] += (double)l[k] * (double)l[k] + (double)r[k] * (double)r[k];
    }
    for (int pass = 0; pass < 2; pass++) {
        double s = 0.0;
        for (uint32_t k = w; k < n; k++) {
            s += e[k] - e[k - w];
            if (!pass)
                most = fmax(most, s);
            else if (s >= 0.64 * most)
                return (k - 1.5 * w) * 1000.0 / RATE;
        }
    }
    return 0.0;
}

static void kick(uint32_t env)
{
    static const double HZ[ENVS] = {47.0, 54.0, 48.0}, MS[ENVS] = {350.0, 220.0, 300.0};
    double ms = 0.0, hz = 0.0, from = 0.0, mid = 0.0, beater = 0.0, all, t, lean, alike;
    now(env, "kick");
    start(env, 0.35f);
    for (int i = 0; i < 8; i++) {
        one(D_KICK, 0.8f, 1.5);
        middle(0.0, 0.0);
        all = loudest(20.0, &t), ms += t / 8.0;
        middle(1000.0, 0.0);
        beater += (loudest(20.0, NULL) - all) / 8.0;
        middle(100.0, 200.0);
        mid += (loudest(20.0, NULL) - all) / 8.0;
        middle(0.0, 150.0);
        from += pitch(0.005, 0.025) / 8.0, hz += pitch(0.15, 0.3) / 8.0;
    }
    check("its pitch from 5 to 25 ms, Hz", from, HZ[env] * 1.35, 95.0);
    check("       from 150 to 300 ms", hz, HZ[env] * 0.97, HZ[env] * 1.03);
    check("20 dB down after, ms", ms, MS[env] * 0.88, MS[env] * 1.12);
    check("there after, ms (its first half wave)", attack(env, D_KICK, 0.8f, 6.0), 1.0, 4.0);
    check("what a small speaker has of it (100 .. 200 Hz), dB", mid, -12.0, -4.0);
    check("its beater (over 1 kHz), dB", beater, -40.0, -20.0);
    sides(0.0, 0.5, &lean, &alike);
    check("left over right, dB", lean, -0.5, 0.5);
}

static void snare(uint32_t env)
{
    double skin = 0.0, crack = 0.0, wires = 0.0, ms = 0.0, wide = 0.0, all, t, lean, alike, by[2] = {0}, n[2] = {0};
    now(env, "snare");
    start(env, 0.35f);
    for (int i = 0; i < 8; i++) {
        one(D_SNARE, 0.7f, 1.5);
        sides(0.04, 0.2, &lean, &alike), wide += alike / 8.0;
        middle(0.0, 0.0);
        all = loudest(20.0, NULL);
        middle(130.0, 400.0);
        skin += (loudest(20.0, NULL) - all) / 8.0;
        middle(1000.0, 3000.0);
        crack += (loudest(20.0, NULL) - all) / 8.0;
        middle(2000.0, 6000.0);
        wires += (loudest(20.0, &t) - all) / 8.0, ms += t / 8.0;
    }
    check("its skin (130 .. 400 Hz) of the whole, dB", skin, -8.0, 0.0);
    check("its crack (1 .. 3 kHz), dB", crack, -14.0, -3.0);
    check("its wires (2 .. 6 kHz), dB", wires, -14.0, -3.0);
    check("they are 20 dB down after, ms", ms, 120.0, 180.0);
    check("there after, ms", attack(env, D_SNARE, 0.7f, 90.0), 1.0, 12.0);
    check("how alike left and right are from 40 to 200 ms", wide, env == 1u ? 0.5 : -0.2, env == 1u ? 0.95 : 0.7);
    for (uint32_t i = 0; i < 200u; i++) {            /* (each with other noise) */
        dry(env, D_SNARE, 0.7f);
        bt.seed = i * 7919u, bt_hit[D_SNARE][0].seed = i * 104729u;
        play(NULL, 0, 0.06, 128);
        middle(0.0, 1000.0), memcpy(weigh, work, len * sizeof *work);
        middle(4000.0, 0.0);
        for (uint32_t k = at(0.005); k < at(0.05); k++)
            by[weigh[k] > 0.0] += work[k] * work[k], n[weigh[k] > 0.0]++;
    }
    t = 10.0 * log10(by[1] * n[0] / (by[0] * n[1]));
    check("its wires rattle: louder while the skin is up by, dB", t, env == 1u ? 0.5 : 1.0, 12.0);
}

static void others(uint32_t env)
{
    static const struct { double ms0, ms1, hz0, hz1, in0, in1, pan0, pan1; } WANT[NDRUMS] = {
        [D_RIM] = {24, 40, 500, 1600, 0, 3, 0.5, 3}, [D_HAT] = {28, 50, 3500, 6500, 1, 2, 0.5, 3},
        [D_OPEN] = {180, 280, 3300, 6500, 1, 8, 0.5, 3}, [D_SHAKE] = {45, 90, 3000, 6000, 12, 20, -3, -0.5},
    };
    for (uint32_t d = D_RIM; d < NDRUMS; d++) {
        double ms = 0.0, hz = 0.0, whole = 0.0, lean = 0.0, t, alike;
        now(env, NAME[d]);
        for (int k = 0; k < 12; k++) {
            start(env, 0.35f);
            one(d, 0.5f, 1.0);
            middle(0.0, 0.0);
            loudest(4.0, &t), whole += t / 12.0;
            dry(env, d, 0.5f);
            play(NULL, 0, 1.0, 128);
            middle(0.0, 0.0);
            loudest(4.0, &t), ms += t / 12.0, hz += colour() / 12.0;
            sides(0.0, 0.5, &t, &alike), lean += t / 12.0;
        }
        check("20 dB down after, ms", ms, WANT[d].ms0, WANT[d].ms1);
        check("       with its room", whole, WANT[d].ms0, WANT[d].ms1 + 50.0);
        check("its middle, Hz", hz, WANT[d].hz0, WANT[d].hz1);
        check("there after, ms", attack(env, d, 0.5f, 90.0), WANT[d].in0, WANT[d].in1);
        check("left over right, dB", lean, WANT[d].pan0, WANT[d].pan1);
    }
}

/* soft hits and loud ones, without the room; and equal ones. Each line is about the drum that does worst */
/* usual hits against a usual kick: like this the soft ones are just heard with app/sound.c and app/music.c playing. (They
 * were up to 16 dB softer once: most of them were hardly there, or not at all) */
static void balance(uint32_t env)
{
    static const struct { const char *what; uint32_t drum; float vel; double lo, hi; } HIT[7] = {
        {"", D_KICK, 0.7f, 0, 0}, {"a snare against a kick, LUFS over 125 ms", D_SNARE, 0.7f, -5, 2},
        {"       a ghost of it", D_SNARE, 0.15f, -26, -17}, {"       a rim", D_RIM, 0.36f, -17, -9},
        {"       a hat", D_HAT, 0.25f, -21, -13}, {"       an open hat", D_OPEN, 0.16f, -21, -10},
        {"       a shaker", D_SHAKE, 0.2f, -29.5, -20.5},
    };
    double loud[7] = {0};
    now(env, "balance");
    start(env, 0.35f);
    for (uint32_t i = 0; i < 7u; i++) {
        for (int k = 0; k < 16; k++)
            one(HIT[i].drum, HIT[i].vel, 0.5), listen(), loud[i] += lufs(0.0, 0.125) / 16.0;
        if (i)
            check(HIT[i].what, loud[i] - loud[0], HIT[i].lo, HIT[i].hi);
    }
}

static void touch(uint32_t env)
{
    static const float VEL[6] = {0.1f, 0.2f, 0.3f, 0.5f, 0.7f, 1.0f};
    static float keep[12][8192];
    span_t law = NONE, step = NONE, dark = NONE, brief = NONE, alike = NONE, same = NONE, first = NONE;
    now(env, "touch");
    for (uint32_t d = 0; d < NDRUMS; d++) {
        double loud[6] = {0}, hz[6] = {0}, ms[6] = {0}, pair[66], t;
        uint32_t n = 0;
        for (uint32_t i = 0; i < 6u; i++)
            for (int k = 0; k < 8; k++) {
                dry(env, d, VEL[i]);
                play(NULL, 0, 1.5, 128);
                widen(&first, highest(outl, 0, 1) / highest(outl, 0, len));
                middle(0.0, 0.0);
                loud[i] += loudest(10.0, &t) / 8.0, ms[i] += t / 8.0, hz[i] += colour() / 8.0;
            }
        widen(&law, loud[0] - loud[5]), widen(&dark, hz[0] / hz[5]), widen(&brief, ms[0] / ms[5]);
        for (uint32_t i = 1; i < 6u; i++)
            widen(&step, loud[i] - loud[i - 1u]);
        start(env, 0.35f);
        for (uint32_t i = 0; i < 12u; i++) {
            one(d, 0.6f, 1.5);
            memcpy(keep[i], outl, sizeof keep[i]);
            for (uint32_t j = 0; j < i; j++)
                pair[n++] = likeness(keep[i], keep[j], 8192);
        }
        qsort(pair, n, sizeof *pair, up);
        widen(&alike, pair[n / 2u]), widen(&same, pair[n - 1u]);
    }
    check("a hit of 0.1 against one of 1, dB: the least", law.lo, -29.0, -23.0);
    check("       the most", law.hi, -29.0, -23.0);
    check("each louder hit is louder by at least, dB", step.lo, 0.5, 12.0);
    check("a soft hit is darker: its middle over a full one's, the most", dark.hi, 0.4, 0.97);
    check("       and shorter: its length over a full one's, the most", brief.hi, 0.3, 1.0);
    check("the first frame over the peak, the most", first.hi, 0.0, 0.05);
    check("how alike two equal hits are, the middle of 66 pairs: the least", alike.lo, 0.6, 0.99);
    check("       the most", alike.hi, 0.6, 0.99);
    check("the two that are most alike are still not the same", same.hi, 0.6, 0.9995);
}

static double corner(double a, double b)         /* the highest of what is over 2 kHz between two times, dB: a click */
{
    double most = 0.0;
    middle(2000.0, 0.0);
    for (uint32_t k = at(a); k < at(b); k++)
        most = fmax(most, fabs(work[k]));
    return dB(most);
}
static void rules(void)
{
    static const uint32_t FRAME[10] = {0, 1, 15, 16, 17, 31, 100, 127, 300, 1000};
    static float keep[3][MOST / 32u];
    uint32_t wrong = 0, n;
    double diff = 0.0, a = 0.0, b = 0.0;
    snprintf(who, sizeof who, "rules");
    for (uint32_t d = 0; d < NDRUMS; d++)
        for (uint32_t i = 0, k; i < 10u; i++) {
            start(i % ENVS, 0.35f);
            beat_hit(FRAME[i], d, 0.7f);
            play(NULL, 0, 0.1, 128);
            for (k = 0; k < len - 1u && outl[k] == 0.0f && outr[k] == 0.0f && outf[k] == 0.0f; k++) {}
            wrong += k != FRAME[i];
        }
    check("hits that do not begin at the frame they were given", wrong, 0, 0);

    for (uint32_t block = 16; block <= 128u; block *= 2u) {
        n = pattern(0, 2, 68.0);
        bt_seed = 1;                     /* (the same chance each time) */
        start(0, 0.35f);
        play(score, n, 4.0, block);
        if (block == 16u)
            memcpy(keep[0], outl, len * 4u), memcpy(keep[1], outr, len * 4u), memcpy(keep[2], outf, len * 4u);
        for (uint32_t k = 0; k < len; k++)
            diff += fabsf(outl[k] - keep[0][k]) + fabsf(outr[k] - keep[1][k]) + fabsf(outf[k] - keep[2][k]);
    }
    check("blocks of 16, 32, 64 and 128 frames: the difference", diff, 0, 0);

    diff = 0.0;
    for (uint32_t env = 0; env < ENVS; env += 2u) {
        bt_seed = 1;
        start(0, 0.35f);
        one(D_KICK, 0.8f, 0.06);
        snd.env = env;
        play(NULL, 0, 1.0, 128);
        if (!env)
            memcpy(keep[0], outl, len * 4u);
        for (uint32_t k = 0; k < len; k++)
            diff += fabsf(outl[k] - keep[0][k]);
    }
    check("a kick rings out while the environment changes: the difference", diff, 0, 0);

    /* the same drum again ends the one before it in 3 ms, a closed hat an open one in 8, and neither clicks */
    for (uint32_t i = 0; i < 3u; i++) {
        static const struct { uint32_t old, new; double ms; const char *say; } CUT[3] = {
            {D_KICK, D_KICK, 3.0, "what is left of a kick 3.5 ms after another one, dB"},
            {D_SNARE, D_SNARE, 3.0, "       of a snare, after another one"},
            {D_OPEN, D_HAT, 8.0, "       of an open hat, 8.5 ms after a closed one"},
        };
        double from = 0.0805 + CUT[i].ms / 1000.0;
        for (uint32_t cut = 0; cut < 2u; cut++) {
            bt_seed = 1;
            dry(1, CUT[i].old, 0.8f);
            if (cut)
                beat_hit(at(0.08), CUT[i].new, 0.03f);
            play(NULL, 0, 1.0, 128);
            middle(0.0, 0.0);
            a = strength(work, from, from + 0.02) - (cut ? a : 0.0);
            b = cut ? corner(0.079, 0.092) - b : corner(0.0, 0.02);
        }
        check(CUT[i].say, a, -90.0, -15.0);
        check("       how sharp the cut is against its start (over 2 kHz), dB", b, -80.0, -3.0);
    }

    for (uint32_t i = 1; i <= 2u; i++) {             /* another kick while the first one sounds; then two at once */
        strike_t s[3] = {{0, D_KICK, 0.8f}, {at(0.3), D_KICK, 0.1f}, {at(0.3), D_KICK, 0.1f}};
        bt_seed = 1;
        start(0, 0.35f);
        play(s, i + 1u, 0.5, 128);
        b = corner(0.29, 0.31) - (i == 2u ? b : 0.0);
    }
    check("two hits of a drum at once cut the one before them no sharper than one, dB", b, -10.0, 3.0);

    start(0, 0.35f);
    one(D_SNARE, 1.0f, 0.05);
    beat_quiet();
    play(NULL, 0, 0.5, 128);
    check("after beat_quiet: 0", ends() + peak(), 0, 0);
    one(D_SNARE, 1.0f, 0.05);
    beat_quiet();
    one(D_SNARE, 1.0f, 0.5);
    check("a hit right after it is heard: its peak, dBFS", dB(peak()), -12.0, -8.0);
    start(0, 0.35f);
    one(D_KICK, 0.0f, 0.5);
    check("a hit of no strength: 0", ends() + peak(), 0, 0);
    for (uint32_t i = 0; i < 60u; i++)
        score[i] = (strike_t){at(0.02 * (i / 6u)), i % 6u, 1.0f};
    start(0, 1.0f);
    play(score, 60, 2.0, 64);
    check("all the drums at once, ten times in 0.2 s: the peak, dBFS", dB(peak()), -12.0, -8.0);
}

/* ---------------------------------------------------------------- the air --- */
static double moves(double secs, double all)     /* the most its loudness (of 3 s) moves within `secs`, dB */
{
    double most = 0.0;
    for (double t = 0.0; t + secs + 3.0 < all; t += 0.5) {
        span_t s = NONE;
        for (double u = 0.0; u <= secs; u += 0.5)
            widen(&s, lufs(t + u, 3.0));
        most = fmax(most, s.hi - s.lo);
    }
    return most;
}
static double steady_tone(void)          /* how far any pitch from 40 to 140 Hz stands out of those beside it, dB */
{
    double p[111] = {0}, most = -99.0;
    for (int i = 0; i <= 110; i++) {
        double c = 2.0 * cos(2.0 * M_PI * (35 + i) / RATE), a = 0.0, b = 0.0, t;
        for (uint32_t k = 0; k < len; k++) {
            t = outl[k] + c * a - b, b = a, a = t;
            if (k % 22050u == 22049u)
                p[i] += a * a + b * b - c * a * b, a = b = 0.0;
        }
    }
    for (int i = 5; i <= 105; i++) {
        double beside = -p[i];
        for (int j = i - 5; j <= i + 5; j++)
            beside += p[j];
        most = fmax(most, 10.0 * log10(10.0 * p[i] / beside));
    }
    return most;
}
static double swell(void)                /* the hiss (over 5 kHz) in the first half of each turn over the second, dB */
{
    static double e[2][MOST / 64u];
    uint32_t n[2] = {0}, before = at(6.0) / 64u * 64u;
    middle(5000.0, 0.0);
    for (uint32_t k = 0; k < len; k += 64u) {
        int half = fmod((k + before) / RATE / 1.8, 1.0) >= 0.5;
        double s = 0.0;
        for (uint32_t j = k; j < k + 64u; j++)
            s += work[j] * work[j];
        e[half][n[half]++] = s;
    }
    for (int half = 0; half < 2; half++)             /* (the middle one of all the pieces: dust does not count) */
        qsort(e[half], n[half], sizeof(double), up);
    return 10.0 * log10(e[0][n[0] / 2u] / e[1][n[1] / 2u]);
}
static void air(uint32_t env, const char *dir)
{
    static const double LOUD[ENVS] = {-38.0, -38.0, -34.0};
    static const struct { double lo, hi; const char *say; } BAND[ENVS] = {
        {150, 700, "what is between 150 and 700 Hz, of the whole, dB"},
        {50, 250, "what is between 50 and 250 Hz, of the whole, dB"},
        {1000, 6000, "what is between 1 and 6 kHz, of the whole, dB"},
    };
    double all, wear[3], lean, alike, pings = 0.0;
    span_t side = NONE;
    now(env, "air");
    start(env, 0.35f);
    air_for(6.0), air_for(150.0);
    listen();
    check("loudness, LUFS", lufs(0.0, 149.9), LOUD[env] - 1.0, LOUD[env] + 1.0);
    check("the most it swells or sinks within 10 s, dB", moves(10.0, 149.9), 0.0, env ? 2.0 : 3.0);   /* (0 moves more) */
    check("       within 20 s", moves(20.0, 149.9), 0.0, env ? 2.0 : 4.0);
    check("highest peak, dBFS", dB(peak()), -34.0, -24.0);
    check("mean (DC), dBFS", dB(fabs(mean(outl)) + fabs(mean(outr))), -200.0, -60.0);
    for (double t = 0.0; t < 145.0; t += 3.0)
        sides(t, t + 3.0, &lean, &alike), widen(&side, lean);
    check("it wanders between left and right by, dB", side.hi - side.lo, 0.5, 9.0);
    sides(0.0, 149.9, &lean, &alike);
    check("left over right in all, dB", lean, -2.0, 2.0);
    check("how alike left and right are: 1 the same", alike, -0.1, 0.2);
    middle(0.0, 0.0), all = strength(work, 0.0, 149.9);
    middle(BAND[env].lo, BAND[env].hi);
    check(BAND[env].say, strength(work, 0.0, 149.9) - all, -5.0, 0.0);
    check("how far a steady tone would stand out, dB", steady_tone(), 0.0, 3.0);
    if (env < 2u) {                      /* (the third one's air covers it) */
        check("the hiss swells with each turn of the record by, dB", swell(), 0.3, 1.2);
        check("       what is over 5 kHz, of the whole, dB", strength(work, 0.0, 149.9) - all, -12.7, -9.7);
    }
    len = at(30.0);
    wav(dir, "air", env);
    for (int i = 0; i < 3; i++) {
        start(env, i == 1 ? 0.35f : 0.5f * (float)i);
        air_for(4.0), air_for(100.0);
        listen(), wear[i] = lufs(0.0, 99.9);
    }
    check("wear 0.35 is louder than 0 by, dB", wear[1] - wear[0], 0.5, 5.0);
    check("       1 than 0.35", wear[2] - wear[1], 1.0, 6.0);
    start(env, 0.35f);
    for (uint32_t k = 0; k < at(100.0); k += 64u) {
        float l[64] = {0}, r[64] = {0}, was = ar.ping_due;
        air_render(l, r, 64);
        pings += (ar.ping_due > was) * 0.01;
    }
    check("short soft rings a second", pings, env == 2u ? 1.2 : 0.0, env == 2u ? 2.4 : 0.0);
}

/* the dust alone, ten minutes of it. A tick is what has 4 ms of nothing before it */
static void dust(void)
{
    static const struct { float wear; double least, most, top0, top1; } WANT[3] = {
        {0.0f, 0.02, 0.8, -60, -38}, {0.35f, 2.5, 9.0, -40, -30}, {1.0f, 9.0, 30.0, -32, -22},
    };
    static double size[40000];
    for (int i = 0; i < 3; i++) {
        uint32_t n = 0, spots = 0, was[AR_SPOTS] = {0};
        double heard = -1.0, last = 0.0, gap = 0.0, gap2 = 0.0, ten[60] = {0}, seen[AR_SPOTS] = {0};
        span_t turn = NONE, busy = NONE;
        snprintf(who, sizeof who, "dust %.2f", (double)WANT[i].wear);
        start(0, WANT[i].wear);
        for (uint32_t k = 0; k < at(600.0); k += 64u) {
            float l[64] = {0}, r[64] = {0};
            ar_dust(64.0f / HS), ar_pings(l, r, 64);
            for (uint32_t j = 0; j < 64u; j++) {
                double x = fmax(fabsf(l[j]), fabsf(r[j])), t = (k + j) / RATE;
                if (x < 1e-5)
                    continue;
                if (t > heard + 0.004) {
                    gap += t - last, gap2 += (t - last) * (t - last), last = t;
                    ten[(int)(t / 10.0) % 60]++, size[n++] = 0.0;
                }
                size[n - 1u] = fmax(size[n - 1u], x), heard = t;
            }
            for (uint32_t j = 0; j < AR_SPOTS; j++) {            /* a spot ticks: how long since it did so before */
                if (ar.spot[j].turns + 1u == was[j]) {
                    if (seen[j] > 0.0)
                        widen(&turn, k / RATE - seen[j]);
                    seen[j] = k / RATE, spots++;
                } else if (ar.spot[j].turns > was[j]) {
                    seen[j] = 0.0;
                }
                was[j] = ar.spot[j].turns;
            }
        }
        for (int j = 0; j < 60; j++)
            widen(&busy, ten[j]);
        qsort(size, n, sizeof *size, up);
        gap /= n, gap2 = sqrt(gap2 / n - gap * gap);
        check("ticks a second", n / 600.0, WANT[i].least, WANT[i].most);
        check("the largest, dBFS", dB(size[n - 1u]), WANT[i].top0, WANT[i].top1);
        check("the middle one, under the largest by, dB", dB(size[n - 1u]) - dB(size[n / 2u]), 12.0, 45.0);
        if (!i)
            continue;
        check("how uneven the times between are: 0 a clock, 1 by chance", gap2 / gap, 0.8, 1.7);
        check("the busiest 10 s over the quietest", busy.hi / busy.lo, 2.0, 12.0);
        check("ticks that come round with the record", spots, 20.0, 1500.0);
        check("       after at least, s", turn.lo, 1.795, 1.805);
        check("       and at most", turn.hi, 1.795, 1.805);
    }
}

static void melt(void)                   /* from one outside to another */
{
    double most = 0.0;
    snprintf(who, sizeof who, "melting");
    start(0, 0.35f);
    air_for(6.0);
    snd.env = 2;
    air_for(2.8);
    check("a new environment, after 2.8 s: how much of the old one is there", ar.here[0], 0.01, 0.15);
    air_for(0.3);
    check("       after 3.1 s: 0", ar.here[0], 0.0, 0.0);
    start(0, 0.35f);
    air_for(6.0);
    snd.env = 2;
    air_for(8.0);
    listen();
    for (double t = 0.1; t < 7.5; t += 0.1)
        most = fmax(most, fabs(lufs(t, 0.4) - lufs(t - 0.1, 0.4)));
    check("the most its loudness changes in 0.1 s, dB", most, 0.0, 1.5);
    check("its loudness once there, LUFS", lufs(3.5, 4.4), -35.2, -32.8);
}

static void cost(void)                   /* limits that only a mistake would reach: this computer is not the FM-1 */
{
    uint32_t n = pattern(1, BARS, 74.0);
    clock_t c;
    snprintf(who, sizeof who, "cost");
    start(1, 0.35f);
    c = clock();
    play(score, n, 100.0, 64);
    check("64 frames of the beat, us on this computer", (double)(clock() - c) * 64e6 / CLOCKS_PER_SEC / len, 0, 60);
    c = clock();
    air_for(100.0);
    check("       of the air", (double)(clock() - c) * 64e6 / CLOCKS_PER_SEC / len, 0, 30);
    check("memory, bytes", sizeof bt + sizeof ar, 0, 4096);
    check("       in the pool", sizeof bt_line + sizeof bt_hit, 0, 24576);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    (void)snd_view, (void)mus_view;
    for (uint32_t env = 0; env < ENVS; env++)
        beat(env, dir), kick(env), snare(env), others(env), balance(env), touch(env), air(env, dir);
    rules();
    dust();
    melt();
    cost();
    snprintf(who, sizeof who, "all");
    check("frames that are no number, or far too loud", broken, 0, 0);
    check("values so near to 0 that a computer gets slow", tiny, 0, 0);
    printf(failed ? "FAILED\n" : "all passed\n");
    return failed;
}
