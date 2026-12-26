/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* The drums and the air (vellomir.h: beat_*, air_*), at half rate, in the audio interrupt.
 *
 * Every hit is made as it sounds, from two falling notes (a skin, a stick) and two bands of noise (the blow, wires).
 * BT_DRUM has the numbers, one row for each drum of each environment. A hit takes them along when it starts, each a few
 * per cent off: no two hits are the same, and a change of environment leaves what sounds alone. All of them go through
 * a small dark room, one worn sampler and one soft ceiling.
 *
 * The air, which is the layer DUST, has two parts: the surface of a record (hiss, and ticks of dust, more with
 * snd.wear), and what is outside: a row of AR_OUTSIDE for each environment. */

#define BT_N 16u                         /* frames in a step: what moves slowly is worked out once a step */
#define BT_MS(ms) ((ms) * (HS / 1000.0f))     /* frames */
#define BT_INLINE static inline __attribute__((always_inline))

static uint32_t bt_seed = 1u;            /* what is left to chance */
BT_INLINE uint32_t bt_next(uint32_t s) { return s * 747796405u + 2891336453u; }
BT_INLINE float bt_float(uint32_t s) { return (float)(int32_t)s * 4.6566129e-10f; }    /* -1..1 */
static float bt_rand(void) { return bt_float(bt_seed = bt_next(bt_seed)); }
static float bt_about(float x, float by) { return x * (1.0f + by * bt_rand()); }       /* by: 0.05 is +- 5 % */

/* ------------------------------------------------------- a two-pole filter --- */
enum { BT_LOW, BT_BAND, BT_HIGH };
typedef struct { float b0, b1, b2, a1, a2, s1, s2; } bt_filt_t;
static void bt_filt_set(bt_filt_t *f, uint32_t kind, float hz, float q)     /* (what rings in it stays) */
{
    float w = hz / HS, s = fm_sin_turns(w), c = fm_sin_turns(w + 0.25f), al = 0.5f * s / q, k = 1.0f / (1.0f + al);
    f->a1 = -2.0f * c * k, f->a2 = (1.0f - al) * k;
    f->b0 = (kind == BT_LOW ? 0.5f - 0.5f * c : kind == BT_BAND ? al : 0.5f + 0.5f * c) * k;
    f->b1 = (kind == BT_LOW ? 2.0f : kind == BT_BAND ? 0.0f : -2.0f) * f->b0;
    f->b2 = kind == BT_BAND ? -f->b0 : f->b0;
}
BT_INLINE float bt_filt(bt_filt_t *f, float x)
{
    float y = f->b0 * x + f->s1;
    f->s1 = f->b1 * x - f->a1 * y + f->s2;
    f->s2 = f->b2 * x - f->a2 * y;
    return y;
}

/* --------------------------------------------------------------- the drums --- */
typedef struct {
    float level, law;                    /* how loud a full hit is; how fast a softer one gets softer */
    float press;                         /* how long it holds before it falls, as if pressed; 0: not at all */
    float pan, room;                     /* -1..1; how much the rooms get */
    float rise, fall;                    /* ms: its start; how fast its notes fall to their pitch */
    struct { float hz, from, ms, amp; } note[2];     /* from: how many times higher it starts; ms: until 20 dB down */
    struct { uint8_t kind; float hz, q, ms, amp; } noise[2];
    float rattle;                        /* the second noise shakes with the notes: wires on a skin */
    float warm;                          /* the first note's 2nd and 3rd partial while it is loud: for small speakers */
} bt_drum_t;
static const bt_drum_t BT_DRUM[ENVS][NDRUMS] = {
    {   /* low, slow and heavy, the room wide */
        [D_KICK] = {0.55f, 1.38f, 5, 0, 0.18f, 1.8f, 36, {{47, 2, 400, 0.9f}, {83, 1.8f, 160, 0.5f}},
                    {{BT_LOW, 700, 0.7f, 30, 2}, {BT_BAND, 1800, 0.6f, 110, 0.03f}}, 0, 1.9f},
        [D_SNARE] = {0.95f, 1.41f, 6, 0, 0.75f, 0.9f, 25, {{168, 1.14f, 85, 0.62f}, {305, 1.1f, 62, 0.44f}},
                     {{BT_BAND, 900, 0.5f, 70, 0.95f}, {BT_BAND, 2700, 0.55f, 190, 0.44f}}, 1, 0},
        [D_RIM] = {0.84f, 1.28f, 0.5f, 0.12f, 0.3f, 0.35f, 8, {{430, 1.04f, 35, 0.6f}, {1250, 1, 22, 0.42f}},
                   {{BT_BAND, 1900, 0.7f, 14, 0.8f}, {BT_BAND, 750, 0.7f, 31, 0.7f}}, 0, 0},
        [D_HAT] = {1.1f, 1.16f, 1, 0.1f, 0.15f, 0.5f, 10, {{0}},
                   {{BT_HIGH, 4600, 1, 44, 1}, {BT_BAND, 5600, 3, 50, 0.5f}}, 0, 0},
        [D_OPEN] = {0.88f, 1.2f, 2, 0.1f, 0.2f, 0.75f, 40, {{0}},
                    {{BT_HIGH, 4300, 0.9f, 308, 0.9f}, {BT_BAND, 5400, 3, 325, 0.5f}}, 0, 0},
        [D_SHAKE] = {1.28f, 0.82f, 1, -0.12f, 0.2f, 12.5f, 10, {{0}}, {{BT_BAND, 4600, 0.9f, 58, 1}}, 0, 0},
    },
    {   /* small, light and close */
        [D_KICK] = {0.68f, 1.37f, 6, 0, 0.12f, 1.4f, 26, {{54, 1.8f, 248, 0.9f}, {98, 1.6f, 115, 0.54f}},
                    {{BT_LOW, 900, 0.7f, 22, 2}, {BT_BAND, 2200, 0.6f, 90, 0.025f}}, 0, 1.9f},
        [D_SNARE] = {1.25f, 1.21f, 5, 0, 0.3f, 2.6f, 22, {{205, 1.1f, 60, 0.46f}, {350, 1.06f, 46, 0.34f}},
                     {{BT_BAND, 1200, 0.5f, 60, 0.62f}, {BT_BAND, 3400, 0.6f, 150, 0.58f}}, 0.5f, 0},
        [D_RIM] = {1.9f, 1.38f, 0.5f, 0.12f, 0.25f, 0.35f, 8, {{460, 1.04f, 31, 0.6f}, {1500, 1, 20, 0.42f}},
                   {{BT_BAND, 2200, 0.7f, 12, 0.8f}, {BT_BAND, 850, 0.7f, 28, 0.7f}}, 0, 0},
        [D_HAT] = {1.2f, 1.18f, 1, 0.1f, 0.12f, 0.5f, 10, {{0}},
                   {{BT_HIGH, 5000, 1, 38, 1}, {BT_BAND, 6100, 3, 42, 0.5f}}, 0, 0},
        [D_OPEN] = {1.07f, 1.24f, 2, 0.1f, 0.2f, 0.75f, 40, {{0}},
                    {{BT_HIGH, 4700, 0.9f, 265, 0.9f}, {BT_BAND, 5800, 3, 285, 0.5f}}, 0, 0},
        [D_SHAKE] = {2.15f, 0.87f, 1, -0.12f, 0.2f, 13.8f, 10, {{0}}, {{BT_BAND, 5000, 0.9f, 52, 1}}, 0, 0},
    },
    {   /* dark and far away, mostly room */
        [D_KICK] = {0.62f, 1.34f, 5, 0, 0.38f, 2.4f, 34, {{48, 1.9f, 338, 0.9f}, {79, 1.7f, 145, 0.48f}},
                    {{BT_LOW, 420, 0.7f, 32, 2.1f}, {BT_BAND, 1500, 0.6f, 110, 0.02f}}, 0, 1.7f},
        [D_SNARE] = {0.58f, 1.17f, 6, 0, 2, 1.6f, 25, {{176, 1.12f, 82, 0.6f}, {318, 1.08f, 60, 0.42f}},
                     {{BT_BAND, 800, 0.5f, 70, 0.95f}, {BT_BAND, 2200, 0.55f, 180, 0.42f}}, 1, 0},
        [D_RIM] = {1.55f, 1.33f, 0.5f, 0.12f, 0.65f, 0.5f, 8, {{410, 1.04f, 37, 0.6f}, {1150, 1, 24, 0.42f}},
                   {{BT_BAND, 1700, 0.7f, 14, 0.8f}, {BT_BAND, 700, 0.7f, 34, 0.7f}}, 0, 0},
        [D_HAT] = {1.45f, 1.14f, 1, 0.12f, 0.6f, 0.6f, 10, {{0}},
                   {{BT_HIGH, 4200, 0.9f, 46, 1}, {BT_BAND, 5200, 3, 52, 0.5f}}, 0, 0},
        [D_OPEN] = {1.6f, 1.24f, 2, 0.12f, 0.8f, 0.9f, 40, {{0}},
                    {{BT_HIGH, 3900, 0.9f, 312, 0.9f}, {BT_BAND, 5000, 3, 325, 0.5f}}, 0, 0},
        [D_SHAKE] = {1.7f, 0.85f, 1, -0.12f, 0.8f, 12.5f, 10, {{0}}, {{BT_BAND, 4200, 0.9f, 58, 1}}, 0, 0},
    },
};

typedef struct { float amp, a, by, now; } bt_ebb_t;      /* a loudness that holds, then falls: a falls evenly, and
                                          * a / (1 + a) of amp is heard */
typedef struct {                         /* one hit */
    uint32_t on, wait;                   /* it sounds, or will; frames until it starts */
    uint32_t cut_at;                     /* cut short: frames until that starts, */
    float cut, gone;                     /* what goes each frame, how much of it has gone */
    float pan, room, rattle, warm;
    float rise, rise_by;                 /* what the start still lacks: 1 .. 0 */
    float fall, fall_by;                 /* how far its notes still have to fall: 1 .. 0 */
    struct { float u, v, w, from; bt_ebb_t ebb; } note[2];    /* u, v: a point that goes round, w turns a frame */
    struct { bt_filt_t f; bt_ebb_t ebb; } noise[2];
    uint32_t seed;                       /* its own noise: its drum's, so nearly the same each time */
} bt_hit_t;
static bt_hit_t bt_hit[NDRUMS][2] PLAT_POOL;     /* two of each drum: one sounds while the one before it ends */

static struct {
    uint32_t seed;                       /* new noise for all of them */
    float wear;                          /* snd.wear, smoothed */
    float turn, held;                    /* the worn sampler */
    bt_filt_t top[2];
    uint32_t at;                         /* the small room */
    float low, damp[6], last[2];
    uint32_t left;                       /* frames until all of it is silent */
    volatile uint32_t quiet;
} bt;
#define BT_ROOM 2048u                    /* the small room's delays, at a quarter of the rate: a power of two */
static float bt_line[BT_ROOM] PLAT_POOL;

static void bt_ebb_set(bt_ebb_t *e, float amp, float press, float ms)
{
    e->amp = amp * (1.0f + press) / press, e->a = press, e->now = amp;
    e->by = fm_exp2f(-(3.3219281f + fm_log2f(1.0f + 0.9f * press)) * (float)BT_N / BT_MS(ms));
}
BT_INLINE float bt_ebb_step(bt_ebb_t *e)      /* once a step: what to add each frame */
{
    e->a *= e->by;
    return (e->amp * e->a / (1.0f + e->a) - e->now) * (1.0f / (float)BT_N);
}

static void bt_clear(void)
{
    memset(bt_hit, 0, sizeof bt_hit);
    memset(bt_line, 0, sizeof bt_line);
    memset(&bt, 0, sizeof bt);
    bt.wear = snd.wear;
}

static void bt_cut(uint32_t drum, uint32_t at, float ms)      /* what sounds of a drum ends at `at`, in so many ms */
{
    for (bt_hit_t *h = bt_hit[drum]; h < bt_hit[drum] + 2; h++)
        if (h->on && h->cut == 0.0f && h->wait <= at)
            h->cut_at = at, h->cut = 1.0f / BT_MS(ms);
}

static void beat_hit(uint32_t at, uint32_t drum, float vel)
{
    const bt_drum_t *d = &BT_DRUM[snd.env][drum];
    bt_hit_t *h = bt_hit[drum];
    float loud, press, tune, tone, len;
    if (vel <= 0.0f)
        return;
    if (bt.quiet)
        bt_clear();
    vel = fm_minf(vel, 1.0f);
    bt_cut(drum, at, 3.0f);
    if (drum == D_HAT)
        bt_cut(D_OPEN, at, 8.0f);
    if (h[0].on && (!h[1].on || h[1].rise + h[1].gone > h[0].rise + h[0].gone))
        h++;                             /* none is free: the one that is heard least */
    memset(h, 0, sizeof *h);
    /* a softer hit is shorter, darker and less pressed */
    loud = bt_about(d->level * fm_powf(vel, d->law), 0.04f);
    press = 0.05f + d->press * vel;
    tune = bt_about(1.0f, 0.013f), len = bt_about(0.65f + 0.35f * vel, 0.05f);
    h->on = 1, h->wait = at;
    h->pan = d->pan, h->room = d->room;
    h->rise = 1.0f, h->rise_by = fm_expf(-1.0f / BT_MS(bt_about(d->rise * (1.4f - 0.4f * vel), 0.1f)));
    h->fall = 1.0f, h->fall_by = fm_expf(-(float)BT_N / BT_MS(bt_about(d->fall, 0.04f)));
    h->rattle = d->rattle / loud, h->warm = d->warm;
    h->seed = 1u + drum + NDRUMS * snd.env;
    for (uint32_t i = 0; i < 2u; i++) {
        h->note[i].u = 1.0f, h->note[i].w = d->note[i].hz * tune / HS;
        h->note[i].from = bt_about(d->note[i].from - 1.0f, 0.05f) * (0.6f + 0.4f * vel);
        bt_ebb_set(&h->note[i].ebb, bt_about(d->note[i].amp * loud, 0.08f), press, d->note[i].ms * len + 1.0f);
        loud *= 0.7f + 0.3f * vel;       /* the noise gets softer than the first note, and what comes second too */
        if (d->noise[i].amp <= 0.0f)
            continue;
        bt_ebb_set(&h->noise[i].ebb, bt_about(d->noise[i].amp * loud, 0.08f), press, d->noise[i].ms * len + 1.0f);
        tone = bt_about(d->noise[i].hz * (0.7f + 0.3f * vel), 0.03f);
        bt_filt_set(&h->noise[i].f, d->noise[i].kind, tone, d->noise[i].q);
    }
}

#define BT_NOTHING 1e-4f                 /* -80 dB: no longer heard */
/* a step of one hit. fresh: new noise, the same for all of them */
static void bt_hit_step(bt_hit_t *h, const float *fresh, float *mid, float *side, float *room)
{
    float y[BT_N] = {0}, x[BT_N];
    uint32_t k, i, k0 = h->wait, k1 = h->cut_at, on = 0;
    h->wait = k0 > BT_N ? k0 - BT_N : 0u, h->cut_at = k1 > BT_N ? k1 - BT_N : 0u;
    if (k0 >= BT_N)
        return;
    for (i = 0; i < 2u; i++) {
        float e = h->note[i].ebb.now, u = h->note[i].u, v = h->note[i].v, warm = i ? 0.0f : h->warm, w, c, s, by;
        if (e < BT_NOTHING)
            continue;
        on = 1;
        w = h->note[i].w * (1.0f + h->note[i].from * h->fall);
        c = fm_sin_turns(w + 0.25f), s = fm_sin_turns(w), by = bt_ebb_step(&h->note[i].ebb);
        for (k = k0; k < BT_N; k++) {
            float t = u * c - v * s;
            v = u * s + v * c, u = t;
            e += by;
            y[k] += v * e * (1.0f + e * u * (warm + 2.0f * warm * u));     /* (v * u is an octave higher) */
        }
        h->note[i].u = u, h->note[i].v = v, h->note[i].ebb.now = e;
    }
    h->fall *= h->fall_by;
    if (h->noise[0].ebb.now >= BT_NOTHING || h->noise[1].ebb.now >= BT_NOTHING)
        for (k = k0; k < BT_N; k++)
            x[k] = bt_float(h->seed = bt_next(h->seed)) * 0.9f + fresh[k] * 0.45f;
    for (i = 0; i < 2u; i++) {
        bt_filt_t f = h->noise[i].f;
        float e = h->noise[i].ebb.now, rattle = i ? h->rattle : 0.0f, by;
        if (e < BT_NOTHING)
            continue;
        on = 1;
        by = bt_ebb_step(&h->noise[i].ebb);
        for (k = k0; k < BT_N; k++) {
            e += by;
            y[k] += bt_filt(&f, x[k]) * e * (1.0f + rattle * y[k]);
        }
        h->noise[i].f = f, h->noise[i].ebb.now = e;
    }
    if (h->rise > 0.0005f)
        for (k = k0; k < BT_N; k++)
            h->rise *= h->rise_by, y[k] *= (1.0f - h->rise) * (1.0f - h->rise);
    if (h->cut > 0.0f)
        for (k = k1; k < BT_N; k++)
            h->gone = fm_minf(h->gone + h->cut, 1.0f), y[k] *= 1.0f - h->gone;
    for (k = k0; k < BT_N; k++) {
        mid[k] += y[k];
        side[k] += y[k] * h->pan;
        room[k] += y[k] * h->room;
    }
    h->on = on && h->gone < 1.0f;
}

/* a small dark room at a quarter of the rate: two all-passes thicken what comes in, six delays feed each other */
#define BT_LINES 6u
static void bt_room_step(const float *in, float *l, float *r)
{
    /* where each begins; the next one is its end. The lengths were searched for: no two ways through take as long,
     * which would sound like a second blow */
    static const uint16_t AT[BT_LINES + 3u] = {0, 75, 167, 327, 438, 837, 1110, 1350, 1603};
    bt.low = fm_fabsf(bt.low) > 1e-15f ? bt.low : 0.0f;      /* (many computers are slow with what is nearly 0) */
    for (uint32_t k = 0; k < BT_N; k += 2u) {
        float x = 0.5f * (in[k] + in[k + 1u]), first = 0.0f, sum = 0.0f, a;
        uint32_t at = --bt.at, i;
        bt.low += (x - bt.low) * 0.16f;
        x -= bt.low;
        for (i = 0; i < 2u; i++) {
            a = bt_line[(at + AT[i + 1u]) % BT_ROOM];
            x -= 0.6f * a;
            bt_line[(at + AT[i]) % BT_ROOM] = x;
            x = a + 0.6f * x;
            if (!i)
                first = x;
        }
        for (i = 0; i < BT_LINES; i++) {
            bt.damp[i] += (bt_line[(at + AT[i + 3u]) % BT_ROOM] - bt.damp[i]) * 0.45f;
            sum += bt.damp[i];
        }
        for (i = 0; i < BT_LINES; i++)
            bt_line[(at + AT[i + 2u]) % BT_ROOM] = x + (bt.damp[i] - sum * (2.0f / (float)BT_LINES)) * 0.62f;
        a = 0.7f * (bt.damp[0] - bt.damp[2] + bt.damp[4] + x);
        l[k] = bt.last[0], l[k + 1u] = 0.5f * (bt.last[0] + a), bt.last[0] = a;
        a = 0.7f * (bt.damp[1] - bt.damp[3] + bt.damp[5] + first);
        r[k] = bt.last[1], r[k + 1u] = 0.5f * (bt.last[1] + a), bt.last[1] = a;
    }
}

#define BT_TOP 0.39f                     /* no peak is higher: -8.2 dBFS */
BT_INLINE float bt_soft(float x)         /* what is quiet passes, what is loud bends, up to a ceiling */
{
    float a = x * (1.0f / (1.5f * BT_TOP));
    return a * a < 1.0f ? x * (1.0f - a * a * (1.0f / 3.0f)) : a > 0.0f ? BT_TOP : -BT_TOP;
}

static void bt_step(float *l, float *r, float *far)
{
    float mid[BT_N] = {0}, side[BT_N] = {0}, room[BT_N] = {0}, fresh[BT_N], rl[BT_N], rr[BT_N];
    float grain = 0.1f + 0.25f * bt.wear, breath = 0.02f + 0.04f * bt.wear, turn = bt.turn, held = bt.held;
    bt_filt_t fl = bt.top[0], fr = bt.top[1];
    uint32_t k, i;
    for (k = 0; k < BT_N; k++)
        fresh[k] = bt_float(bt.seed = bt_next(bt.seed));
    for (i = 0; i < NDRUMS; i++)
        for (k = 0; k < 2u; k++)
            if (bt_hit[i][k].on)
                bt_hit_step(&bt_hit[i][k], fresh, mid, side, room), bt.left = (uint32_t)(0.5f * HS);
    bt_room_step(room, rl, rr);
    for (k = 0; k < BT_N; k++) {
        float x = mid[k];
        turn += 0.55f;                   /* the worn sampler: fewer samples, fewer steps, some breath */
        if (turn >= 1.0f)
            turn -= 1.0f, held = (float)((int32_t)(x * 512.0f + 4096.5f) - 4096) * (1.0f / 512.0f);
        x += (held - x) * grain + x * breath * fresh[k];
        l[k] += bt_soft(bt_filt(&fl, x + rl[k] + side[k]));
        r[k] += bt_soft(bt_filt(&fr, x + rr[k] - side[k]));
        far[k] += 0.6f * room[k] + 0.12f * (rl[k] + rr[k]);
    }
    bt.turn = turn, bt.held = held;
    bt.top[0] = fl, bt.top[1] = fr;
}

static void beat_quiet(void) { bt.quiet = 1; }

static void beat_render(float *l, float *r, float *far, uint32_t n)
{
    if (bt.quiet)
        bt_clear();
    for (uint32_t i = 0; i < NDRUMS && !bt.left; i++)
        bt.left = bt_hit[i][0].on | bt_hit[i][1].on;
    if (!bt.left)
        return;
    bt.wear += (snd.wear - bt.wear) * 0.1f;
    for (uint32_t i = 0; i < 2u; i++)
        bt_filt_set(&bt.top[i], BT_LOW, 9500.0f * fm_exp2f(-0.9f * bt.wear), 0.6f);
    for (uint32_t k = 0; k < n && bt.left; k += BT_N) {
        bt_step(l + k, r + k, far + k);
        bt.left -= bt.left > BT_N ? BT_N : bt.left;
    }
}

/* ----------------------------------------------------------------- the air --- */
/* what is outside: for each ear a band of noise that moves slowly by itself, and a rumble under it */
typedef struct {
    float hz, q, loud, rumble;
    float roam, swell, every;            /* how far the band moves, octaves; its loudness, dB; about how often, s */
    uint32_t grains;                     /* 1: it is made of small grains */
    float pings;                         /* short soft rings in it, a second */
} ar_outside_t;
static const ar_outside_t AR_OUTSIDE[ENVS] = {
    {290, 1.2f, 0.0400f, 0.0400f, 0.6f, 3, 12, 0, 0},         /* low; it moves the most */
    {105, 1.4f, 0.079f, 0.033f, 0.2f, 1, 15, 0, 0},           /* the lowest, nearly still */
    {1900, 0.5f, 0.0255f, 0.058f, 0.1f, 0.7f, 20, 1, 1.8f},   /* high and even, in small grains */
};

/* a slow wandering between -1 and 1 that never repeats: a new aim now and then, followed softly */
typedef struct { float now, lag, aim, left; } ar_wander_t;
static float ar_wander(ar_wander_t *w, float dt, float every)
{
    if ((w->left -= dt) <= 0.0f)
        w->aim = bt_rand(), w->left = every * (1.0f + 0.5f * bt_rand());
    dt *= 3.0f / every;
    w->lag += (w->aim - w->lag) * dt;
    return w->now += (w->lag - w->now) * dt;
}

typedef struct { bt_filt_t f; float low, grain; ar_wander_t hz, loud, quick; } ar_ear_t;
typedef struct { float u, v, c, s, up, rise, rise_by, l, r; uint32_t left; } ar_ping_t;     /* a short soft ring */
typedef struct { float at, hz, loud; uint32_t turns, of; } ar_spot_t;     /* it ticks once a turn, so many more times */
#define AR_PINGS 8u
#define AR_SPOTS 3u
static struct {
    uint32_t seed[2];
    float wear, turn;                    /* snd.wear, smoothed; 0..1 round the record */
    float lo[2], hi[2];                  /* the hiss */
    float here[ENVS];                    /* how much of each outside is there: 0..1 */
    ar_ear_t ear[ENVS][2];
    ar_wander_t dust;
    float due, ping_due;                 /* how much chance is left until the next tick, the next ping */
    ar_spot_t spot[AR_SPOTS];
    ar_ping_t ping[AR_PINGS];
} ar;

static float ar_any(void) { return fm_fabsf(bt_rand()); }              /* 0..1 */
static float ar_wait(void) { return -fm_logf(ar_any() + 1e-6f); }      /* until what comes by chance: 1 on average */

/* loud: its peak; pan: -1..1; up: how much higher it ends */
static void ar_ping(float hz, float ms, float rise, float loud, float pan, float up)
{
    float w = hz / HS, by = fm_exp2f(-3.3219281f / BT_MS(ms));
    ar_ping_t *p = ar.ping;
    while (p->left)
        if (++p == ar.ping + AR_PINGS)
            return;
    p->u = 1.0f, p->v = 0.0f, p->c = fm_sin_turns(w + 0.25f) * by, p->s = fm_sin_turns(w) * by;
    p->up = FM_TWO_PI * w * up * (float)BT_N / BT_MS(ms);
    p->rise = 1.0f, p->rise_by = fm_expf(-1.0f / BT_MS(rise));
    p->l = loud * fm_minf(1.0f, 1.0f - pan), p->r = loud * fm_minf(1.0f, 1.0f + pan);
    p->left = (uint32_t)BT_MS(ms * 3.5f) + BT_N;
}

static void ar_pings(float *l, float *r, uint32_t n)
{
    for (uint32_t i = 0; i < AR_PINGS; i++) {
        ar_ping_t p = ar.ping[i];
        for (uint32_t k = 0; k < n && p.left; k++) {
            float t = p.u * p.c - p.v * p.s;
            p.v = p.u * p.s + p.v * p.c, p.u = t;
            p.rise *= p.rise_by, t = p.v * (1.0f - p.rise);
            l[k] += t * p.l, r[k] += t * p.r;
            if (k % BT_N < BT_N - 1u)
                continue;
            t = p.c - p.s * p.up, p.s += p.c * p.up, p.c = t;
            p.rise = p.rise > 1e-6f ? p.rise : 0.0f;     /* (as in the small room) */
            p.left -= p.left > BT_N ? BT_N : p.left;
        }
        ar.ping[i] = p;
    }
}

/* the bed, one ear: what is outside (while one melts into another: both), and with the first of them the hiss */
static void ar_bed(float *to, uint32_t side, uint32_t n, float dt, float hiss)
{
    float lo = ar.lo[side], hi = ar.hi[side];
    uint32_t seed = ar.seed[side];
    for (uint32_t i = 0; i < ENVS; i++) {
        const ar_outside_t *o = &AR_OUTSIDE[i];
        ar_ear_t *a = &ar.ear[i][side];
        float low = a->low, g = a->grain, to_g = 1.0f, loud, rumble, by;
        bt_filt_t f;
        if (ar.here[i] <= 0.0f)
            continue;
        loud = ar_wander(&a->loud, dt, o->every) + 0.4f * ar_wander(&a->quick, dt, 0.15f * o->every);
        loud = fm_sqrtf(ar.here[i]) * fm_db2lin(o->swell * loud);
        rumble = loud * o->rumble, loud *= o->loud;
        bt_filt_set(&a->f, BT_BAND, o->hz * fm_exp2f(o->roam * ar_wander(&a->hz, dt, o->every)), o->q);
        f = a->f;
        for (uint32_t k = 0; k < n; k += BT_N, g = to_g) {
            if (o->grains)               /* one comes in every step or two, some of them larger, and dies away */
                to_g = 0.05f + g * 0.72f + 0.95f * fm_maxf(bt_rand() - 0.2f, 0.0f);
            by = (to_g - g) * (1.0f / (float)BT_N);
            for (uint32_t j = k; j < k + BT_N; j++) {
                float x = bt_float(seed = bt_next(seed));
                g += by;
                low += (x - low) * 0.03f, lo += (x - lo) * 0.09f, hi += (x - hi) * 0.42f;
                to[j] += bt_filt(&f, x) * loud * g + low * rumble + (0.35f * x + 0.9f * hi + 1.1f * lo) * hiss;
            }
        }
        a->f = f, a->low = low, a->grain = g;
        hiss = 0.0f;
    }
    ar.seed[side] = seed, ar.lo[side] = lo, ar.hi[side] = hi;
}

/* dust: ticks by chance, at some times more than at others, some in little groups, most of them tiny; and spots that
 * tick at each turn of the record for a while */
static void ar_tick(float hz, float loud, float pan) { ar_ping(hz, 2300.0f / hz, 0.05f, loud, pan, 0.0f); }
static void ar_dust(float dt)
{
    float w = ar.wear, most = 0.008f + 0.066f * w, step = dt * (1.0f / 1.8f), x;      /* (1.8 s a turn) */
    ar.due -= dt * (0.2f + 28.0f * w * fm_sqrtf(w)) * fm_exp2f(ar_wander(&ar.dust, dt, 20.0f));
    if (ar.due <= 0.0f) {
        x = ar_any();
        ar_tick(2100.0f * fm_exp2f(1.3f * bt_rand()), most * fm_db2lin(-32.0f * (1.0f - x * x * x)), 0.7f * bt_rand());
        ar.due = ar_wait() * (ar_any() < 0.3f ? 0.05f : 1.4f);
    }
    for (ar_spot_t *p = ar.spot; p < ar.spot + AR_SPOTS; p++) {
        if (!p->turns) {
            if (ar_any() < dt * 0.05f * w) {
                p->turns = p->of = 8u + (uint32_t)(16.0f * ar_any()), p->at = ar_any();
                p->hz = 1700.0f * fm_exp2f(bt_rand()), p->loud = most * fm_db2lin(-5.0f - 12.0f * ar_any());
            }
            continue;
        }
        x = p->at - ar.turn;
        if (x + (x < 0.0f ? 1.0f : 0.0f) < step) {
            x = (float)p->turns-- / (float)(p->of + 1u);          /* it comes and goes softly */
            ar_tick(p->hz, bt_about(p->loud * 4.0f * x * (1.0f - x), 0.3f), 0.0f);
        }
    }
    ar.turn += step;
    if (ar.turn >= 1.0f)
        ar.turn -= 1.0f;
}

static void air_render(float *l, float *r, uint32_t n)
{
    float dt = (float)n / HS, hiss, x;
    ar.wear += (snd.wear - ar.wear) * fm_minf(1.0f, dt * 20.0f);
    for (uint32_t i = 0; i < ENVS; i++)      /* 3 s from one to another */
        ar.here[i] = fm_clampf(ar.here[i] + (i == snd.env ? dt : -dt) * (1.0f / 3.0f), 0.0f, 1.0f);
    hiss = 0.0072f * (0.3f + 2.0f * ar.wear) * (1.0f + 0.07f * fm_sin_turns(ar.turn));    /* (it swells once a turn) */
    ar_bed(l, 0, n, dt, hiss);
    ar_bed(r, 1, n, dt, hiss);
    ar_dust(dt);
    ar.ping_due -= dt * AR_OUTSIDE[snd.env].pings;
    if (ar.ping_due <= 0.0f) {
        x = ar_any();
        x = 0.022f * ar.here[snd.env] * fm_db2lin(-18.0f * (1.0f - x * x));
        ar_ping(1150.0f * fm_exp2f(0.8f * bt_rand()), 20.0f + 8.0f * bt_rand(), 0.7f, x, bt_rand(), 0.25f);
        ar.ping_due = ar_wait();
    }
    ar_pings(l, r, n);
}

static void beat_init(void)
{
    bt_clear();
    memset(&ar, 0, sizeof ar);
    ar.seed[0] = 0x3C6EF372u, ar.seed[1] = 0xDAA66D2Bu;
    ar.wear = snd.wear;
    ar.here[snd.env] = 1.0f;
    ar.due = ar.ping_due = 1.0f;
}
