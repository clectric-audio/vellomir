/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* Plays the sound (app/sound.c with app/beat.c) without the platform and measures what comes out. From the repo's root:
 *   mkdir -p app/build/tests && cc -std=gnu99 -O2 -ffp-contract=off -Wall -Wextra -Wno-unused-function \
 *       -Iapp -Ifm1-base/include tests/sound_test.c -lm -o app/build/tests/sound_test && \
 *       app/build/tests/sound_test app/build/tests
 * Every line is a measurement and the limits it has to keep; exit 1 when one is missed. What was played is left in
 * that folder as WAV files, to listen to. With a word after it, it only measures how loud everything is: the levels in
 * app/sound.c (INST, THROAT) are set by that. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef __ELF__                          /* what the pool holds at boot is anything: test_junk fills it */
#define PLAT_POOL __attribute__((section("pool")))
extern char __start_pool[], __stop_pool[];
#else
#define PLAT_POOL
#endif
#include "fastmath.h"
#include "vellomir.h"
#include "beat.c"
#include "sound.c"

/* ------------------------------------------------------------- playing it --- */
#define SEC 44100u
#define BLOCK 256u
static float out[2u * SEC * 100u];       /* what was played, left and right, 1.0 full scale */
static uint32_t frames;                  /* how much of it there is */
static uint32_t block = BLOCK;           /* frames asked for in one go: 32 .. BLOCK */
static float master = 1.0f;              /* MASTER */
static float il[HN], ir[HN], zero[HN];   /* for a stage looked at by itself: a block, left and right; silence */
static const char *dir = ".";
static int missed;

typedef struct { uint32_t at; uint8_t kind, part, note; float vel, len; } todo_t;      /* kind: 0 a drum, 1 on, 2 off */
static todo_t todo[8192];
static uint32_t todos, done;

static void add(float t, uint8_t kind, uint32_t part, int32_t note, float vel, float len)
{
    todo_t e = {(uint32_t)(t * 44100.0f + 0.5f), kind, (uint8_t)part, (uint8_t)note, vel, len};
    uint32_t i = todos++;
    for (; i && todo[i - 1u].at > e.at; i--)
        todo[i] = todo[i - 1u];
    todo[i] = e;
}
static void on(float t, uint32_t part, int32_t note, float vel, float len) { add(t, 1, part, note, vel, len); }
static void off(float t, uint32_t part, int32_t note) { add(t, 2, part, note, 0.0f, 0.0f); }

static float env_start(uint32_t env, uint32_t s)     /* what setting s starts from in this environment (app.c) */
{
    for (uint32_t i = 0; i < 8u && ENV_DEF[env][i].s; i++)
        if (ENV_DEF[env][i].s == s)
            return (float)ENV_DEF[env][i].v;
    return (float)SET[s].def;
}
/* the environment as the app starts it, only layer `solo` on (-1 all of them, -2 none) */
static void set(uint32_t env, int32_t solo)
{
    snd.env = env, snd.beat = 60.0f / env_start(env, S_TEMPO);
    snd.tone = 0.01f * env_start(env, S_TONE), snd.space = 0.01f * env_start(env, S_SPACE);
    snd.wear = 0.01f * env_start(env, S_WEAR);
    snd.keys = 0.7f, snd.near = 1.0f, snd.run = 1.0f, snd.tide_tone = 0.0f;
    for (int32_t i = 0; i < NLAYERS; i++)
        snd.level[i] = solo == -1 || solo == i ? 0.7f : 0.0f, snd.tide[i] = 1.0f;
}
/* a new instrument, everything where it belongs already */
static void fresh(uint32_t env, int32_t solo)
{
    static int32_t lr[2u * BLOCK];
    set(env, solo);
    memset(&sd, 0, sizeof sd);
    snd_press(-1, 0.0f);
    sd_evs = 0;
    sd_dice = 0x2545F491u;
    snd_init();
    for (uint32_t i = 0; i < 2u * SEC / BLOCK; i++)
        snd_render(lr, BLOCK, 1.0f);
    frames = todos = done = 0;
}
static void play(float s)                /* s seconds more, with what is to do in them */
{
    static int32_t lr[2u * BLOCK];
    uint32_t end = frames + ((uint32_t)(s * 44100.0f) + block - 1u) / block * block;
    for (; frames < end && frames + block <= sizeof out / sizeof *out / 2u; frames += block) {
        for (; done < todos && todo[done].at < frames + block; done++) {
            const todo_t *e = &todo[done];
            uint32_t at = e->at > frames ? e->at - frames : 0u;
            if (e->kind == 0)
                snd_drum(at, e->part, e->vel);
            else if (e->kind == 1)
                snd_on(at, e->part, e->note, e->vel, e->len);
            else
                snd_off(at, e->part, e->note);
        }
        snd_render(lr, block, master);
        for (uint32_t i = 0; i < 2u * block; i++)
            out[2u * frames + i] = (float)lr[i] * (1.0f / 8388608.0f);
    }
}
static void keep(const char *name)       /* a 16-bit WAV of it */
{
    char path[512];
    uint32_t bytes = 4u * frames;
    uint32_t h[11] = {0x46464952u, 36u + bytes, 0x45564157u, 0x20746D66u, 16u, 0x00020001u, SEC, 4u * SEC, 0x00100004u,
                      0x61746164u, bytes};
    FILE *f;
    snprintf(path, sizeof path, "%s/%s.wav", dir, name);
    f = fopen(path, "wb");
    if (!f) {
        printf("cannot write %s\n", path);
        missed++;
        return;
    }
    fwrite(h, 4, 11, f);
    for (uint32_t i = 0; i < 2u * frames; i++) {
        int16_t v = (int16_t)lrintf(out[i] * 32767.0f);
        fwrite(&v, 2, 1, f);
    }
    fclose(f);
}

/* ----------------------------------------------------------- measuring it --- */
static void check(const char *what, float v, float lo, float hi)
{
    int ok = v >= lo && v <= hi;
    printf("%s %-62s %9.2f   (%g .. %g)\n", ok ? "ok  " : "MISS", what, v, lo, hi);
    missed += !ok;
}
static float db(float x) { return 20.0f * log10f(x + 1e-12f); }
static float mean_sq(uint32_t a, uint32_t b, uint32_t c)      /* frames a to b of side c (2: both, as one) */
{
    float sum = 0.0f;
    for (uint32_t i = a; i < b; i += 4096u) {      /* (in pieces: a float holds seven digits) */
        float s = 0.0f;
        for (uint32_t j = i; j < b && j < i + 4096u; j++) {
            float x = c < 2u ? out[2u * j + c] : 0.5f * (out[2u * j] + out[2u * j + 1u]);
            s += x * x;
        }
        sum += s;
    }
    return sum / (float)(b - a);
}
static float level_db(float from, float to)      /* both channels, dB */
{
    uint32_t a = (uint32_t)(from * 44100.0f), b = (uint32_t)(to * 44100.0f);
    return 10.0f * log10f(0.5f * (mean_sq(a, b, 0) + mean_sq(a, b, 1)) + 1e-20f);
}
static float peak(void)
{
    float p = 0.0f;
    for (uint32_t i = 0; i < 2u * frames; i++)
        p = fmaxf(p, fabsf(out[i]));
    return p;
}

/* loudness as broadcasters measure it (ITU-R BS.1770: a shelf, a high-pass, the power of both sides), LUFS */
static float power[1024];                /* of each tenth of a second */
static uint32_t weigh(void)              /* fills it, and says how many */
{
    float z[2][4] = {{0}};
    uint32_t tenth = SEC / 10u, n = frames / tenth;
    for (uint32_t k = 0; k < n && k < 1024u; k++) {
        float s = 0.0f;
        for (uint32_t i = k * tenth; i < (k + 1u) * tenth; i++)
            for (uint32_t c = 0; c < 2u; c++) {
                float x = out[2u * i + c], y = 1.5308412f * x + z[c][0], q;
                z[c][0] = -2.6509799f * x + 1.6636551f * y + z[c][1];
                z[c][1] = 1.1690790f * x - 0.7125954f * y;
                q = y + z[c][2];
                z[c][2] = -2.0f * y + 1.9891696f * q + z[c][3];
                z[c][3] = y - 0.9891990f * q;
                s += q * q;
            }
        power[k] = s / (float)tenth;
    }
    return n;
}
static float lufs(float p) { return -0.691f + 10.0f * log10f(p + 1e-20f); }
static float loudness(float from, float to, float win)      /* the loudest `win` seconds that start from .. to */
{
    float best = 0.0f;
    uint32_t n = weigh(), w = (uint32_t)(win * 10.0f + 0.5f);
    for (uint32_t k = (uint32_t)(from * 10.0f); k + w <= n && (float)k <= to * 10.0f; k++) {
        float s = 0.0f;
        for (uint32_t i = 0; i < w; i++)
            s += power[k + i];
        best = fmaxf(best, s / (float)w);
    }
    return lufs(best);
}
static float while_it_sounds(void)       /* all of it, but for what is 10 dB under the rest */
{
    float mean = 0.0f;
    uint32_t n = weigh();
    for (uint32_t pass = 0; pass < 2u; pass++) {
        float least = pass ? 0.1f * mean : 1e-7f, sum = 0.0f;
        uint32_t many = 0;
        for (uint32_t k = 0; k + 4u <= n; k++) {
            float p = 0.25f * (power[k] + power[k + 1u] + power[k + 2u] + power[k + 3u]);
            if (p > least)
                sum += p, many++;
        }
        mean = sum / fmaxf((float)many, 1.0f);
    }
    return lufs(mean);
}

/* the spectrum of N frames from second t (both sides as one, a Hann window): the amplitude of a sine in its bin */
#define N 262144u                        /* 6 s: 0.17 Hz a bin */
static float re[N], im[N], mag[N / 2u];
static void spectrum(float t, uint32_t n)
{
    uint32_t a = (uint32_t)(t * 44100.0f), i, j = 0, len;
    memset(im, 0, sizeof im);
    for (i = 0; i < n; i++) {
        float x = a + i < frames ? 0.5f * (out[2u * (a + i)] + out[2u * (a + i) + 1u]) : 0.0f;
        re[i] = x * (0.5f - 0.5f * cosf(2.0f * FM_PI * (float)i / (float)n));
    }
    for (i = 1; i < n; i++) {
        uint32_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            float x = re[i];
            re[i] = re[j], re[j] = x;
        }
    }
    for (len = 2; len <= n; len <<= 1)
        for (j = 0; j < len / 2u; j++) {
            float c = cosf(2.0f * FM_PI * (float)j / (float)len), s = -sinf(2.0f * FM_PI * (float)j / (float)len);
            for (i = j; i < n; i += len) {
                uint32_t k = i + len / 2u;
                float x = re[k] * c - im[k] * s, y = re[k] * s + im[k] * c;
                re[k] = re[i] - x, im[k] = im[i] - y;
                re[i] += x, im[i] += y;
            }
        }
    for (i = 0; i < n / 2u; i++)
        mag[i] = 4.0f / (float)n * sqrtf(re[i] * re[i] + im[i] * im[i]);
}
static float hz_of(float note) { return 440.0f * powf(2.0f, (note - 69.0f) / 12.0f); }
static float strongest(float lo, float hi, uint32_t n)      /* the strongest line from lo to hi Hz */
{
    uint32_t a = (uint32_t)(lo * (float)n / 44100.0f), b = (uint32_t)(hi * (float)n / 44100.0f) + 1u, k = a;
    for (uint32_t i = a; i <= b && i < n / 2u; i++)
        if (mag[i] > mag[k])
            k = i;
    return mag[k];
}
static float power_at(float hz, uint32_t n)      /* what is there within half a semitone of hz, dB */
{
    float sum = 1e-20f;
    for (uint32_t i = (uint32_t)(hz * 0.972f * (float)n / 44100.0f); (float)i * 44100.0f / (float)n < hz * 1.029f; i++)
        sum += mag[i] * mag[i];
    return 10.0f * log10f(sum);
}
static float band(float lo, float hi, uint32_t n)      /* what is there from lo to hi Hz (half rate), dB */
{
    float p = 1e-20f;
    for (uint32_t i = (uint32_t)(lo * (float)n / HS); (float)i < hi * (float)n / HS; i++)
        p += mag[i] * mag[i];
    return 10.0f * log10f(p);
}
static float centre(float lo, float hi, uint32_t n)      /* where the middle of the power from lo to hi Hz is, Hz */
{
    float a = 0.0f, b = 0.0f;
    for (uint32_t i = (uint32_t)(lo * (float)n / 44100.0f); i < n / 2u && (float)i * 44100.0f / (float)n < hi; i++)
        a += mag[i] * mag[i] * (float)i, b += mag[i] * mag[i];
    return a / b * 44100.0f / (float)n;
}
/* something looked at every 20 ms, and how far it swings to each side, hz times a second */
static float way[4096];
static uint32_t ways;
static float swings(float hz)
{
    float a = 0.0f, b = 0.0f, mean = 0.0f;
    for (uint32_t i = 0; i < ways; i++)
        mean += way[i] / (float)ways;
    for (uint32_t i = 0; i < ways; i++) {
        float w = (way[i] - mean) * (1.0f - cosf(2.0f * FM_PI * (float)i / (float)ways));
        float ph = 2.0f * FM_PI * fmodf(0.02f * hz * (float)i, 1.0f);
        a += w * cosf(ph), b += w * sinf(ph);
    }
    return 2.0f * sqrtf(a * a + b * b) / (float)ways;
}
/* how far the pitch of a tone of about hz strays from its middle, cents: its phase, every 20 ms. `out` holds `rate`
 * frames a second */
static float strays(float from, float to, float hz, float rate)
{
    float a = 0.0f, b = 0.0f, was = 0.0f, lo = 1e9f, hi = -1e9f;
    uint32_t n = 0, k = 0, w = (uint32_t)(0.02f * rate);
    ways = 0;
    for (uint32_t i = (uint32_t)(from * rate); i < (uint32_t)(to * rate); i++) {
        float turns = (float)i * (hz / rate), ph = 2.0f * FM_PI * (turns - floorf(turns));
        float x = out[2u * i] + out[2u * i + 1u], win = 0.5f - 0.5f * cosf(2.0f * FM_PI * (float)n / (float)w);
        a += win * x * cosf(ph), b += win * x * sinf(ph);
        if (++n == w) {
            float now = atan2f(a, b), d = now - was;
            d -= 2.0f * FM_PI * roundf(d / (2.0f * FM_PI));
            if (++k > 2u)
                lo = fminf(lo, d), hi = fmaxf(hi, d), way[ways++ & 4095u] = d / (2.0f * FM_PI * 0.02f * hz) * 1731.0f;
            was = now, a = b = 0.0f, n = 0;
        }
    }
    return (hi - lo) * 0.5f / (2.0f * FM_PI * 0.02f * hz) * 1731.0f;
}
/* what is there more than `far` Hz away from hz, dB to all of it */
static float beside(float hz, float far, uint32_t n)
{
    float all = 0.0f, off = 0.0f;
    for (uint32_t i = 1; i < n / 2u; i++) {
        all += mag[i] * mag[i];
        if (fabsf((float)i * 44100.0f / (float)n - hz) > far)
            off += mag[i] * mag[i];
    }
    return 10.0f * log10f(off / all + 1e-20f);
}
static void hiss(float *x)
{
    static uint32_t seed;
    for (uint32_t i = 0; i < HN; i++) {
        seed = seed * 1664525u + 1013904223u;
        x[i] = 0.1f * (float)(int32_t)seed / 2147483648.0f;
    }
}

/* clicks: what is there over 6 kHz in the loudest millisecond, dB; a note, a pad, a voice has next to nothing there.
 * usual: what all but one in a hundred stay under */
static float usual;
static int by_size(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return (x > y) - (x < y);
}
static float clicks(float from, float to)
{
    static float each[100000];
    uint32_t many = 0;
    float z[4][2] = {{0}}, best = 0.0f, s = 0.0f;
    uint32_t a = (uint32_t)(from * 44100.0f), b = (uint32_t)(to * 44100.0f), n = 0;
    for (uint32_t i = a > 4410u ? a - 4410u : 0u; i < b && i < frames; i++) {
        float x = 0.5f * (out[2u * i] + out[2u * i + 1u]);
        for (uint32_t k = 0; k < 4u; k++) {      /* four high-passes of the second order at 6 kHz */
            const float g = 0.4557f, r = k & 1u ? 1.8478f : 0.7654f;
            const float h = (x - (r + g) * z[k][0] - z[k][1]) / (1.0f + r * g + g * g);
            float bp = g * h + z[k][0], lp = g * bp + z[k][1];
            z[k][0] = g * h + bp, z[k][1] = g * bp + lp;
            x = h;
        }
        s += x * x;
        if (++n == 44u) {
            if (i > a + 44u)
                best = fmaxf(best, s / 44.0f), each[many++] = s / 44.0f;
            s = 0.0f, n = 0;
        }
    }
    qsort(each, many, sizeof *each, by_size);
    usual = many ? 10.0f * log10f(each[many * 99u / 100u] + 1e-20f) : -200.0f;
    return 10.0f * log10f(best + 1e-20f);
}

/* -------------------------------------------------- what it usually plays --- */
/* four chords for each environment, their basses, and what else fits */
static const uint8_t CHORD[ENVS][4][5] = {
    {{50, 57, 60, 65, 64}, {50, 57, 60, 62, 65}, {50, 55, 58, 62, 69}, {52, 57, 62, 67, 64}},
    {{50, 53, 60, 64, 67}, {50, 55, 60, 65, 69}, {52, 55, 60, 62, 67}, {52, 55, 60, 64, 67}},
    {{53, 57, 60, 64, 69}, {53, 57, 60, 62, 69}, {50, 53, 58, 60, 65}, {53, 57, 60, 64, 67}},
};
static const uint8_t DEEP[ENVS][4] = {{38, 34, 31, 33}, {38, 31, 36, 33}, {38, 34, 31, 29}};
static const uint8_t FIT[ENVS][10] = {
    {50, 53, 57, 60, 62, 64, 65, 67, 69, 74},
    {57, 60, 64, 65, 67, 69, 71, 72, 74, 79},
    {55, 57, 60, 62, 64, 65, 67, 69, 72, 74},
};
static uint32_t dice;
static float among(float a, float b)
{
    dice = dice * 1664525u + 1013904223u;
    return a + (b - a) * (float)(dice >> 8) * (1.0f / 16777216.0f);
}

static void pads(uint32_t env, float to)
{
    float four = 16.0f * snd.beat;
    for (uint32_t c = 0; (float)c * four < to; c++)
        for (uint32_t i = 0; i < 5u; i++) {
            const uint8_t *now = CHORD[env][c % 4u], *was = CHORD[env][(c + 3u) % 4u];
            float t = (float)c * four + 0.25f * snd.beat * (float)i;
            if (!c || !memchr(was, now[i], 5))
                on(t, P_PAD, now[i], 0.55f, 0.0f);
            if (c && !memchr(now, was[i], 5))
                off(t, P_PAD, was[i]);
        }
}
static void basses(uint32_t env, float to)
{
    static const float CELL[ENVS][6][3] = {      /* beat, how long, how hard; two bars */
        {{0, 3.2f, 0.75f}, {3.5f, 0.45f, 0.45f}, {4, 2.6f, 0.7f}, {7, 0.9f, 0.5f}},
        {{0, 0.9f, 0.8f}, {1.5f, 0.45f, 0.5f}, {2.5f, 1.2f, 0.65f}, {4, 0.9f, 0.75f}, {6.5f, 0.5f, 0.5f},
         {7, 0.8f, 0.6f}},
        {{0, 2.4f, 0.85f}, {3.25f, 0.6f, 0.6f}, {4, 1.7f, 0.8f}, {6.25f, 0.5f, 0.55f}, {6.75f, 1.0f, 0.7f}},
    };
    for (uint32_t bars = 0; (float)bars * 8.0f * snd.beat < to; bars++)
        for (uint32_t i = 0; i < 6u && CELL[env][i][1] > 0.0f; i++)
            on(((float)bars * 8.0f + CELL[env][i][0]) * snd.beat + 0.008f, P_BASS, DEEP[env][bars / 2u % 4u],
               CELL[env][i][2] * among(0.95f, 1.05f), CELL[env][i][1] * snd.beat);
}
static void loops(uint32_t env, float to, uint32_t which)      /* (which of the many it could be) */
{
    static const uint8_t LONG[ENVS][5] = {{17, 23, 29, 37}, {11, 13, 17, 19, 23}, {13, 17, 23, 29}};
    dice = 77u + env + 1000u * which;
    for (uint32_t k = 0; k < 5u && LONG[env][k]; k++)
        for (uint32_t q = 0; q < (env == 2u ? 1u : 2u - (k & 1u)); q++) {
            float step = snd.beat * (env == 1u ? 0.25f : 0.5f), v = among(0.3f, 0.65f);
            float at = floorf(among(0.0f, (float)LONG[env][k]));
            uint8_t note = FIT[env][(k * 3u + q * 2u) % 10u];
            if (env == 2u && (k & 1u))
                v *= 0.5f;               /* (backwards) */
            for (float t = at * step; t < to; t += step * (float)LONG[env][k]) {
                float hard = v * among(0.85f, 1.1f);      /* (one after the other: the same with every compiler) */
                on(t + among(0.0f, 0.008f), P_LOOPS, note, hard, 1.5f * snd.beat);
            }
        }
}
static void voices(uint32_t env, float to)
{
    static const uint8_t LINE[ENVS][4] = {{57, 55, 53, 50}, {76, 74, 72, 69}, {65, 64, 60, 57}};
    dice = 7u + env;
    for (float t = 0.0f; t < to; t += 9.0f)
        for (uint32_t k = 0; k < 4u && t < to; k++) {
            float len = among(1.6f, 2.8f);
            on(t, P_VOICE, LINE[env][k], among(0.5f, 0.75f), len + 0.1f);
            t += len;
        }
}
static void hands(float to, uint32_t part, float vel)
{
    static const uint8_t LINE[8] = {62, 65, 69, 67, 64, 60, 57, 62};
    uint32_t i = 0;
    for (float t = 0.0f; t < to; t += snd.beat)
        on(t, part, LINE[i++ & 7u], vel, 0.9f * snd.beat);
}
static void beats(uint32_t env, float to)
{
    static const uint8_t KICK[ENVS][3] = {{0, 7, 10}, {0, 6, 10}, {0, 3, 10}};
    for (uint32_t bar = 0; (float)bar * 4.0f * snd.beat < to; bar++) {
        float t = (float)bar * 4.0f * snd.beat, s = 0.25f * snd.beat;
        add(t, 0, D_KICK, 0, 0.8f, 0.0f);
        add(t + s * (float)KICK[env][1], 0, D_KICK, 0, 0.45f, 0.0f);
        add(t + s * (float)KICK[env][2], 0, D_KICK, 0, 0.7f, 0.0f);
        add(t + s * 8.0f + 0.011f, 0, env == 1u ? D_RIM : D_SNARE, 0, 0.65f, 0.0f);
        for (uint32_t i = 0; i < 8u; i++)
            add(t + s * 2.0f * (float)i, 0, env == 1u ? D_SHAKE : D_HAT, 0, among(0.2f, 0.35f), 0.0f);
    }
}
static void everything(uint32_t env, float to)
{
    pads(env, to);
    basses(env, to);
    loops(env, to, 0);
    voices(env, to);
    beats(env, to);
}

/* --------------------------------------------------------------- the tests --- */
static const char *const PART[NPARTS] = {"bass", "pad", "loops", "voice", "keys", "kept notes"};
static const uint8_t LAYER_OF[NPARTS] = {L_BASS, L_PAD, L_LOOPS, L_VOICE, L_DUST, L_DUST};
static char text[128];
#define SAY(...) (snprintf(text, sizeof text, __VA_ARGS__), text)

/* a part by itself, bright and close, on a new record: what it is, without the room */
static void alone(uint32_t env, uint32_t part)
{
    fresh(env, part < P_KEYS ? LAYER_OF[part] : -2);
    snd.tone = 1.0f, snd.space = 0.0f, snd.wear = 0.0f;
    play(1.0f);
    frames = 0;
}

static void test_loudness(uint32_t env)
{
    static const float SHOULD[NPARTS] = {-20.5f, -21, -23, -24.5f, -20, -24.5f};
    float air = env == 2u ? -34.0f : -38.5f, hi = 0.0f, held = 1.0f;
    uint32_t n, helds = 0;
    for (uint32_t part = 0; part < NPARTS; part++) {
        float seen = 0.0f, v = 0.0f;
        uint32_t times = part == P_LOOPS ? 4u : 1u;      /* (they are never the same: four of them, the mean) */
        for (uint32_t k = 0; k < times; k++) {
            float most = 0.0f;
            fresh(env, part < P_KEYS ? LAYER_OF[part] : -2);
            if (part == P_BASS)
                basses(env, 48.0f);
            if (part == P_PAD)
                pads(env, 48.0f);
            if (part == P_LOOPS)
                loops(env, 48.0f, k);
            if (part == P_VOICE)
                voices(env, 95.0f);
            if (part >= P_KEYS)
                hands(48.0f, part, part == P_KEYS ? 0.8f : 0.6f);
            for (uint32_t i = 0; i < (part == P_VOICE ? 950u : 480u); i++) {
                play(0.1f);
                most = fmaxf(most, part < P_KEYS ? snd_view.layer[LAYER_OF[part]] : snd_view.keys);
            }
            v += (part == P_VOICE ? while_it_sounds() : loudness(8.0f, 8.0f, 38.0f)) / (float)times;
            seen += most / (float)times;
        }
        check(SAY("environment %u: the %s alone, LUFS", env + 1u, PART[part]), v, SHOULD[part] - 1.5f,
              SHOULD[part] + 1.5f);
        if (part != P_KEPT)
            check(SAY("    for the picture that is at most"), seen, 0.38f, 0.9f);
        keep(SAY("%.4s%u", PART[part], env + 1u));
    }
    for (uint32_t lay = L_BEAT; lay <= L_DUST; lay += L_DUST - L_BEAT) {
        float seen = 0.0f;
        fresh(env, (int32_t)lay);
        if (lay == L_BEAT)
            beats(env, 48.0f);
        for (uint32_t i = 0; i < 480u; i++)
            play(0.1f), seen = fmaxf(seen, snd_view.layer[lay]);
        printf("     environment %u: the %s alone, LUFS %35.2f   (beat.c's: about %.0f)\n", env + 1u,
               lay ? "dust" : "beat", loudness(8.0f, 8.0f, 38.0f), lay ? air : -21.0f);
        check("    for the picture that is at most", seen, 0.35f, 0.9f);
    }
    fresh(env, -1);
    everything(env, 70.0f);
    for (n = 0; frames < 70u * SEC; n++)
        play((float)BLOCK / 44100.0f), held = fminf(held, ms.lim), helds += ms.lim < 0.944f;
    keep(SAY("all%u", env + 1u));
    check(SAY("environment %u: all together, LUFS", env + 1u), loudness(10.0f, 10.0f, 58.0f), -17.5f, -14.5f);
    check("    its highest peak, dBFS", db(peak()), -12.0f, -1.0f);
    check("    the limiter all but rests: it takes at most, dB", db(held), -2.5f, 0.0f);
    check("    and more than 0.5 dB for this much of the time, %", 100.0f * (float)helds / (float)n, 0.0f, 7.0f);
    {
        uint32_t a = 10u * SEC, b = 70u * SEC;
        float l = mean_sq(a, b, 0), r = mean_sq(a, b, 1), m = mean_sq(a, b, 2), dc = 0.0f;
        for (uint32_t i = a; i < b; i += 4096u) {
            for (uint32_t j = i; j < b && j < i + 4096u; j++)
                hi += out[2u * j];
            dc += hi, hi = 0.0f;
        }
        check("    how alike left and right are, -1..1", (2.0f * m - 0.5f * (l + r)) / sqrtf(l * r), 0.3f, 0.95f);
        check("    what one loudspeaker loses, dB", 10.0f * log10f(0.5f * (l + r) / m), -0.1f, 2.0f);
        check("    DC, dBFS", db(fabsf(dc / (float)(b - a))), -200.0f, -60.0f);
    }
    fresh(env, -1);
    snd.tone = 1.0f, held = 1.0f, helds = 0;
    everything(env, 70.0f);
    for (n = 0; frames < 70u * SEC; n++)
        play((float)BLOCK / 44100.0f), held = fminf(held, ms.lim), helds += ms.lim < 0.944f;
    check("    TONE at its end: the limiter takes at most, dB", db(held), -6.5f, 0.0f);
    check("    and more than 0.5 dB for this much of the time, %", 100.0f * (float)helds / (float)n, 0.0f, 14.0f);
}

static void test_tuning(void)
{
    for (uint32_t part = 0; part < NPARTS; part++)
        for (uint32_t env = 0; env < ENVS; env++) {
            float worst = 0.0f, f;
            for (int32_t note = part == P_BASS ? 33 : 45; note <= (part == P_BASS ? 45 : 69); note += 12) {
                alone(env, part);
                on(0.0f, part, note, 0.7f, 0.0f);
                play(8.5f);
                spectrum(part == P_PAD ? 2.0f : 0.5f, N);
                f = hz_of((float)note);
                f = 1200.0f * log2f(centre(f * 0.965f, f * 1.036f, N) / f);
                worst = fabsf(f) > fabsf(worst) ? f : worst;
            }
            check(SAY("environment %u: the %s, out of tune by at most, cents", env + 1u, PART[part]), worst, -5.0f,
                  5.0f);
        }
}

static void test_bass(void)
{
    for (uint32_t env = 0; env < ENVS; env++) {
        float least = 99.0f;
        for (int32_t note = 26; note <= 41; note += 5) {
            float f = hz_of((float)note), a, b, c;
            alone(env, P_BASS);
            on(0.0f, P_BASS, note, 0.7f, 1.6f);
            play(2.0f);
            spectrum(0.1f, 32768u);
            a = strongest(f * 0.8f, f * 1.2f, 32768u);
            b = strongest(f * 1.8f, f * 2.2f, 32768u);
            c = strongest(f * 2.8f, f * 3.2f, 32768u);
            least = fminf(least, db(sqrtf(b * b + c * c) / a));
        }
        check(SAY("environment %u: the bass, its 2nd and 3rd partial, dB to the 1st", env + 1u), least, -18.0f, -3.0f);
    }
}

/* ---- what each instrument is meant to be: its notes as they are made, before the room and the mix */
static void raw(uint32_t part, float s)  /* like play, but of this part only, and `out` gets HS frames a second */
{
    uint32_t end = frames + (uint32_t)(s * HS) / HN * HN;
    for (; frames < end; frames += HN) {
        for (; done < todos && todo[done].at < 2u * (frames + HN); done++) {
            const todo_t *e = &todo[done];
            event_put(e->at > 2u * frames ? e->at - 2u * frames : 0u, e->part, e->note, e->kind == 1u, e->vel, e->len);
        }
        part_make(part, il, ir, HN);
        sd_evs = 0;
        for (uint32_t i = 0; i < HN; i++)
            out[2u * (frames + i)] = il[i], out[2u * (frames + i) + 1u] = part == P_VOICE ? il[i] : ir[i];
    }
}
static float loud(uint32_t i, uint32_t w, uint32_t c) { return 10.0f * log10f(mean_sq(i, i + w, c) + 1e-20f); }

/* how a note comes, stays and goes. ms until it is there (3 dB under its loudest quarter of a second); s until it is
 * 20 dB under that though it is held (0: it holds for as long as the key does); and let go after `off` s, ms until it
 * is 20 dB softer */
static void test_shapes(void)
{
    static const struct { uint8_t part, env, note; float in[2], down[2], off, out[2]; } IS[] = {
        {P_BASS, 0, 38, {1, 30}, {0, 0}, 4.0f, {40, 130}},
        {P_BASS, 1, 38, {1, 30}, {1.0f, 2.4f}, 0.5f, {40, 130}},
        {P_BASS, 2, 38, {1, 30}, {0, 0}, 4.0f, {40, 130}},
        {P_PAD, 0, 60, {800, 2600}, {0, 0}, 5.0f, {1200, 2700}},
        {P_PAD, 1, 60, {600, 2000}, {0, 0}, 5.0f, {1200, 2700}},
        {P_PAD, 2, 60, {800, 2600}, {0, 0}, 5.0f, {1200, 2700}},
        {P_LOOPS, 0, 60, {1, 10}, {0.5f, 1.6f}, 0.2f, {200, 900}},
        {P_LOOPS, 1, 60, {1, 10}, {0.7f, 1.8f}, 0.2f, {200, 900}},
        {P_LOOPS, 2, 60, {1, 10}, {0.7f, 1.8f}, 0.2f, {200, 900}},
        {P_LOOPS, 1, 84, {1, 10}, {0.3f, 0.9f}, 0.1f, {100, 600}},      /* (a high one dies sooner) */
        {P_VOICE, 0, 57, {120, 320}, {0, 0}, 3.0f, {200, 450}},
        {P_VOICE, 1, 74, {120, 320}, {0, 0}, 3.0f, {200, 450}},
        {P_VOICE, 2, 60, {120, 320}, {0, 0}, 3.0f, {200, 450}},
        {P_KEYS, 0, 60, {5, 100}, {0, 0}, 3.0f, {100, 400}},
        {P_KEYS, 1, 60, {1, 10}, {1.0f, 2.5f}, 0.3f, {200, 800}},
        {P_KEYS, 2, 60, {1, 10}, {1.0f, 2.5f}, 0.3f, {100, 500}},
        {P_KEPT, 0, 60, {20, 120}, {0, 0}, 3.0f, {200, 800}},
        {P_KEPT, 1, 60, {10, 60}, {1.0f, 2.5f}, 0.3f, {300, 1200}},
        {P_KEPT, 2, 60, {10, 60}, {1.0f, 2.5f}, 0.3f, {200, 800}},
    };
    for (uint32_t k = 0; k < sizeof IS / sizeof *IS; k++) {
        uint32_t part = IS[k].part, env = IS[k].env, i, w = (uint32_t)(HS / hz_of(IS[k].note)) + 1u;
        float most = -200.0f;
        fresh(env, -2);
        on(0.0f, part, IS[k].note, 0.7f, 0.0f);
        raw(part, 7.0f);
        for (i = 0; i + 5512u < frames; i += 441u)
            most = fmaxf(most, loud(i, 5512u, 2));
        for (i = 0; loud(i, w, 2) < most - 3.0f; i += 11u)      /* (over a turn of the wave; each 0.5 ms) */
            ;
        check(SAY("environment %u: the %s, note %u, is there after, ms", env + 1u, PART[part], IS[k].note),
              1000.0f / HS * (float)(i + w / 2u), IS[k].in[0], IS[k].in[1]);
        for (i = frames - w - 1u; i > 11u && loud(i, w, 2) < most - 20.0f; i -= 11u)
            ;
        if (IS[k].down[1] > 0.0f)
            check("    held, it has died away after, s", (float)i / HS, IS[k].down[0], IS[k].down[1]);
        else                             /* (a pad's two waves beat: it swells and ebbs) */
            check("    held, from its third second to its seventh it goes down by, dB",
                  loud((uint32_t)(2.5f * HS), 22050u, 2) - loud(frames - 22050u, 22050u, 2), -6.0f, 4.0f);
        fresh(env, -2);
        on(0.0f, part, IS[k].note, 0.7f, IS[k].off);
        raw(part, IS[k].off + 6.0f);
        i = (uint32_t)(IS[k].off * HS);
        most = loud(i - w, w, 2);
        for (; i + w < frames && loud(i, w, 2) > most - 20.0f; i += 11u)
            ;
        check("    let go, it has gone after, ms", 1000.0f * ((float)i / HS - IS[k].off), IS[k].out[0], IS[k].out[1]);
    }
}

/* the far voice: it is human as long as its vibrato comes late and stays small, its vowels move and it breathes */
static void test_voice(void)
{
    static const uint8_t NOTE[ENVS] = {57, 74, 60};
    for (uint32_t env = 0; env < ENVS; env++) {
        float f = hz_of(NOTE[env]), lo = 1e9f, hi = 0.0f, tone = 0.0f, air = 0.0f, a;
        fresh(env, -2);
        on(0.0f, P_VOICE, NOTE[env], 0.7f, 0.0f);
        raw(P_VOICE, 6.0f);
        a = strays(0.3f, 0.62f, f, HS);
        check(SAY("environment %u: the voice strays at first by, cents", env + 1u), a, 0.0f, 12.0f);
        strays(1.8f, 5.8f, f, HS);
        for (float hz = 4.6f; hz < 5.5f; hz += 0.1f)
            hi = fmaxf(hi, swings(hz));
        check("    and has a vibrato of, cents, after two seconds", hi, 4.0f, 40.0f);
        spectrum(2.0f, 32768u);
        for (uint32_t i = 1; i < 16384u; i++) {      /* what is near a partial, and what is between them */
            float k = (float)i * HS / 32768.0f / f;
            *(fabsf(k - roundf(k)) < 0.25f ? &tone : &air) += mag[i] * mag[i];
        }
        check("    its breath, dB to it", 10.0f * log10f(air / tone), -40.0f, -12.0f);
        fresh(env, -2);
        for (uint32_t i = 0; i < 16u; i++)
            on(1.5f * (float)i, P_VOICE, NOTE[env] + (int32_t)(i & 1u), 0.7f, 1.6f);
        raw(P_VOICE, 24.0f);
        hi = 0.0f;
        for (uint32_t i = 0; i < 16u; i += 2u) {      /* (the same note each time) */
            spectrum(0.5f * (1.5f * (float)i + 1.0f), 8192u);
            a = 0.5f * centre(100.0f, 7000.0f, 8192u);
            lo = fminf(lo, a), hi = fmaxf(hi, a);
        }
        check("    from vowel to vowel its middle moves, times", hi / lo, 1.08f, 2.5f);
        lo = 1e9f, hi = -1e9f;
        for (int32_t note = NOTE[env] - 7; note <= NOTE[env] + 12; note++) {
            fresh(env, -2);
            on(0.0f, P_VOICE, note, 0.7f, 0.0f);
            raw(P_VOICE, 4.0f);
            a = loud(22050u, 3u * 22050u - HN, 2);
            lo = fminf(lo, a), hi = fmaxf(hi, a);
        }
        check("    of twenty notes the loudest over the softest by, dB", hi - lo, 0.0f, 4.0f);
    }
}

/* where the notes stand, and what moves slowly in them: the bar trembles, the electric keys go from side to side, the
 * pad's waves stray, each on its own, and what comes through its filter gets brighter and darker */
static void test_moves(void)
{
    static const uint8_t PLACED[4] = {P_LOOPS, P_KEYS, P_KEPT, P_PAD};
    for (uint32_t k = 0; k < 4u; k++) {
        float lean[3];
        for (uint32_t i = 0; i < 3u; i++) {
            fresh(0, -2);
            on(0.0f, PLACED[k], 39 + 24 * (int32_t)i, 0.7f, 0.0f);
            raw(PLACED[k], 1.0f);
            lean[i] = loud(0, 22050u, 1) - loud(0, 22050u, 0);
        }
        check(SAY("the %s: a low note leans to the right by, dB", PART[PLACED[k]]), lean[0], k < 3u ? -6.5f : -0.1f,
              k < 3u ? -2.0f : 0.1f);
        check("    a middle one", lean[1], -0.1f, 0.1f);
        check("    a high one", lean[2], k < 3u ? 2.0f : -0.1f, k < 3u ? 6.5f : 0.1f);
    }
    for (uint32_t env = 0; env < ENVS; env++) {
        float at[2][5], most = 0.0f, was = 0.0f, lo = 1e9f, hi = 0.0f;
        for (uint32_t k = 0; k < 2u; k++) {      /* the loops' loudness, the keys' balance */
            alone(env, k ? P_KEYS : P_LOOPS);
            on(0.0f, k ? P_KEYS : P_LOOPS, 63, 0.7f, 0.0f);
            play(3.3f);
            for (ways = 0; ways < 160u; ways++) {
                float l = mean_sq(882u * ways + 2205u, 882u * ways + 3087u, 0);
                float r = mean_sq(882u * ways + 2205u, 882u * ways + 3087u, 1);
                float x = 10.0f * log10f(k ? l / r : l + r);
                way[ways] = k ? x : x - was;      /* (how it changes: it dies away meanwhile) */
                was = x;
            }
            way[0] = way[1];
            for (uint32_t i = 0; i < 5u; i++) {
                float f = k ? 0.8f + 0.05f * (float)i : 4.2f + 0.2f * (float)i;
                at[k][i] = swings(f) * (k ? 2.0f : 1.0f / sinf(0.02f * FM_PI * f));
                most = fmaxf(k && !i ? 0.0f : most, at[k][i]);
            }
            if (!k)
                check(SAY("environment %u: the loops tremble by, dB", env + 1u), most, env == 1u ? 0.7f : 0.0f,
                      env == 1u ? 2.5f : 0.6f);
        }
        check("    the keys go from side to side by, dB", most, env == 2u ? 6.0f : 0.0f, env == 2u ? 14.0f : 4.0f);

        was = 0.0f;
        for (uint32_t i = 0; i < 8u; i++) {      /* a soft hammer: a little noise, low and short */
            fresh(env, -2);
            sd_dice += 7919u * i;
            on(0.02f, P_LOOPS, 81, 0.8f, 0.0f);
            raw(P_LOOPS, 0.6f);
            spectrum(0.01f, 1024u);
            was += 0.125f * (band(60.0f, 500.0f, 1024u) - band(700.0f, 1100.0f, 1024u));
        }
        check("    a hammer's knock under a high note of the loops, dB to it", was, -58.0f, -30.0f);

        fresh(env, -2);
        on(0.0f, P_PAD, 60, 0.7f, 0.0f);
        for (uint32_t i = 0; i < 300u; i++) {
            raw(P_PAD, 0.1f);
            frames = todos = done = 0;
            for (uint32_t k = V_PAD; k < V_LOOPS; k++)
                if (sd_note[k].s)
                    lo = fminf(lo, (float)sd_note[k].d1), hi = fmaxf(hi, (float)sd_note[k].d1);
        }
        check("    a wave of the pad strays by, cents", 1200.0f * log2f(hi / lo), 3.0f, 20.0f);
        for (uint32_t k = 0; k < 12u; k++) {
            for (frames = 0; frames < 32768u; frames += HN) {
                hiss(il);
                memset(ir, 0, sizeof ir);
                sd_ensemble(il, ir, HN);
                for (uint32_t j = 0; j < HN; j++)
                    out[2u * (frames + j)] = il[j], out[2u * (frames + j) + 1u] = ir[j];
            }
            spectrum(0.0f, 32768u);
            was = 0.5f * centre(20.0f, 22000.0f, 32768u);
            lo = k ? fminf(lo, was) : was, hi = k ? fmaxf(hi, was) : was;
        }
        check("    and what comes through its filter moves its middle, times", hi / lo, 1.15f, 2.0f);
    }
}

/* who gives way: of ten loops' notes the softest one goes when an eleventh comes, and of eight keys the one that is let
 * go, though it is the loudest. What is asked for out of order in one block happens in its order. A bass that dies away
 * is there again when its string is pushed to another note */
static uint32_t which(uint32_t part, uint32_t *many)      /* the note of a part that has to go, and how many do */
{
    uint32_t gone = 0;
    *many = 0;
    for (uint32_t i = POOL[part].from; i < POOL[part].end; i++)
        if (sd_note[i].s && sd_note[i].cut)
            gone = sd_note[i].note, ++*many;
    return gone;
}
static void test_order(void)
{
    uint32_t gone, many;
    float was;
    for (uint32_t keys = 0; keys < 2u; keys++) {
        uint32_t part = keys ? P_KEYS : P_LOOPS;
        fresh(1, -2);
        for (uint32_t i = 0; i < POOL[part].most; i++)
            snd_on(0, part, 50 + (int32_t)i, i == 6u ? (keys ? 0.9f : 0.3f) : (keys ? 0.5f : 0.7f), 0.0f);
        raw(part, 0.05f);
        if (keys)
            snd_off(0, part, 56);
        raw(part, 0.006f);
        snd_on(0, part, 72, 0.7f, 0.0f);
        raw(part, 0.006f);               /* (it is gone after 12 ms) */
        gone = which(part, &many);
        check(SAY("one note too many of the %s: how many go", PART[part]), (float)many, 1.0f, 1.0f);
        check(keys ? "    and it is the one let go, note" : "    and it is the softest one, note", (float)gone, 56.0f,
              56.0f);
    }

    fresh(0, -2);
    snd_on(200, P_BASS, 45, 0.7f, 0.0f);
    snd_on(20, P_BASS, 33, 0.7f, 0.0f);
    snd_on(120, P_BASS, 40, 0.7f, 0.0f);
    raw(P_BASS, 1.0f);
    for (uint32_t i = 0; i < V_PAD; i++)
        if (sd_note[i].s && sd_note[i].held)
            gone = sd_note[i].note;
    check("three notes out of order: the bass is on note", (float)gone, 45.0f, 45.0f);

    fresh(1, -2);
    on(0.0f, P_BASS, 38, 0.7f, 0.0f), on(1.2f, P_BASS, 40, 0.7f, 0.0f);
    raw(P_BASS, 2.0f);
    was = loud((uint32_t)(1.05f * HS), 2205u, 2);
    was = loud((uint32_t)(1.25f * HS), 2205u, 2) - was;
    check("environment 2: the bass, pushed to another note, comes back by, dB", was, 4.0f, 16.0f);
}

/* from the note to half of how loud it is after a tenth of a second, ms */
static float answers(uint32_t env, uint32_t part, int32_t note, float vel)
{
    float full;
    uint32_t w = (uint32_t)(44100.0f / hz_of((float)note)), i;
    alone(env, part);
    on(0.05f, part, note, vel, 0.0f);
    play(0.4f);
    full = mean_sq(6615u, 6615u + 4u * w, 2);
    for (i = 2205u; i + w < 13230u; i++) {      /* (over one turn of the wave, up to this frame) */
        float p = 0.0f;
        for (uint32_t j = i; j < i + w; j++)
            p = fmaxf(p, 0.5f * fabsf(out[2u * j] + out[2u * j + 1u]));
        if (p > 0.5f * 1.414f * sqrtf(full))
            break;
    }
    return ((float)(i + w / 2u) - 2205.0f) / 44.1f;
}
static void test_attacks(void)
{
    for (uint32_t env = 0; env < ENVS; env++) {
        float half = answers(env, P_KEYS, 72, 0.5f), full = answers(env, P_KEYS, 72, 1.0f);
        check(SAY("environment %u: a key at vel 0.5 is there after, ms", env + 1u), half, 1.0f, 15.0f);
        check(SAY("environment %u: a key at vel 1 is there after, ms", env + 1u), full, 1.0f, 12.0f);
        check(SAY("environment %u: a kept note comes in, ms", env + 1u), answers(env, P_KEPT, 72, 0.5f), 10.0f, 60.0f);
    }
}

/* nothing clicks: notes on and off, more of them than there are voices, the same one again and again. No more is there
 * over 6 kHz than when as many as may sound together are struck together; of a pad, which is never struck, no moment
 * stands out */
static void test_clicks(void)
{
    float taken = -200.0f;
    for (uint32_t part = 0; part < NPARTS; part++)
        for (uint32_t env = 0; env < ENVS; env++) {
            int32_t low = part == P_BASS ? 28 : 50;
            uint32_t most = part == P_BASS || part == P_VOICE ? 1u : POOL[part].most;
            float plain;
            alone(env, part);
            for (uint32_t i = 0; i < 8u; i++)      /* (one rings out as the next one comes) */
                on(0.1f + 0.75f * (float)i, part, low + (int32_t)(7u * i % 24u), 0.8f, 0.7f);
            for (uint32_t i = 0; i < most; i++)
                on(8.0f, part, low + (int32_t)(7u * i % 24u), 0.8f, 4.0f);      /* (a pad needs three to be there) */
            play(12.0f);
            plain = clicks(0.0f, 12.0f);
            alone(env, part);
            for (uint32_t i = 0; i < 40u; i++)
                on(0.1f + 0.11f * (float)i, part, low + (int32_t)(7u * i % 24u), 0.8f, i % 3u ? 0.0f : 0.05f);
            for (uint32_t i = 0; i < 10u; i++)
                on(5.5f + 0.05f * (float)i, part, low + 5, 0.8f, 0.0f), off(5.53f + 0.05f * (float)i, part, low + 5);
            play(7.0f);
            if (part == P_PAD) {
                plain = clicks(2.0f, 7.0f);
                check(SAY("environment %u: the pad, crowded, over 6 kHz, dB over its usual", env + 1u), plain - usual,
                      0.0f, 5.0f);
            } else
                check(SAY("environment %u: the %s, crowded, over 6 kHz, dB (else %.0f)", env + 1u, PART[part], plain),
                      clicks(0.0f, 7.0f), -200.0f, fmaxf(-66.0f, plain + 3.0f));
        }
    for (uint32_t env = 0; env < ENVS; env++) {      /* six at once, again and again: no voice is free */
        alone(env, P_KEPT);
        for (uint32_t i = 0; i < 48u; i++)
            on(0.5f + 0.6f * (float)(i / 6u), P_KEPT, 45 + (int32_t)(5u * i % 23u), 0.8f, 0.0f);
        play(5.5f);
        taken = fmaxf(taken, clicks(0.0f, 5.5f));
    }
    check("six kept notes at once, again and again, over 6 kHz, dB", taken, -200.0f, -42.0f);
}

/* a held chord of the pad and of keys while a control jumps to and fro: it glides. No more is there over 6 kHz than
 * when it stands still at either end */
static void jump(uint32_t what, uint32_t i)
{
    float x = i & 1u ? 0.1f : 0.9f;
    if (what == 0) snd.tone = x * 0.4f;
    if (what == 1) snd.space = x;
    if (what == 2) snd.wear = x;
    if (what == 3) snd.level[L_PAD] = snd.level[L_BASS] = snd.keys = i & 1u ? 0.0f : 1.0f;
    if (what == 4) snd.env = (snd.env + 1u) % ENVS;
    if (what == 5) snd.run = i & 1u ? 0.0f : 1.0f;
    if (what == 6) snd.beat = i & 1u ? 0.6f : 1.4f;
    if (what == 7) master = i & 1u ? 0.1f : 1.0f;
}
static void test_jumps(void)
{
    static const char *const WHAT[] = {"tone", "space", "wear", "a level", "the environment", "run", "the tempo",
                                       "MASTER"};
    for (uint32_t what = 0; what < sizeof WHAT / sizeof *WHAT; what++) {
        float still;
        fresh(0, -2);
        snd.level[L_PAD] = 0.7f, snd.wear = 0.0f;
        on(0.1f, P_BASS, 38, 0.7f, 0.0f);
        for (uint32_t i = 0; i < 5u; i++)
            on(0.0f, P_PAD, CHORD[0][0][i], 0.6f, 0.0f), on(0.5f, P_KEYS, CHORD[0][0][i], 0.5f, 0.0f);
        play(4.0f);
        still = clicks(2.0f, 4.0f);
        jump(what, 0);
        play(6.0f);
        still = fmaxf(still, clicks(7.0f, 10.0f));
        jump(what, 1);
        play(6.0f);
        still = fmaxf(still, clicks(13.0f, 16.0f));
        for (uint32_t i = 0; i < 12u; i++)
            jump(what, i), play(0.6f);
        check(SAY("%s jumps to and fro, over 6 kHz, dB (still: %.0f)", WHAT[what], still), clicks(16.0f, 23.0f),
              -200.0f, fmaxf(still + 3.0f, what == 7 ? -72.0f : -78.0f));      /* (MASTER is quicker: 10 ms) */
    }
    master = 1.0f;
}

/* everything as loud as it goes, eight keys down: the limiter holds it, the hard stop behind it (-0.87 dBFS) never has
 * to. What it held down comes back up slowly */
static void test_limit(void)
{
    uint32_t n = 0;
    float top = 0.0f;
    for (uint32_t env = 0; env < ENVS; env++) {
        fresh(env, -1);
        snd.tone = snd.keys = 1.0f, snd.wear = 0.5f;
        for (uint32_t i = 0; i < NLAYERS; i++)
            snd.level[i] = 1.0f, snd.tide[i] = 1.4f;
        everything(env, 20.0f);
        for (uint32_t i = 0; i < 8u; i++)
            for (uint32_t k = 0; k < 8u; k++)
                on(2.0f * (float)k, P_KEYS, 45 + 4 * (int32_t)i, 1.0f, 1.9f);
        play(20.0f);
        check(SAY("environment %u: all of it as loud as it goes, dBFS", env + 1u), db(peak()), -6.0f, -1.0f);
        keep(SAY("full%u", env + 1u));
    }
    fresh(0, -2);
    for (uint32_t i = 0; i < 20u || (ms.lim < 0.75f && i < 1000u); i++) {      /* twice too loud for 0.1 s, then soft */
        for (uint32_t j = 0; j < HN; j++)
            il[j] = ir[j] = (i < 20u ? 1.64f : 0.1f) * sinf(2.0f * FM_PI * (float)(j & 15u) / 16.0f);
        sd_limit(il, ir, HN);
        n = i - 19u;
    }
    check("the limiter gives back half of what it took in, ms", (float)(n * HN) / 22.05f, 60.0f, 400.0f);
    fresh(0, -2);                        /* a tone too loud, its tops always half-way between two frames */
    for (uint32_t i = 0; i < 40u; i++) {
        static int32_t lr[4u * HN];
        for (uint32_t j = 0; j < HN; j++)
            il[j] = ir[j] = 1.5f * sinf(2.0f * FM_PI * ((float)((i * HN + j) % 6u) + 0.5f) / 6.0f + 0.5236f);
        sd_limit(il, ir, HN);
        sd_up(il, sd_half[0], lr, HN, 1.0f);
        for (uint32_t j = 0; j < 2u * HN && i > 3u; j++)
            top = fmaxf(top, fabsf((float)lr[2u * j]) * (1.0f / 8388608.0f));
    }
    check("    a tone whose tops fall between the frames is still under, dBFS", db(top), -2.5f, -1.2f);
}

/* the music stops: it rings out to nothing, and nothing costs no more than something */
static float quickest(uint32_t secs)     /* plays them: how long the quickest one took (the others were disturbed) */
{
    float best = 1e9f;
    for (uint32_t i = 0; i < secs; i++) {
        clock_t c = clock();
        play(1.0f);
        best = fminf(best, (float)(clock() - c) / (float)CLOCKS_PER_SEC);
    }
    return best;
}
static uint32_t tiny(const void *what, uint32_t size)      /* numbers under 1.2e-38: a computer is slow with those */
{
    const float *x = what;
    uint32_t many = 0;
    for (uint32_t i = 0; i < size / 4u; i++)
        many += x[i] != 0.0f && fabsf(x[i]) < 1.1754944e-38f;
    return many;
}
static void test_silence(void)
{
    float busy = 1.0f, idle = 9.0f, left = 0.0f;
    uint32_t slow = 0;
    for (uint32_t i = 0; i < 5u && idle > 0.9f * busy; i++) {      /* (again: the computer had something else to do) */
        fresh(2, -1);
        snd.level[L_DUST] = 0.0f, snd.space = 1.0f;
        everything(2, 10.0f);
        busy = quickest(10u);
        todos = done;
        snd_rest();
        play(20.0f);
        left = level_db(29.0f, 30.0f);
        play(50.0f);
        idle = quickest(20u);
        slow = tiny(ms.z, sizeof ms.z) + tiny(ms.tilt, sizeof ms.tilt) + tiny(ms.dc, sizeof ms.dc) +
               tiny(ms.air_z, sizeof ms.air_z) + tiny(&ms.lim, sizeof ms.lim) + tiny(room.z, sizeof room.z) +
               tiny(room.hp, sizeof room.hp) + tiny(&echo.lp, 12u) + tiny(ens.z, sizeof ens.z) +
               tiny(sd_mix, sizeof sd_mix) + tiny(sd_room_in, sizeof sd_room_in) + tiny(sd_echo_in, sizeof sd_echo_in) +
               tiny(sd_ens, sizeof sd_ens) + tiny(sd_wow, sizeof sd_wow) + tiny(sd_look, sizeof sd_look) +
               tiny(sd_half, sizeof sd_half);
    }
    check("twenty seconds after the last note, all space, dBFS", left, -200.0f, -90.0f);
    check("a minute later, how long silence takes to play music's 1", idle / busy, 0.0f, 1.0f);
    check("    numbers left that are too small to be quick", (float)slow, 0.0f, 0.0f);

    for (uint32_t i = 0; i < 2u; i++) {      /* the music stopped; all levels at 0 while it plays */
        fresh(i, -1);
        everything(i, 40.0f);
        play(5.0f);
        if (i)
            snd.keys = 0.0f, memset((void *)snd.level, 0, sizeof snd.level);
        else
            todos = done, snd_rest(), snd.run = 0.0f;
        slow = 0;
        for (uint32_t k = 0; k < 35u * SEC / BLOCK; k++) {
            play((float)BLOCK / 44100.0f);
            slow += tiny(sd_mix, sizeof sd_mix) + tiny(sd_half, sizeof sd_half) > 0u;
        }
        check(i ? "    all levels at 0: in how many blocks" : "    after a stop: in how many blocks", (float)slow, 0.0f,
              5.0f);
        slow = tiny(sd.now, sizeof sd.now) + tiny(sd.run, sizeof sd.run) + tiny(sd.gain, sizeof sd.gain) +
               tiny(&sd.duck, sizeof sd.duck);
        check("    and what the controls hold of them", (float)slow, 0.0f, 0.0f);
    }
}

/* a level's law, and how soon it is there and gone; the music's start and end; the kick's little step back */
static void test_levels(void)
{
    float full, x;
    fresh(0, -2);
    snd.wear = 0.0f, snd.level[L_BASS] = 0.7f;
    on(0.0f, P_BASS, 38, 0.8f, 0.0f);
    play(5.0f);
    full = level_db(4.0f, 5.0f);
    snd.level[L_BASS] = 1.0f;
    play(2.0f);
    check("a level at 1, dB over 0.7", level_db(6.0f, 7.0f) - full, 5.0f, 7.0f);
    snd.level[L_BASS] = 0.2f;
    play(3.0f);
    check("a level at 0.2, dB to 0.7", level_db(9.0f, 10.0f) - full, -22.0f, -12.0f);
    snd.level[L_BASS] = 0.0f;
    play(2.0f);
    check("a layer off for a second, dB to 0.7", level_db(11.0f, 11.1f) - full, -200.0f, -40.0f);
    snd.level[L_BASS] = 0.7f;
    play(3.0f);
    check("a layer on for half a second, dB to 0.7", level_db(12.5f, 12.6f) - full, -1.5f, 1.0f);
    snd.near = 0.0f;
    play(4.0f);
    check("left alone, dB", level_db(18.0f, 19.0f) - full, -2.0f, -1.0f);
    snd.near = 1.0f, snd.run = 0.0f;
    play(4.0f);
    check("the music stops: a fifth of a second later, dB", level_db(19.2f, 19.3f) - full, -8.0f, -3.0f);
    check("the music stopped for two seconds and a half, dB", level_db(21.5f, 21.6f) - full, -200.0f, -30.0f);
    snd.run = 1.0f;
    play(3.0f);
    check("the music on for a second, dB", level_db(24.0f, 24.1f) - full, -1.5f, 1.0f);
    snd.tide[L_BASS] = 0.5f;
    play(5.0f);
    check("a tide of a half: at once, dB", level_db(26.0f, 26.08f) - full, -1.5f, 0.5f);
    check("    and three seconds later", level_db(29.0f, 30.0f) - full, -6.5f, -5.5f);

    fresh(0, -2);                        /* (looked at from inside: the pad's way to the mix) */
    snd.level[L_PAD] = snd.level[L_BEAT] = 0.7f;
    play(3.0f);
    full = sd.gain[P_PAD][0], x = full;
    add(3.0f, 0, D_KICK, 0, 0.8f, 0.0f);
    for (uint32_t i = 0; i < 100u; i++) {
        play((float)BLOCK / 44100.0f);
        x = fminf(x, sd.gain[P_PAD][0]);
        if (i == 26u)
            check("150 ms after a kick the pad is still back by, dB", db(full / sd.gain[P_PAD][0]), 0.2f, 1.0f);
    }
    check("a kick makes the pad step back by, dB", db(full / x), 1.5f, 2.0f);
}

/* an environment melts into the next one: no hole, no jump, no click */
static void test_change(void)
{
    for (uint32_t env = 0; env < ENVS; env++) {
        uint32_t to = (env + 1u) % ENVS;
        float before, dust, space, lo = 0.0f, hi = -99.0f, first = 0.0f, last = 0.0f;
        fresh(env, -1);
        snd.level[L_BEAT] = 0.0f;
        pads(env, 12.0f);
        basses(env, 12.0f);
        play(12.0f);
        before = loudness(6.0f, 6.0f, 6.0f);
        dust = clicks(3.0f, 12.0f);          /* (the record's own) */
        space = snd.space;
        set(to, -1);
        snd.level[L_BEAT] = 0.0f;
        for (uint32_t i = 0; i < 5u; i++)      /* its chord and its bass begin at the next beat */
            on(12.6f + 0.1f * (float)i, P_PAD, CHORD[to][0][i], 0.55f, 0.0f), off(12.6f, P_PAD, CHORD[env][0][i]);
        for (uint32_t i = 0; i < 4u; i++)
            on(12.6f + 1.8f * (float)i, P_BASS, DEEP[to][0], 0.75f, 1.7f);
        for (float t = 0.1f; t < 8.0f; t += 0.1f) {      /* (looked at from inside: one of its numbers, and SPACE) */
            float a, b;
            play(0.1f);
            a = (sd.at.pad_slow - PLACE[env].pad_slow) / (PLACE[to].pad_slow - PLACE[env].pad_slow);
            b = (sd.now[C_SPACE] - space) / (snd.space - space);
            first = fmaxf(a, b) < 0.9f ? t : first, last = fminf(a, b) < 0.9f ? t : last;
        }
        for (float t = 11.0f; t < 19.0f; t += 0.2f) {
            float v = loudness(t, t, 1.0f) - before;
            lo = fminf(lo, v), hi = fmaxf(hi, v);
        }
        check(SAY("environment %u to %u: the softest second of the change, dB", env + 1u, to + 1u), lo, -6.0f, 1.0f);
        check("    the loudest", hi, -1.0f, 5.0f);
        check("    the first of what glides is nine tenths there after, s", first, 1.2f, 3.0f);
        check("    the last", last, 1.2f, 3.0f);
        dust = fmaxf(dust, clicks(17.0f, 19.8f));      /* (and the next one's air) */
        check(SAY("    over 6 kHz, dB (before and after: %.0f)", dust), clicks(11.0f, 17.0f), -200.0f,
              fmaxf(dust + 3.0f, -50.0f));
        keep(SAY("change%u", env + 1u));
    }
}

/* a note starts at its own frame: the same one, struck at sixteen places of a block, laid over the first */
static void test_frames(void)
{
    static float first[2048];
    int32_t lo = 99, hi = -99;
    float late = 0.0f;
    for (uint32_t i = 0; i < 16u; i++) {
        uint32_t at = 5000u + 37u * i;
        float best = 0.0f;
        int32_t by = 0;
        alone(1, P_KEYS);
        on((float)at / 44100.0f, P_KEYS, 69, 1.0f, 0.0f);
        play(0.3f);
        for (int32_t d = -8; d <= 8; d++) {
            float sum = 0.0f;
            for (uint32_t j = 0; j < 2048u; j++) {
                float x = out[2u * (at + j + (uint32_t)(d + 8) - 8u)];
                if (!i && !d)
                    first[j] = x;
                sum += x * first[j];
            }
            if (sum > best)
                best = sum, by = d;
        }
        if (!i)
            for (by = 0; fabsf(out[2u * at + 2u * (uint32_t)by]) < 1e-3f; by++)
                late = (float)by / 44.1f;
        else
            lo = by < lo ? by : lo, hi = by > hi ? by : hi;
    }
    check("a note is heard this long after its frame, ms", late, 0.0f, 8.0f);
    check("    wherever in the block it starts, to frames", (float)(hi - lo), 0.0f, 1.0f);
}

/* how notes behave: with too many of them the softest gives way, not the one held loud; environment 3's soft loops go
 * backwards; the bass and the voice slide to the next note */
static void test_manners(void)
{
    static const float LO[2] = {60.0f, 80.0f}, HI[2] = {90.0f, 150.0f};
    float best = 0.0f, at = 0.0f;
    uint32_t loud = 0, soft = 0;
    alone(0, P_KEYS);
    for (int32_t i = 0; i < 12; i++)
        on(0.1f * (float)i, P_KEYS, 45 + 3 * i, i == 2 ? 1.0f : 0.3f, 0.0f);
    play(1.5f);
    for (uint32_t i = V_KEYS; i < V_KEPT; i++)
        if (sd_note[i].s && !sd_note[i].cut)
            loud += sd_note[i].note == 51, soft += sd_note[i].note != 51;
    check("twelve keys down, one of them loud: the loud one sounds", (float)loud, 1.0f, 1.0f);
    check("    and so many of the others", (float)soft, 7.0f, 7.0f);
    fresh(2, L_LOOPS);
    snd.space = 0.0f;
    play(1.0f);
    frames = 0;
    on(0.0f, P_LOOPS, 64, 0.25f, 1.5f);
    play(2.0f);
    for (float t = 0.0f; t < 1.95f; t += 0.01f) {
        float p = mean_sq((uint32_t)(t * 44100.0f), (uint32_t)((t + 0.05f) * 44100.0f), 2);
        if (p > best)
            best = p, at = t + 0.025f;
    }
    check("environment 3: a soft loop note of 1.5 s is loudest after, s", at, 0.9f, 1.4f);
    best = level_db(at - 0.025f, at + 0.025f);
    check("    a tenth of a second in, dB to that", level_db(0.1f, 0.15f) - best, -200.0f, -20.0f);
    check("    a quarter of a second after it, dB to that", level_db(at + 0.25f, at + 0.3f) - best, -200.0f, -15.0f);
    for (uint32_t i = 0; i < 2u; i++)
        for (uint32_t env = 0; env < ENVS; env++) {
            const float *semi = i ? &sd_voice[0].semi : &sd_note[V_PAD - 1].semi;      /* (looked at from inside) */
            uint32_t part = i ? P_VOICE : P_BASS, n = 0;
            int32_t note = i ? 60 : 33;
            alone(env, part);
            on(0.0f, part, note, 0.7f, 0.0f);
            on(1.0f, part, note + 7, 0.7f, 0.0f);
            play(1.0f);
            for (block = 32; n < 1000u && *semi < (float)note + 6.65f; n++)      /* (95 % of the way) */
                play(32.0f / 44100.0f);
            block = BLOCK;
            check(SAY("environment %u: the %s slides to its next note in, ms", env + 1u, PART[part]),
                  (float)(32u * n) / 44.1f, LO[i], HI[i]);
        }
}

/* whatever number a note has and however many come, it can be let go again. A key's pressure ends with it, a wheel's
 * stays. The far voice goes from a loud note to a soft one without a jump. A soft loop note played backwards is no
 * louder than a harder one that is struck. The pad makes room for the player's notes, and comes back */
static void test_more_manners(void)
{
    uint32_t stuck = 0, who = 0;
    float was = 0.0f, jump = 0.0f, back = 0.0f, struck = 0.0f, full;
    for (uint32_t part = 0; part < NPARTS; part++)
        for (int32_t note = 0; note < 128; note++) {
            if (!note)
                fresh(1, -1);
            on((float)frames / 44100.0f, part, note, 0.7f, 0.0f), play(0.02f);
            off((float)frames / 44100.0f, part, note), play(0.02f);
            for (uint32_t i = 0; i < NNOTES; i++)
                stuck += sd_note[i].s && sd_note[i].held;
            stuck += (sd_voice[0].s && sd_voice[0].held) + (sd_voice[1].s && sd_voice[1].held);
        }
    check("every note from 0 to 127 of every part, let go: still held", (float)stuck, 0.0f, 0.0f);
    fresh(0, -1);
    for (int32_t i = 0; i < 80; i++)         /* (more in one block than can wait) */
        add(0.0f, i < 40 ? 1 : 2, P_KEYS, 40 + i % 40, 0.7f, 0.0f);
    play(0.1f);
    for (uint32_t i = stuck = 0; i < NNOTES; i++)
        stuck += sd_note[i].s && sd_note[i].held;
    check("forty notes and their ends all at once: still held", (float)stuck, 0.0f, 0.0f);

    for (uint32_t wheel = 0; wheel < 2u; wheel++) {
        float most = 0.0f;
        alone(0, P_KEYS);
        on(0.0f, P_KEYS, 69, 0.7f, 0.5f), off(0.5f, P_KEYS, 69), on(1.5f, P_KEYS, 69, 0.7f, 0.0f);
        play(0.1f);
        snd_press(wheel ? -1 : 69, 1.0f);
        play(2.4f);
        for (uint32_t i = V_KEYS; i < V_KEPT; i++)
            if (sd_note[i].s && sd_note[i].held)
                most = fmaxf(most, sd_note[i].press);
        check(wheel ? "    a wheel that is up presses the next note too, 0..1" :
              "a key pressed hard, let go and struck again: it is pressed, 0..1", most, wheel ? 0.5f : 0.0f,
              wheel ? 1.0f : 0.0f);
        snd_press(-1, 0.0f);
    }

    alone(1, P_VOICE);
    on(0.0f, P_VOICE, 72, 1.0f, 3.0f), on(1.5f, P_VOICE, 74, 0.1f, 1.5f);
    play(1.0f);
    for (block = 32; frames < 2u * SEC; was = sd_voice[who].to_g) {      /* (looked at from inside) */
        who = sd_voice[1].held;
        play(32.0f / 44100.0f);
        jump = was > 0.0f ? fmaxf(jump, fabsf(db(sd_voice[who].to_g / was))) : jump;
    }
    block = BLOCK;
    check("the voice slides from vel 1 to 0.1: the most in a tick, dB", jump, 0.0f, 0.4f);

    for (uint32_t i = 0; i < 8u; i++) {
        fresh(2, L_LOOPS);
        snd.space = 0.0f;
        play(1.0f);
        frames = 0;
        on(0.0f, P_LOOPS, 53 + 7 * (int32_t)(i / 2u), i & 1u ? 0.45f : 0.33f, 2.4f);
        play(4.0f);
        *(i & 1u ? &struck : &back) += 0.25f * loudness(0.0f, 3.4f, 0.4f);
    }
    check("environment 3: a loop note of 0.33, backwards, over one of 0.45, dB", back - struck, -9.0f, -1.0f);

    fresh(0, -2);                        /* (looked at from inside: the pad's way to the mix) */
    snd.level[L_PAD] = 0.7f;
    play(3.0f);
    full = sd.gain[P_PAD][0];
    on(3.0f, P_KEYS, 62, 0.7f, 1.0f);
    play(0.4f);
    check("a key makes the pad step aside by, dB", db(full / sd.gain[P_PAD][0]), 1.8f, 3.0f);
    play(8.0f);
    check("    and it comes back, to dB", db(full / sd.gain[P_PAD][0]), -0.1f, 0.2f);
}

/* what sounds while an environment changes keeps its sound and rings out, also where the new chord has the same note */
static void test_ring_out(void)
{
    for (uint32_t env = 0; env < ENVS; env++) {
        uint32_t to = (env + 1u) % ENVS;
        float left = 0.0f;
        fresh(env, -1);
        on(0.0f, P_PAD, 60, 0.55f, 0.0f);
        play(4.0f);
        set(to, -1);
        on(4.3f, P_PAD, 60, 0.55f, 0.0f);
        play(1.5f);                      /* (a second longer it is held: half a second after that) */
        for (uint32_t i = V_PAD; i < V_LOOPS; i++)
            if (sd_note[i].s == &INST[env][I_PAD])
                left = fmaxf(left, sd_note[i].rel);
        check(SAY("environment %u to %u: a pad note both have, half a second after its end, dB", env + 1u, to + 1u),
              db(left), -8.0f, 0.0f);
    }
}

/* a level turned down while its part is silent holds from the first moment of its next note */
static void test_waiting(void)
{
    float p[2];
    for (uint32_t i = 0; i < 2u; i++) {
        fresh(0, L_LOOPS);
        snd.level[L_LOOPS] = i ? 1.0f : 0.3f;
        play(1.0f);
        on(1.0f, P_LOOPS, 60, 0.7f, 0.2f);
        play(4.0f);
        snd.level[L_LOOPS] = 0.3f;
        play(4.0f);
        frames = todos = done = 0;
        on(0.0f, P_LOOPS, 60, 0.7f, 1.0f);
        play(1.0f);
        p[i] = peak();
    }
    check("a level turned down in silence: the next note is too loud by, dB", db(p[1] / p[0]), -0.3f, 0.3f);
}

/* whatever is in the pool at boot, it plays the same */
static void test_junk(void)
{
#ifdef __ELF__
    uint64_t sum[2] = {0, 0};
    for (uint32_t i = 0; i < 2u; i++) {
        memset(__start_pool, i ? 0xA5 : 0, (size_t)(__stop_pool - __start_pool));
        memset((void *)&snd_view, 0, sizeof snd_view);
        bt_seed = dice = 1u;
        fresh(2, -1);
        everything(2, 6.0f);
        hands(6.0f, P_KEYS, 0.7f);
        play(6.0f);
        for (uint32_t j = 0; j < 2u * frames; j++) {
            uint32_t bits;
            memcpy(&bits, &out[j], sizeof bits);
            sum[i] = sum[i] * 1099511628211u + bits;
        }
    }
    check("the memory full of junk at boot: it plays the same (1: yes)", (float)(sum[0] == sum[1]), 1.0f, 1.0f);
#endif
}

/* ---- single stages, with a known signal */
/* what moves slowly moves in a line, not in steps: a pure tone through the pad's ensemble, through the record, and
 * through the room while the kick makes it step back, stays one */
static void test_smooth(void)
{
    for (uint32_t what = 0; what < ENVS + 2u; what++) {
        float hz = what > ENVS ? 220.0f : 1000.0f, loud = what > ENVS ? 0.4f : 0.1f, duck = 0.0f, to = 0.0f;
        fresh(what % ENVS, -2);
        sd.now[C_WEAR] = 1.0f;
        for (frames = 0; frames < 65536u + 22050u; frames += HN) {
            for (uint32_t j = 0; j < HN; j++)      /* (a second of it is whole turns) */
                il[j] = loud * sinf(2.0f * FM_PI * hz / HS * (float)((frames + j) % 22050u));
            memset(ir, 0, sizeof ir);
            if (what < ENVS)
                sd_ensemble(il, ir, HN);
            else if (what == ENVS)
                sd_wear(il, ir, HN);
            else {
                static float in[HN];
                memcpy(in, il, sizeof in);
                memset(il, 0, sizeof il);
                if (frames % (100u * HN) == 0u)
                    to = 0.3f;
                duck += (to - duck) * 0.37f, to *= 0.92f;
                sd_room(in, il, ir, HN, 1.0f - duck);
            }
            for (uint32_t j = 0; j < HN; j++)
                out[2u * (frames + j)] = out[2u * (frames + j) + 1u] = il[j];
        }
        spectrum(0.5f, 65536u);          /* (half rate: everything is at twice its Hz) */
        check(what < ENVS ? SAY("environment %u: a tone through the pad's ensemble: beside it, dB", what + 1u) :
              what == ENVS ? "a tone through a worn record: beside it, dB" :
              "a tone in the room under the kick: beside it, dB",
              beside(2.0f * hz, what > ENVS ? 1000.0f : 120.0f, 65536u), -200.0f, what < ENVS ? -45.0f : -65.0f);
    }
}

/* the room and the echo have the room for what comes in, however loud it is: a hard edge there would crackle */
static void test_headroom(void)
{
    for (uint32_t env = 0; env < ENVS; env++) {
        uint32_t cut = 0;
        fresh(env, L_BEAT);
        snd.level[L_BEAT] = snd.space = 1.0f;
        beats(env, 20.0f);
        for (uint32_t i = 0; i < 200u; i++) {
            play(0.1f);
            for (uint32_t j = 0; j < sizeof sd_room_mem / sizeof *sd_room_mem; j++)
                cut += sd_room_mem[j] >= 32766 || sd_room_mem[j] <= -32766;
        }
        check(SAY("environment %u: the beat and SPACE at 1: frames cut off in the room", env + 1u), (float)cut, 0.0f,
              0.0f);
    }
}

/* up to 44.1 kHz: up to 9.5 kHz it is as it was, and nothing new appears above */
static void test_up(void)
{
    static int32_t lr[4u * HN];
    float flat = 0.0f, ghost = -200.0f;
    fresh(0, -2);
    for (float hz = 500.0f; hz < 9600.0f; hz += 1500.0f) {
        for (frames = 0; frames < 65536u + 1024u; frames += 2u * HN) {
            for (uint32_t i = 0; i < HN; i++) {
                float turns = (float)(frames / 2u + i) * (hz / HS);
                il[i] = 0.25f * sinf(2.0f * FM_PI * (turns - floorf(turns)));
            }
            sd_up(il, sd_half[0], lr, HN, ms.gain);
            for (uint32_t i = 0; i < 2u * HN; i++)
                out[2u * (frames + i)] = out[2u * (frames + i) + 1u] = (float)lr[2u * i] * (1.0f / 8388608.0f);
        }
        spectrum(0.01f, 65536u);
        flat = fmaxf(flat, fabsf(power_at(hz, 65536u) - db(0.25f * ms.gain) - 1.76f));     /* (Hann: three bins) */
        ghost = fmaxf(ghost, db(strongest(11100.0f, 22000.0f, 65536u) / 0.25f));
    }
    check("up to 44.1 kHz: how far from flat to 9.5 kHz, dB", flat, 0.0f, 0.5f);
    check("    the strongest new thing over 11 kHz, dB", ghost, -200.0f, -60.0f);
    for (uint32_t i = 0; i < HN; i++)
        il[i] = i & 32u ? 9.0f : -9.0f;
    sd_up(il, sd_half[0], lr, HN, 1.0f);
    for (uint32_t i = 0; i < 2u * HN; i++)
        flat = fmaxf(flat, fabsf((float)lr[2u * i]) * (1.0f / 8388608.0f));
    check("    whatever comes in, its highest peak, dBFS", db(flat), -3.0f, -0.8f);
}

static void test_tone(void)
{
    float low = 0.0f, was = 0.0f, least = 9.0f, c = 0.0f;
    for (uint32_t step = 0; step <= 10u; step++) {
        fresh(0, -2);
        frames = N;
        for (uint32_t i = 0; i < N; i += HN) {
            hiss(il);
            memcpy(ir, il, sizeof ir);
            sd.now[C_TONE] = 0.1f * (float)step, sd.now[C_WEAR] = 0.0f, sd.near = 1.0f;
            sd_tone(il, ir, zero, zero, HN);
            for (uint32_t j = 0; j < HN; j++)
                out[2u * (i + j)] = out[2u * (i + j) + 1u] = il[j];
        }
        spectrum(0.0f, 65536u);
        c = 0.5f * centre(20.0f, 22000.0f, 65536u);      /* (half rate) */
        if (step)
            least = fminf(least, c / was);
        else
            low = c;
        was = c;
    }
    check("TONE from end to end moves the middle of a hiss, times", c / low, 3.0f, 20.0f);
    check("    and each tenth of it, times", least, 1.03f, 3.0f);
    for (uint32_t i = 0; i < 3u; i++) {      /* as it is, a tide of 0.1, left alone */
        fresh(0, -2);
        snd.tide_tone = i == 1u ? 0.1f : 0.0f, snd.near = i == 2u ? 0.0f : 1.0f;
        play(5.0f);
        for (frames = 0; frames < N; frames += HN) {
            hiss(il);
            memcpy(ir, il, sizeof ir);
            sd_tone(il, ir, zero, zero, HN);
            for (uint32_t j = 0; j < HN; j++)
                out[2u * (frames + j)] = out[2u * (frames + j) + 1u] = il[j];
        }
        spectrum(0.5f, 65536u);
        c = 0.5f * centre(20.0f, 22000.0f, 65536u);
        if (!i)
            was = c;
        else if (i == 1u)
            check("a tide of 0.1 in the tone moves it, times", c / was, 1.05f, 1.6f);
        else
            check("left alone, times", c / was, 0.85f, 0.99f);
    }
}

/* how long the room rings at hz, s: a burst of hiss, and how fast it falls from 5 to 35 dB under its end */
static float t60(float space, float hz)
{
    static float e[600];                 /* each 20 ms, dB */
    float g = tanf(FM_PI * hz / HS), k = 0.35f, a = 1.0f / (1.0f + g * (g + k)), z[4][2] = {{0}}, sum = 0.0f;
    float sx = 0.0f, sy = 0.0f, sxx = 0.0f, sxy = 0.0f;
    uint32_t n = 0, q = 0, m = 0;
    fresh(0, -2);
    sd.now[C_SPACE] = space;
    for (uint32_t i = 0; i < 12u * 22050u; i += HN) {
        memset(ir, 0, sizeof ir);
        if (i < 8192u)
            hiss(ir);
        memset(il, 0, sizeof il);
        memset(zero, 0, sizeof zero);
        sd_room(ir, il, zero, HN, 1.0f);
        for (uint32_t j = 0; j < HN; j++) {
            float x = il[j];
            for (uint32_t c = 0; c < 4u; c++) {      /* four band-passes */
                float v = x - z[c][1], b = a * z[c][0] + g * a * v, l = z[c][1] + g * b;
                z[c][0] = 2.0f * b - z[c][0], z[c][1] = 2.0f * l - z[c][1];
                x = k * b;
            }
            sum += x * x;
            if (++n == 441u) {
                if (q < 600u)
                    e[q++] = 10.0f * log10f(sum + 1e-20f);
                sum = 0.0f, n = 0;
            }
        }
    }
    memset(zero, 0, sizeof zero);
    for (uint32_t i = 20; i < q && e[i] > e[20] - 35.0f; i++)
        if (e[i] < e[20] - 5.0f && ++m)
            sx += (float)i, sy += e[i], sxx += (float)i * (float)i, sxy += (float)i * e[i];
    return -60.0f / (((float)m * sxy - sx * sy) / ((float)m * sxx - sx * sx)) * 0.02f;
}
static void test_space(void)
{
    static const float AT[3] = {0.0f, 0.5f, 1.0f}, LO[3] = {1.4f, 3.2f, 7.5f}, HI[3] = {2.2f, 4.8f, 10.5f};
    for (uint32_t i = 0; i < 3u; i++) {
        float t = t60(AT[i], 500.0f);
        check(SAY("SPACE at %.1f: the room rings at 500 Hz for, s", AT[i]), t, LO[i], HI[i]);
        check("    at 4 kHz that is, times", t60(AT[i], 4000.0f) / t, 0.2f, 0.45f);
    }
}

/* WEAR: the pitch swings: a sine of 1 kHz through the record */
static void test_wear(void)
{
    static const float AT[3] = {0.0f, 0.35f, 1.0f}, LO[3] = {0.5f, 2.5f, 11.0f}, HI[3] = {1.8f, 6.0f, 20.0f};
    for (uint32_t i = 0; i < 3u; i++) {
        fresh(0, -2);
        sd.now[C_WEAR] = AT[i];
        for (frames = 0; frames < 32u * 22050u; frames += HN) {
            for (uint32_t j = 0; j < HN; j++)      /* (a second of it is whole turns) */
                il[j] = ir[j] = 0.25f * sinf(2.0f * FM_PI * 1000.0f / HS * (float)((frames + j) % 22050u));
            sd_wear(il, ir, HN);
            for (uint32_t j = 0; j < HN; j++)
                out[2u * (frames + j)] = out[2u * (frames + j) + 1u] = il[j];
        }
        check(SAY("WEAR at %.2f: the pitch swings by, cents", AT[i]), strays(2.0f, 32.0f, 1000.0f, HS), LO[i], HI[i]);
    }
}

/* n frames (half rate) of what `in` makes, through TONE at t with WEAR at w, into `out` */
static void through_tone(float t, float w, void (*in)(float *), uint32_t n)
{
    fresh(0, -2);
    for (frames = 0; frames < n; frames += HN) {
        in(il);
        memcpy(ir, il, sizeof ir);
        sd.now[C_TONE] = t, sd.now[C_WEAR] = w;
        sd_tone(il, ir, zero, zero, HN);
        for (uint32_t j = 0; j < HN; j++)
            out[2u * (frames + j)] = out[2u * (frames + j) + 1u] = il[j];
    }
}
static uint32_t waves;
static void a_220(float *x)              /* a sine of 220.7 Hz, as loud as the whole mix often is */
{
    for (uint32_t i = 0; i < HN; i++, waves++)
        x[i] = 0.35f * sinf(2.0f * FM_PI * (float)((waves * 1025u) % 102400u) / 102400.0f);
}
static void a_shift(float *x)            /* hiss, and all of it a little too high */
{
    hiss(x);
    for (uint32_t i = 0; i < HN; i++)
        x[i] += 0.2f;
}
/* the rest of TONE and WEAR: each does a little, and all of it together is the old record */
static void test_record(void)
{
    static const float LO[3] = {-32.0f, -4.0f, 5.0f}, HI[3] = {-20.0f, 3.0f, 12.0f};
    float a, c, deepest;
    uint32_t dips;
    for (uint32_t i = 0; i < 3u; i++) {      /* (of a hiss, 2 to 4 kHz have 11.5 dB more than 60 to 200 Hz) */
        through_tone(0.5f * (float)i, 0.0f, hiss, 65536u);
        spectrum(0.0f, 65536u);
        check(SAY("TONE at %.1f lifts 2 to 4 kHz over the lows by, dB", 0.5f * (float)i),
              band(2000.0f, 4000.0f, 65536u) - band(60.0f, 200.0f, 65536u) - 11.5f, LO[i], HI[i]);
    }
    a = band(4000.0f, 9000.0f, 65536u);
    through_tone(1.0f, 1.0f, hiss, 65536u);
    spectrum(0.0f, 65536u);
    check("an old record has less over 4 kHz by, dB", a - band(4000.0f, 9000.0f, 65536u), 1.0f, 6.0f);

    for (uint32_t i = 0; i < 2u; i++) {      /* its tape */
        through_tone(1.0f, (float)i, a_220, 65536u);
        spectrum(0.5f, 32768u);
        c = band(600.0f, 720.0f, 32768u) - band(180.0f, 260.0f, 32768u);
        if (!i)
            check("the newest record: a tone's third partial, dB to it", c, -55.0f, -39.0f);
        else
            check("    and the oldest one", c, -35.0f, -22.0f);
    }
    through_tone(0.5f, 1.0f, a_shift, 3u * 22016u);
    c = 0.0f;
    for (uint32_t i = 22050u; i < frames; i++)
        c += out[2u * i] / (float)(frames - 22050u);
    check("what is off the middle comes back to it, dBFS", db(fabsf(c)), -200.0f, -60.0f);

    for (uint32_t i = 0; i < 2u; i++) {      /* its turning, and the needle: 70 s of a tone of 1 kHz */
        fresh(0, -2);
        for (frames = 0; frames < 70u * 22050u; frames += HN) {
            sd.now[C_WEAR] = i ? 1.0f : 0.35f;
            for (uint32_t j = 0; j < HN; j++)
                il[j] = ir[j] = 0.25f * sinf(2.0f * FM_PI * 1000.0f / HS * (float)((frames + j) % 22050u));
            sd_wear(il, ir, HN);
            for (uint32_t j = 0; j < HN; j++)
                out[2u * (frames + j)] = out[2u * (frames + j) + 1u] = il[j];
        }
        strays(2.0f, 70.0f, 1000.0f, HS);
        check(i ? "the oldest record swings with each turn by, cents" : "a worn record swings with each turn by, cents",
              swings(0.5556f), i ? 4.0f : 1.4f, i ? 14.0f : 3.5f);
        check("    and flutters by", swings(7.3f), i ? 1.0f : 0.2f, i ? 4.0f : 1.0f);
        deepest = 0.0f, dips = 0;
        for (uint32_t k = 200u, in = 0; k < 7000u; k++) {      /* (each 10 ms) */
            float d = -15.05f - 10.0f * log10f(mean_sq(220u * k, 220u * k + 220u, 0));
            deepest = fmaxf(deepest, d);
            dips += d > 0.5f && !in;
            in = d > (in ? 0.25f : 0.5f);
        }
        check("    the needle hardly holds it, times a minute", (float)dips / 1.133f, i ? 4.0f : 0.0f,
              i ? 25.0f : 0.0f);
        check("    and it gets softer by at most, dB", deepest, i ? 0.7f : -0.2f, i ? 2.2f : 0.2f);
    }
}

/* the echo's time follows the beat, its second head is on the right and closer, and each time round it is softer,
 * darker and thinner */
/* two seconds of the echo of a burst, `on` blocks of a tone of 600 Hz, `loud` high (0: of hiss), into `out` at half
 * rate */
static void echo_of(float beat, float space, uint32_t on, float loud)
{
    static float in[HN];
    fresh(0, -2);
    snd.beat = beat, sd.now[C_SPACE] = space;
    memset(&echo.at, 0, sizeof echo.at), echo.len = 0.0f;
    for (frames = 0; frames < 2u * 22050u; frames += HN) {
        memset(il, 0, sizeof il), memset(ir, 0, sizeof ir), memset(zero, 0, sizeof zero), memset(in, 0, sizeof in);
        if (frames < on * HN && loud == 0.0f)
            hiss(in);
        for (uint32_t j = 0; j < HN && frames < on * HN && loud > 0.0f; j++)
            in[j] = loud * sinf(2.0f * FM_PI * 600.0f / HS * (float)(frames + j));
        sd_echo(in, il, ir, zero, HN);
        for (uint32_t j = 0; j < HN; j++)
            out[2u * (frames + j)] = il[j], out[2u * (frames + j) + 1u] = ir[j];
    }
    memset(zero, 0, sizeof zero);
}
static void test_echo(void)
{
    static const float BEAT[4] = {0.6f, 0.9f, 1.2f, 3.0f}, LATE[4] = {0.45f, 0.675f, 0.6f, 0.75f};
    float lo = 1e9f, hi = 0.0f;
    for (uint32_t i = 0; i < 4u; i++) {
        float e[2] = {0.0f, 0.0f}, at[2], lost[3] = {0.0f, 0.0f, 0.0f};
        echo_of(BEAT[i], i & 1u ? 1.0f : 0.0f, 2, 0.3f);
        for (uint32_t side = 0; side < 2u; side++) {
            float best = 0.0f;
            for (uint32_t k = 0; k < 160u; k++) {      /* the burst's own length, everywhere: where most of it is */
                float t = LATE[i] * (side ? 0.5f : 0.8f) + (float)k * 0.0025f;
                float p = mean_sq((uint32_t)(t * HS), (uint32_t)(t * HS) + 2u * HN, side);
                if (p > best)
                    best = p, at[side] = t;
            }
        }
        check(SAY("a beat of %.1f s: the echo comes after, s", BEAT[i]), at[0], LATE[i] - 0.01f, LATE[i] + 0.01f);
        check("    on the right, times that", at[1] / at[0], 0.64f, 0.69f);
        for (uint32_t k = 0; k < 2u; k++) {
            uint32_t a = (uint32_t)(at[0] * (float)(k + 1u) * HS);
            e[k] = mean_sq(a, a + 2u * HN, 0);
        }
        if (i >= 2u)
            continue;
        check(SAY("    SPACE at %u: each time round that is softer by, dB", i), 10.0f * log10f(e[0] / e[1]),
              i ? 3.5f : 9.0f, i ? 7.0f : 14.0f);
        for (uint32_t k = 0; k < 16u; k++) {      /* (eight bursts of hiss, the first time round and the second) */
            static const float TO[3][2] = {{70.0f, 110.0f}, {400.0f, 650.0f}, {2200.0f, 3200.0f}};
            if (!(k & 1u))
                echo_of(BEAT[i], i ? 1.0f : 0.0f, 16, 0.0f);
            spectrum(0.5f * at[0] * (float)((k & 1u) + 1u), 2048u);
            for (uint32_t b = 0; b < 3u; b++)
                lost[b] += (k & 1u ? -0.125f : 0.125f) * band(TO[b][0], TO[b][1], 2048u);
        }
        check("    and more so at 90 Hz than at 500, dB", lost[0] - lost[1], 3.0f, 8.0f);
        check("    and at 2.7 kHz", lost[2] - lost[1], 3.8f, 8.0f);
    }
    fresh(1, -2);
    echo.part = echo.len = 0.0f;
    for (uint32_t i = 0; i < 2000u; i++) {      /* (a clock from outside is never quite exact) */
        snd.beat = 1.0f + 0.001f * sinf(0.7f * (float)i);
        play(0.001f);
        lo = fminf(lo, echo.len), hi = fmaxf(hi, echo.len);
    }
    check("a beat of a little more, then less than 1 s: the echo strays by, ms", 1000.0f / HS * (hi - lo), 0.0f, 2.0f);
    echo_of(0.6f, 1.0f, 24, 1.7f);
    spectrum(0.23f, 2048u);
    check("a tone far too loud for the tape: its third partial, dB to it",
          band(1700.0f, 1900.0f, 2048u) - band(500.0f, 700.0f, 2048u), -30.0f, -9.0f);
}

/* a key pressed harder: it trembles a little, and opens; all let go; silence at once; a block is a block */
static void test_hands(void)
{
    float a = 0.0f, b = 0.0f;
    for (uint32_t env = 0; env < ENVS; env++) {
        float stray[2] = {0}, shine[2] = {0};
        for (uint32_t i = 0; i < 10u; i++) {      /* (five notes: the room answers each in its own way) */
            uint32_t hard = i & 1u;
            int32_t note = 57 + 6 * (int32_t)(i / 2u);
            float hz = 440.0f * powf(2.0f, (float)(note - 69) / 12.0f);
            alone(env, P_KEYS);
            on(0.0f, P_KEYS, note, 0.6f, 0.0f);
            play(0.3f);
            snd_press(note, (float)hard);
            play(1.7f);
            stray[hard] += 0.2f * strays(1.2f, 2.0f, hz, 44100.0f);
            spectrum(1.0f, 32768u);
            shine[hard] += 0.2f * power_at(2.0f * hz, 32768u);
        }
        check(SAY("environment %u: a key pressed hard strays by, cents more", env + 1u), stray[1] - stray[0], 5.0f,
              40.0f);
        check("    and its second partial grows by, dB", shine[1] - shine[0], 1.0f, 12.0f);
    }
    snd_press(-1, 0.0f);

    fresh(0, -1);
    snd.level[L_DUST] = snd.level[L_BEAT] = snd.space = 0.0f;
    for (uint32_t i = 0; i < 5u; i++)
        on(0.0f, P_PAD, CHORD[0][0][i], 0.6f, 0.0f), on(0.0f, P_KEYS, CHORD[0][0][i], 0.6f, 0.0f);
    play(5.0f);
    a = level_db(4.0f, 5.0f);
    snd_rest();
    play(6.0f);
    check("all let go: after 5 seconds, dB", level_db(10.0f, 11.0f) - a, -200.0f, -35.0f);

    fresh(1, -1);
    snd.level[L_DUST] = 0.0f, snd.space = 1.0f;
    everything(1, 6.0f);
    play(6.0f);
    todos = done;
    snd_panic();
    play((float)BLOCK / 44100.0f);
    play(1.0f);
    check("silence now: over 6 kHz, dB", clicks(5.99f, 6.2f), -200.0f, -40.0f);
    check("    and after a block, dBFS", level_db(6.02f, 7.0f), -200.0f, -120.0f);

    fresh(1, -1);
    everything(1, 60.0f);
    play(60.0f);
    a = loudness(3.0f, 3.0f, 57.0f);
    fresh(1, -1);
    everything(1, 60.0f);
    block = 32;
    play(60.0f);
    block = BLOCK;
    b = loudness(3.0f, 3.0f, 57.0f);
    check("in blocks of 32 it is louder than in blocks of 256 by, dB", b - a, -0.3f, 0.3f);
}

/* everything at once, anyhow, for half a minute: no peak, and it plays on as if nothing had been */
static void test_rough(void)
{
    float want, top = 0.0f, seen = 0.0f;
    fresh(0, -1);
    everything(0, 14.0f);
    play(14.0f);
    want = loudness(4.0f, 4.0f, 10.0f);
    fresh(0, -1);
    dice = 99u;
    for (uint32_t i = 0; i < 1200u; i++) {
        snd.env = (uint32_t)among(0.0f, 2.99f);
        snd.tone = among(0.0f, 1.0f), snd.space = among(0.0f, 1.0f), snd.wear = among(0.0f, 1.0f);
        snd.keys = among(0.0f, 1.0f), snd.near = among(0.0f, 1.0f), snd.run = (float)(int32_t)among(0.0f, 1.99f);
        snd.beat = among(0.0f, 4.0f), snd.tide_tone = among(-1.0f, 1.0f);
        for (uint32_t k = 0; k < NLAYERS; k++)
            snd.level[k] = among(0.0f, 1.0f), snd.tide[k] = among(0.0f, 2.0f);
        for (uint32_t k = 0; k < 12u; k++) {
            uint32_t at = (uint32_t)among(0.0f, 255.0f), part = (uint32_t)among(0.0f, 5.99f);
            int32_t note = (int32_t)among(0.0f, 127.99f);
            if (k < 7u)
                snd_on(at, part, note, among(0.0f, 1.0f), k & 1u ? among(0.0f, 3.0f) : 0.0f);
            else if (k < 9u)
                snd_off(at, part, note);
            else
                snd_drum(at, part, among(0.0f, 1.0f));
            snd_press(note, among(0.0f, 1.0f));
        }
        block = 32u * (1u + (uint32_t)among(0.0f, 7.99f));
        play(0.02f);
        for (uint32_t k = 0; k < NLAYERS; k++)
            seen = fmaxf(seen, snd_view.layer[k]);
    }
    block = BLOCK;
    top = db(peak());
    check("all of it anyhow: its highest peak, dBFS", top, -12.0f, -0.8f);
    check("    the picture's highest level", fmaxf(seen, fmaxf(snd_view.keys, snd_view.out)), 0.0f, 1.0f);
    snd_press(-1, 0.0f);
    snd_panic();
    play(0.01f);
    set(0, -1);
    play(8.0f);
    frames = todos = done = 0;
    everything(0, 14.0f);
    play(14.0f);
    check("    after it, how much louder it plays than before, dB", loudness(4.0f, 4.0f, 10.0f) - want, -1.0f, 1.0f);
}

/* the waves by themselves, at the top of their range and as bent as they get: what is there beside their partials has
 * folded back */
static void test_folding(void)
{
    static const uint8_t FROM[NPARTS] = {31, 64, 72, 72, 79, 79};      /* up to 103: over that it is octaves lower */
    for (uint32_t part = 0; part < NPARTS; part++)
        for (uint32_t env = 0; env < ENVS; env++) {
            float worst = -200.0f;
            for (int32_t note = FROM[part]; note <= 103; note += 3) {
                note_t *v = &sd_note[POOL[part].from];
                float f = hz_of((float)note), f2, all = 0.0f, odd = 0.0f;
                fresh(env, -2);
                if (part == P_VOICE) {   /* (only its source) */
                    v = &sd_note[0];
                    v->t1 = v->t2 = sd_wave_for(THROAT[env].wave, (float)note);
                    v->d1 = v->d2 = (uint32_t)(SD_STEP0 * powf(2.0f, (float)note / 12.0f));
                } else {
                    note_start(part, note, 1.0f, 0.0f);
                    for (; !v->s; v++)
                        ;
                    v->a = v->e = v->sh = 1.0f, v->semi = v->to;
                    v->step = SD_STEP0 * powf(2.0f, v->to / 12.0f);
                    note_tick(v);
                    v->g2 = v->to2 = v->d2 ? 1e-9f * v->to2 / v->to1 : 0.0f;
                }
                v->g1 = v->to1 = 1e-9f;
                f = (float)v->d1 * 5.1337e-6f, f2 = (float)v->d2 * 5.1337e-6f;      /* 22050 / 2^32 */
                frames = 65536u;
                for (uint32_t i = 0; i < frames; i += HN) {
                    memset(il, 0, sizeof il);
                    note_add(v, il, ir, HN, v->g1, v->g2, v->bend > 0.0f, 1);
                    for (uint32_t j = 0; j < HN; j++)
                        out[2u * (i + j)] = out[2u * (i + j) + 1u] = il[j];
                }
                spectrum(0.0f, 65536u);
                for (uint32_t i = 16; i < 32768u; i++) {
                    float hz = 0.5f * (float)i * 44100.0f / 65536.0f, k = hz / f, k2 = f2 > 0.0f ? hz / f2 : 0.0f;
                    all += mag[i] * mag[i];
                    if (fabsf(k - roundf(k)) * f > 3.0f && (f2 <= 0.0f || fabsf(k2 - roundf(k2)) * f2 > 3.0f))
                        odd += mag[i] * mag[i];
                }
                worst = fmaxf(worst, 10.0f * log10f(odd / all + 1e-20f));
            }
            check(SAY("environment %u: the %s, high: beside its partials, dB", env + 1u, PART[part]), worst, -200.0f,
                  -50.0f);
        }
}

int main(int argc, char **argv)
{
    if (argc > 1)
        dir = argv[1];
    (void)&mus_view;
    for (uint32_t env = 0; env < ENVS; env++)
        test_loudness(env);
    if (argc > 2)
        return missed != 0;
    test_tuning();
    test_bass();
    test_shapes();
    test_voice();
    test_moves();
    test_order();
    test_attacks();
    test_folding();
    test_clicks();
    test_jumps();
    test_change();
    test_levels();
    test_frames();
    test_manners();
    test_more_manners();
    test_ring_out();
    test_waiting();
    test_junk();
    test_smooth();
    test_headroom();
    test_up();
    test_tone();
    test_space();
    test_wear();
    test_record();
    test_echo();
    test_hands();
    test_rough();
    test_limit();
    test_silence();
    printf(missed ? "%d MISSED\n" : "all as it should be\n", missed);
    return missed != 0;
}
