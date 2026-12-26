/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* The sound: the instruments, the room, the echo, the mix. Everything is made as it is played, in the audio interrupt.
 *
 *   notes (one engine for all that is struck, plucked, bowed or held), the far voice, the beat and the air (beat.c)
 *     -> each part's level -> the mix, the echo, the room -> tone -> wear -> limiter -> up to 44.1 kHz -> MASTER
 *
 * It runs at half rate (HS). What moves is looked at once a tick, 16 frames, and goes there in a straight line; a note
 * counts its own ticks, so it starts at its own frame. An environment is three rows of numbers: INST (how each part's
 * notes sound), THROAT (its far voice) and PLACE (how far away everything is). A note keeps the row it started with;
 * the place melts into the next one. Levels are measured: tests/sound_test.c says how loud each part has to be. */
#define TICK 16u
#define TICKS (HS / 16.0f)               /* in a second */

/* the share of the way to go in a tick to be nearly (63 %) there after s seconds; what is left of a sound after a tick
 * when it dies away by 40 dB in s seconds */
static float sd_ease(float s) { return 1.0f - fm_exp2f(-1.0468535e-3f / s); }
static float sd_fade(float s) { return fm_exp2f(-4.8209387e-3f / s); }

static uint32_t sd_dice = 0x2545F491u;
static inline float sd_noise(void)       /* -1..1 */
{
    sd_dice = sd_dice * 1664525u + 1013904223u;
    return (float)(int32_t)sd_dice * 4.656613e-10f;
}
static float sd_among(float a, float b) { return a + (b - a) * (0.5f + 0.5f * sd_noise()); }
/* x on its way to `to`, a share of it at a time; and there when it all but is: it would never arrive, and what is left
 * gets so small that many computers are slow with it */
static inline float sd_go(float x, float to, float share)
{
    x += (to - x) * share;
    return fm_fabsf(to - x) < 1e-6f ? to : x;
}

/* ------------------------------------------------------------------ waves --- */
/* One turn of a sound, 256 points, made at boot from its partials, again every few semitones: the bumps in its spectrum
 * stay where they are whatever the note, as the body of a real instrument has them, and nothing folds back */
enum { W_SINE, W_BOW, W_HORN, W_PIPE, W_OH, W_AH, W_FELT, W_WIRE, W_DEEP, W_LOWS, W_THROAT, W_REED, NWAVES };
typedef struct {
    int16_t lo, step, n;                 /* its first table's note, semitones to the next one, how many */
    int16_t first, last;                 /* the lowest and the highest partial */
    int16_t fall, top, even;             /* partial k: 1/k^(fall/100), 12 dB an octave less over top Hz; even ones, % */
    int16_t f1, g1, w1, f2, g2, w2;      /* two bumps: Hz, how much (%), how wide (Hz) */
} wave_t;
static const wave_t WAVE[NWAVES] = {
    [W_SINE]   = {60, 12,  1,  1,  1,   0, 9000, 100,    0,   0, 100,    0,   0, 100},
    [W_BOW]    = {33,  6, 12,  1, 40,  80, 3800,  85,  290, 120, 110, 1250, 130, 350},      /* bowed, dark */
    [W_HORN]   = {33,  6, 12,  1, 40,  50, 2200, 100,  480, 110, 170, 1500, 150, 420},      /* blown, muted */
    [W_PIPE]   = {66, 12,  1,  1,  9, 100, 4500,  10,    0,   0, 100,    0,   0, 100},      /* hollow */
    [W_OH]     = {45,  6,  6,  1, 40,  85, 3400, 100,  400, 260,  95,  800, 220, 140},
    [W_AH]     = {45,  6,  6,  1, 40,  75, 4200, 100,  660, 240, 120, 1120, 240, 170},
    [W_FELT]   = {42,  8,  6,  1, 20, 115, 1600,  85,  230,  80,  90,    0,   0, 100},     /* a soft hammer's string, */
    [W_WIRE]   = {42,  8,  6,  1, 36,  50, 4200,  90,  900,  90, 350,    0,   0, 100},     /* and its brighter start */
    [W_DEEP]   = {28,  8,  2,  1,  5, 150,  150, 100,    0,   0, 100,    0,   0, 100},      /* a bass, */
    [W_LOWS]   = {28,  8,  2,  2, 24,  70,  650, 100,    0,   0, 100,    0,   0, 100},      /* and its pluck */
    [W_THROAT] = {40,  7,  7,  1, 40,  90, 3600, 100,    0,   0, 100,    0,   0, 100},
    [W_REED]   = {56,  8,  4,  1, 28,  60, 2600,  30,    0,   0, 100,    0,   0, 100},
};
#define WAVE_TABLES 65                   /* the sum of their n */
#define WAVE_RMS 7500.0f                 /* they are all as strong */
static int16_t sd_wave[WAVE_TABLES][257] PLAT_POOL;     /* (the first point again at the end) */
static uint8_t sd_wave_at[NWAVES];       /* where each one's tables begin */

static float sd_bump(float f, int32_t at, int32_t wide)
{
    f = (f - (float)at) / (float)wide;
    return 0.01f / (1.0f + f * f);
}
static void sd_waves(float *x)           /* x: 256 floats to work in */
{
    uint32_t w, at = 0, i;
    for (w = 0; w < NWAVES; w++) {
        const wave_t *d = &WAVE[w];
        sd_wave_at[w] = (uint8_t)at;
        for (int32_t j = 0; j < d->n; j++, at++) {
            float hz = 440.0f * fm_exp2f((float)(d->lo + j * d->step - 69) / 12.0f), sum = 0.0f, g;
            /* (the top one is for a step and a half more) */
            float most = j < d->n - 1 ? 7500.0f : fm_minf(7500.0f, 11000.0f * fm_exp2f(-0.125f * (float)d->step));
            memset(x, 0, 256u * sizeof *x);
            for (int32_t k = d->first; k <= d->last && (float)k * hz < most; k++) {
                float f = (float)k * hz, r = f / (float)d->top;
                float a = fm_powf((float)k, -0.01f * (float)d->fall) / (1.0f + r * r);
                float turn = (float)(k * k * 37 % 256) / 256.0f;       /* scattered: no sharp peak */
                a *= 1.0f + (float)d->g1 * sd_bump(f, d->f1, d->w1) + (float)d->g2 * sd_bump(f, d->f2, d->w2);
                if (!(k & 1))
                    a *= 0.01f * (float)d->even;
                sum += a * a;
                for (i = 0; i < 256u; i++)
                    x[i] += a * fm_sin_turns((float)((uint32_t)k * i & 255u) / 256.0f + turn);
            }
            g = WAVE_RMS * fm_rsqrtf(sum * 0.5f);
            for (i = 0; i < 256u; i++)
                sd_wave[at][i] = (int16_t)fm_clampf(x[i] * g, -32767.0f, 32767.0f);
            sd_wave[at][256] = sd_wave[at][0];
        }
    }
}
static const int16_t *sd_wave_for(uint32_t w, float note)
{
    const wave_t *d = &WAVE[w];
    int32_t j = (int32_t)((note - (float)d->lo) / (float)d->step + 0.5f);
    if (j > d->n)                        /* far over the top one: it would fold back */
        return sd_wave[0];
    return sd_wave[sd_wave_at[w] + (j < 0 ? 0 : j < d->n ? j : d->n - 1)];
}
/* for what moves slowly. (Between two points too: a delay that goes in steps buzzes) */
static inline float sd_slow_sine(float turns)
{
    uint32_t i = (uint32_t)(turns *= 256.0f);
    const int16_t *a = sd_wave[0] + (i & 255u);
    return ((float)a[0] + (float)(a[1] - a[0]) * (turns - (float)i)) * 9.428e-5f;
}
#define SD_STEP0 1592507.44f             /* what MIDI note 0 moves a phase a frame: 2^32 a turn */

/* ------------------------------------------------------- the environments --- */
/* How a note sounds: two waves, w1 its body and w2 what shines on top, and how they move. Times are in ms ("dies away"
 * is 40 dB down), pitches in cents, shares in % */
typedef struct {
    uint8_t w1, w2;
    int16_t up2;                         /* the second one's pitch over the first's (0: they run together) */
    int16_t bend;                        /* the first bends itself, 1/1000 turn at vel 1: a soft bark */
    int16_t scoop;                       /* it starts this far off its pitch */
    int16_t soft, hard;                  /* the attack at vel 0 and at vel 1 */
    int16_t fall, stay, ring;            /* then to `stay` within `fall`; that dies away in `ring` (0: it holds) */
    int16_t off;                         /* let go, it dies away in this */
    int16_t shine, hit;                  /* the second wave at vel 0, and what vel 1 adds (it grows with its square) */
    int16_t shine_fall, shine_stay;      /* it goes from 100 to this, so fast */
    int16_t wander, vib;                 /* each wave strays on its own, 1/10 cent; a slow vibrato, cents */
    int16_t knock, dull;                 /* the noise of the start, its low-pass in Hz */
    int16_t level;
} inst_t;
enum { I_BASS, I_PAD, I_LOOPS, I_KEYS, I_KEPT, NINST };
static const inst_t INST[ENVS][NINST] = {
    /*           up2 bend scoop soft hard  fall stay ring   off  shine hit fall stay  wan vib  kno dull  level */
    {{W_DEEP, W_LOWS,   0,   0,   0,   30,  14, 2000,  80,    0,  200,  16,  30,  900,  70,  10,  0,   0,  300,  1100},
     {W_BOW,  W_HORN,   5,   0,   0, 2800,1800, 1000, 100,    0, 4000,  50,  45, 4000, 100,  30,  0,   0,  300,   245},
     {W_FELT, W_WIRE,   4,   0,   0,    8,   3,  500,  45, 3000,  900,  22, 140,  900,  16,   0,  0,  50,  700,  2650},
     {W_FELT, W_HORN,   0,   0, -30,   60,   4,  500, 110,    0,  400,   9, 110,  350, 145,  15,  6,  14, 1200,   430},
     {W_FELT, W_BOW,    0,   0, -15,  120,  40,  600, 110,    0,  900,   3,  90,  500, 100,  20,  5,   0,  300,   470}},
    {{W_DEEP, W_LOWS,   0,  14,   0,   14,   8,  300,  65, 2200,  160,  18, 100,  300,  14,   0,  0,  40,  400,  2650},
     {W_PIPE, W_SINE, 1204,  0,   0, 1600,1200, 1000, 100,    0, 3000,  25,  20, 4000, 100,  25,  0,   0,  300,   268},
     {W_SINE, W_SINE, 2400, 60,   0,    5,   3,  500,  60, 2600, 1200,  16, 110,  180,   6,   0,  0,  35,  900,  1620},
     {W_SINE, W_SINE, 2400, 80,   0,    5,   3,  600,  65, 3200, 1000,   6,  80,  140,   3,   0,  0,  30,  500,  1954},
     {W_SINE, W_SINE, 2400, 50,   0,   40,  18,  600,  65, 3200, 1500,   0,  40,  100,   0,   0,  0,   0,  500,  1466}},
    {{W_DEEP, W_LOWS,   0,  20,   0,   20,  12,  600,  75,    0,  150,  16,  40,  500,  50,  10,  0,   0,  300,  1450},
     {W_OH,   W_AH,     6,   0,   0, 3000,2200, 1000, 100,    0, 5000,  35,  30, 5000, 100,  32,  6,   0,  300,   262},
     {W_SINE, W_SINE, 3180,460,   0,    5,   3,  500,  50, 3000,  800,  14, 100,  240,   5,   0,  0,  14,  800,  4000},
     {W_SINE, W_SINE, 3180,300,   0,    5,   3,  500,  50, 3400,  500,   3,  50,  110,   0,   0,  0,  10,  400,  2362},
     {W_SINE, W_SINE, 3180,240,   0,   50,  18,  500,  50, 3400,  900,   0,  25,   90,   0,   0,  0,   0,  400,  1737}},
};
#define SWELLS(s, vel) ((s) == &INST[2][I_LOOPS] && (vel) < 0.35f)      /* environment 3's soft loops go backwards */

/* the far voice: a source, the same again a little beside it, and breath, through a mouth */
typedef struct {
    uint8_t wave;
    float size;                          /* the mouth's resonances x this */
    float from, to;                      /* the vowels it moves between: 0 "oo", 1 "oh", 2 "ah" */
    float two, breath, body;             /* the second one's share; the breath's; what comes past the mouth */
    float soft, slide, vib;              /* the attack, a glide, s; the vibrato, cents */
    float level, usual;                  /* (usual: the power that mostly comes out of its mouth) */
} throat_t;
static const throat_t THROAT[ENVS] = {
    {W_THROAT, 1.0f, 0.3f, 1.7f, 0.5f, 0.12f, 0.05f, 0.28f, 0.12f, 24.0f, 0.222f, 0.08f},
    {W_THROAT, 1.5f, 0.2f, 1.0f, 0.3f, 0.06f, 0.50f, 0.22f, 0.15f, 30.0f, 0.100f, 0.35f},
    {W_REED, 1.1f, 0.3f, 1.4f, 0.0f, 0.35f, 0.30f, 0.20f, 0.09f, 12.0f, 0.198f, 0.11f},
};
/* a mouth at "oo", "oh" and "ah": three resonances, Hz, and how strong the second and third are */
static const float VOWEL[3][5] = {
    {330, 780, 2350, 0.50f, 0.35f}, {470, 860, 2500, 0.85f, 0.60f}, {700, 1140, 2700, 1.00f, 0.80f},
};

/* where everything stands. All floats: it melts into the next environment's */
enum { BUS_BEAT = NPARTS, NBUS };
typedef struct {
    struct { float near, far, echo; } to[NBUS];       /* how many dB its direct sound is over what the room gives back,
                                          * with SPACE at 0 and at 1 (it stays as loud); its share of the echo */
    float pad_top, pad_slow, pad_fast;   /* the pad's low-pass, Hz; how far its ensemble strays, ms, slow and fast */
    float trem, trem_hz, sway, sway_hz;  /* the loops get louder and softer; the keys go from side to side */
} place_t;
static const place_t PLACE[ENVS] = {
    /* bass          pad           loops             voice             keys             kept              the beat */
    {{{120, 120, 0}, {14, -10, 0}, {14, -12, 0.28f}, {3, -20, 0.35f}, {14, -7, 0.17f}, {5, -18, 0.4f}, {22, -4, 0.05f}},
     5200.0f, 2.2f, 0.12f, 0, 4.0f, 0, 1.0f},
    {{{120, 120, 0}, {14, -10, 0}, {15, -11, 0.3f}, {3, -20, 0.35f}, {15, -6, 0.2f}, {5, -18, 0.4f}, {22, -4, 0.05f}},
     5200.0f, 1.6f, 0.2f, 0.14f, 4.6f, 0, 1.0f},
    {{{120, 120, 0}, {14, -13, 0}, {13, -14, 0.4f}, {2, -22, 0.4f}, {14, -8, 0.27f}, {4, -20, 0.45f}, {22, -4, 0.12f}},
     4200.0f, 2.6f, 0.1f, 0, 4.0f, 0.35f, 0.9f},
};

/* ------------------------------------------------------------ what is set --- */
enum { C_TONE, C_SPACE, C_WEAR, C_KEYS, C_LEVEL, NC = C_LEVEL + NLAYERS };
static struct {
    float dt;                            /* this block's length, seconds */
    uint32_t env;                        /* the environment new notes are played in */
    float since;                         /* seconds since it changed */
    float now[NC], goal[NC];             /* the controls as they are heard, and as they were last set */
    uint8_t melt[NC];                    /* 1: on its way to the new environment's, slowly */
    float run[NLAYERS], tide[NLAYERS], tide_tone, near;
    float gain[NBUS][4];                 /* each part's way to the mix, left and right, to the room, to the echo */
    float duck, duck_to;                 /* the kick makes the pad and the room step back */
    float aside;                         /* 0..1: the pad makes room for the player's own notes */
    float trem, sway;                    /* where the loops' tremolo and the keys' sway are, turns */
    place_t at;
} sd;

static inline float sd_k(float s) { return sd.dt / (s + sd.dt); }     /* the share of the way in this block */

/* a level's law: 0 silence, 0.7 as the environment has it, 1 6 dB more */
static float sd_level(float x) { return x * 1.428571f * fm_exp2f(1.618f * x - 1.1326f); }

static void sd_controls(void)
{
    /* how fast the layers come in and go out: the dust at once, the pad slowly */
    static const float IN[NLAYERS] = {0.3f, 0.3f, 0.45f, 0.3f, 0.3f, 0.06f};
    float to[NC], *a = (float *)&sd.at;
    const float *b = (const float *)&PLACE[snd.env % ENVS];
    uint32_t i, env = snd.env % ENVS;
    sd.since += sd.dt;
    if (env != sd.env) {
        sd.env = env;
        sd.since = 0.0f;
        memset(sd.melt, 1, sizeof sd.melt);
    }
    to[C_TONE] = snd.tone, to[C_SPACE] = snd.space, to[C_WEAR] = snd.wear, to[C_KEYS] = snd.keys;
    for (i = 0; i < NLAYERS; i++)
        to[C_LEVEL + i] = snd.level[i];
    for (i = 0; i < NC; i++) {
        float s = i < C_KEYS ? 0.04f : to[i] > sd.now[i] ? 0.15f : 0.22f;
        if (to[i] != sd.goal[i] && sd.since > 0.1f)      /* (the environment's own come within a moment of it) */
            sd.melt[i] = 0;              /* the player's hand: at once */
        sd.goal[i] = to[i];
        sd.now[i] = sd_go(sd.now[i], to[i], sd_k(sd.melt[i] ? 0.8f : s));
    }
    for (i = 0; i < NLAYERS; i++) {
        sd.run[i] = sd_go(sd.run[i], snd.run, sd_k(snd.run > sd.run[i] ? IN[i] : 0.55f));
        sd.tide[i] = sd_go(sd.tide[i], snd.tide[i], sd_k(0.5f));
    }
    sd.tide_tone = sd_go(sd.tide_tone, snd.tide_tone, sd_k(0.5f));
    sd.near = sd_go(sd.near, snd.near, sd_k(0.5f));
    for (i = 0; i < sizeof(place_t) / sizeof(float); i++)
        a[i] = sd_go(a[i], b[i], sd_k(0.8f));
}

/* ------------------------------------------------------------------ notes --- */
typedef struct {
    const inst_t *s;                     /* how it sounds; 0: free */
    const int16_t *t1, *t2;              /* its two waves, */
    uint32_t p1, p2, d1, d2;             /* where they are, how far they go a frame */
    float step, up2;                     /* the first one's step before it strays; the second's pitch to it */
    float semi, to, slide;               /* the pitch, where it slides to, its share of that a tick */
    float g1, g2, to1, to2, bend;        /* how loud the waves are; at this tick's end; how far the first is bent */
    float level, vel, vel_to, shine, hit, bark, knock, lp;      /* (INST's words, for this note) */
    float a, da, e, stay, k_fall, k_ring, sh, k_shine, rel, k_off;     /* the envelopes */
    float w1, w2, age, press;            /* where the straying is (turns); seconds; the key's pressure */
    float pan;                           /* left -1 .. 1 right */
    int32_t left;                        /* ticks until it is let go; 0: held */
    uint16_t wait, again;                /* frames to its next tick; ticks a new push still lasts */
    uint8_t note, held, back, cut, mine; /* back: played backwards; cut: it had to go; mine: the player's own */
} note_t;

/* the notes of each part: from .. end; `most` may sound; one more, and the one that matters least goes in `cut` s */
enum { V_PAD = 3, V_LOOPS = V_PAD + 14, V_KEYS = V_LOOPS + 12, V_KEPT = V_KEYS + 10, NNOTES = V_KEPT + 8 };
static const struct { uint8_t from, end, most, inst; float cut; } POOL[NPARTS] = {
    [P_BASS] = {0, V_PAD, 2, I_BASS, 0.02f},
    [P_PAD] = {V_PAD, V_LOOPS, 10, I_PAD, 0.4f},     /* (a chord of five, and the one before it) */
    [P_LOOPS] = {V_LOOPS, V_KEYS, 10, I_LOOPS, 0.012f},
    [P_KEYS] = {V_KEYS, V_KEPT, 8, I_KEYS, 0.02f},
    [P_KEPT] = {V_KEPT, NNOTES, 6, I_KEPT, 0.03f},
};
static note_t sd_note[NNOTES] PLAT_POOL;
static volatile uint8_t sd_press[129];   /* how hard each note is pressed; the last: all of them, a wheel */
static volatile uint32_t sd_rest, sd_panic;      /* asked for, from either side */
static uint32_t sd_rest_done, sd_panic_done;
static void sd_clear(void);
#define SEMI 0.0577623f                  /* a semitone (less, when it is a small part of one) as a share of the pitch */

/* every 16 frames of its own: where its loudness, its shine and its pitch go next */
static void note_tick(note_t *v)
{
    const inst_t *s = v->s;
    float lv, sh, c = 0.0f, own = 0.0f, d;
    v->g1 = v->to1;
    v->g2 = v->to2;
    if (v->left && !--v->left)
        v->held = 0;
    v->a = fm_minf(v->a + v->da, 1.0f);
    if (v->again) {                      /* a string pushed again while it sounds */
        v->again--;
        v->e += (1.0f - v->e) * 0.12f;
        v->sh += (0.7f - v->sh) * 0.12f;
    } else {
        v->e += (v->stay - v->e) * v->k_fall;
        v->sh += (0.01f * (float)s->shine_stay - v->sh) * v->k_shine;
    }
    v->stay *= v->k_ring;
    v->vel += (v->vel_to - v->vel) * 0.03f;
    if (v->mine)
        v->press = sd_go(v->press, (float)sd_press[v->note] * (1.0f / 127.0f), 0.01f);
    if (!v->held)
        v->rel *= v->k_off;
    else if (v->rel < 1.0f)              /* it was let go, and is wanted again */
        v->rel += (1.0f - v->rel) * fm_minf(4.0f * v->da, 1.0f);
    if (v->back) {                       /* backwards: it swells, then it stops */
        lv = v->a * v->a * v->a;
        sh = v->a;
        if (v->a >= 1.0f)
            v->held = 0;
    } else {
        lv = v->a * v->a * (3.0f - 2.0f * v->a) * v->e;
        sh = v->sh;
    }
    v->bend = fm_minf(lv * v->vel * v->vel * (1.0f + v->press) * v->bark, 0.21f);      /* (more would drown the note) */
    lv *= v->rel * v->vel * v->level;
    if (lv < 1e-4f && (!v->held || v->a >= 1.0f)) {      /* gone */
        if (v->g1 == 0.0f && v->g2 == 0.0f) {
            v->s = 0;
            return;
        }
        lv = 0.0f;
    }
    v->age += 1.0f / TICKS;
    if (s->wander) {                     /* 0.1 to 0.2 turns a second; body and shine take turns a little too */
        v->w1 += 0.00007f + 0.00001f * (float)(v->note & 7);
        v->w2 += 0.00016f - 0.00001f * (float)(v->note & 7);
        d = sd_slow_sine(v->w1);
        sh *= 1.0f + 0.25f * d;
        c = 0.001f * (float)s->wander * d;
        if (s->up2)
            own = 0.001f * (float)s->wander * sd_slow_sine(v->w2) - c;
    }
    if (s->vib || v->press > 0.001f)
        c += (0.01f * (float)s->vib * fm_clampf(v->age * 1.5f - 0.5f, 0.0f, 1.0f) + 0.24f * v->press) *
             sd_slow_sine(v->w2 * 3.0f + v->age * 5.1f);
    if (v->semi != v->to) {
        v->semi += (v->to - v->semi) * v->slide;
        if (fm_fabsf(v->to - v->semi) < 0.002f)
            v->semi = v->to;
        v->step = SD_STEP0 * fm_exp2f(v->semi * (1.0f / 12.0f));
    }
    d = v->step * (1.0f + SEMI * c);
    v->d1 = (uint32_t)d;
    d *= v->up2 * (1.0f + SEMI * own);
    sh *= (v->shine + v->hit * v->vel * v->vel) * (1.0f + v->press);
    if (d > 1.4e9f || sh < 0.002f)       /* (over 7 kHz, or not to be heard) */
        d = sh = 0.0f;
    v->d2 = (uint32_t)d;
    v->to1 = lv * (1.0f / (WAVE_RMS * 16384.0f));        /* (the waves are read 2^14 times too big) */
    v->to2 = v->to1 * sh;
    v->knock *= v->knock > 1e-5f ? 0.93f : 0.0f;
}

/* m frames of it added to l and r; made four times over: the first wave bent or not, with the second one or without */
static inline __attribute__((always_inline))
void note_add(note_t *v, float *l, float *r, uint32_t m, float g1, float g2, const int bent, const int two)
{
    const int16_t *t1 = v->t1, *t2 = v->t2;
    const float s1 = (v->to1 - v->g1) * (1.0f / (float)TICK), s2 = (v->to2 - v->g2) * (1.0f / (float)TICK);
    const float gl = 1.0f - v->pan, gr = 1.0f + v->pan;
    const uint32_t d1 = v->d1, d2 = v->d2;
    const uint32_t bend = (uint32_t)(v->bend * (4294967296.0f / (1.4142f * WAVE_RMS * 64.0f)));   /* (a turn is 2^32) */
    uint32_t p1 = v->p1, p2 = v->p2;
    for (uint32_t i = 0; i < m; i++) {
        uint32_t q = p1;
        const int16_t *a = t1 + (q >> 24);
        float y;
        if (bent) {
            q += (uint32_t)((a[0] * 16384 + (a[1] - a[0]) * (int32_t)(q >> 10 & 0x3FFFu)) >> 8) * bend;
            a = t1 + (q >> 24);
        }
        y = (float)(a[0] * 16384 + (a[1] - a[0]) * (int32_t)(q >> 10 & 0x3FFFu)) * g1;
        p1 += d1, g1 += s1;
        if (two) {
            a = t2 + (p2 >> 24);
            y += (float)(a[0] * 16384 + (a[1] - a[0]) * (int32_t)(p2 >> 10 & 0x3FFFu)) * g2;
            p2 += d2, g2 += s2;
        }
        l[i] += y * gl;
        r[i] += y * gr;
    }
    v->p1 = p1, v->p2 = p2;
}
static void note_run(note_t *v, float *l, float *r, uint32_t n)      /* n frames of a note */
{
    while (n) {
        uint32_t i, m;
        float g1, g2, at;
        if (!v->wait) {
            note_tick(v);
            if (!v->s)
                return;
            v->wait = TICK;
        }
        m = v->wait < n ? v->wait : n;
        at = 1.0f - (float)v->wait * (1.0f / (float)TICK);
        g1 = v->g1 + (v->to1 - v->g1) * at, g2 = v->g2 + (v->to2 - v->g2) * at;
        i = (v->bend > 0.0f) + 2u * (v->g2 != 0.0f || v->to2 != 0.0f);
        if (i == 0u)
            note_add(v, l, r, m, g1, g2, 0, 0);
        else if (i == 1u)
            note_add(v, l, r, m, g1, g2, 1, 0);
        else if (i == 2u)
            note_add(v, l, r, m, g1, g2, 0, 1);
        else
            note_add(v, l, r, m, g1, g2, 1, 1);
        if (v->knock > 0.0f) {
            float dull = (2.0f * FM_PI / HS) * (float)v->s->dull;
            for (i = 0; i < m; i++) {
                v->lp += (sd_noise() - v->lp) * dull;
                l[i] += v->lp * v->knock;
                r[i] += v->lp * v->knock;
            }
        }
        v->wait -= m;
        n -= m;
        l += m;
        r += m;
    }
}

static int32_t sd_ticks(float len) { return len > 0.0f ? (int32_t)(len * TICKS) + 1 : 0; }      /* (0: held) */

static void note_let_go(note_t *v, float s)      /* it dies away: in its own time (s 0), or in s seconds */
{
    if (!v->s)
        return;
    v->held = 0;
    v->left = 0;
    v->k_off = sd_fade(s > 0.0f ? s : 0.001f * (float)v->s->off);
}

static void note_start(uint32_t part, int32_t note, float vel, float len)
{
    const inst_t *s = &INST[sd.env][POOL[part].inst];
    const uint8_t name = (uint8_t)note;  /* (what snd_off will call it) */
    note_t *v = 0, *b = 0, *out = 0, was;      /* a free one; the one that matters least; the one nearest its end */
    float ring, soft, least = 1e9f;
    uint32_t i, busy = 0;
    while (note > 103)                   /* over any instrument: octaves lower */
        note -= 12;
    while (note < 21)
        note += 12;
    for (i = POOL[part].from; i < POOL[part].end; i++) {
        note_t *q = &sd_note[i];
        float worth;
        if (!q->s) {                     /* free */
            v = q;
            continue;
        }
        if (part == P_BASS && q->held && q->s == s) {      /* one string: it slides there */
            q->to = (float)note;
            q->slide = sd_ease(0.025f);
            q->note = name;
            q->vel_to = 0.04f + 0.96f * vel;
            q->again = 16;
            q->left = sd_ticks(len);
            return;
        }
        if (part == P_PAD && q->note == name && q->s == s && !q->cut) {      /* it is there still: it comes back up */
            q->held = 1;
            q->left = sd_ticks(len);
            return;
        }
        if (q->cut) {
            if (!out || q->rel < out->rel)
                out = q;
            continue;
        }
        if (part == P_BASS || (part != P_PAD && q->note == name && !q->back))
            note_let_go(q, 0.15f);       /* (a pad of another environment rings out: this one comes slowly) */
        busy++;
        worth = q->e * q->rel * q->vel * q->level * (q->held ? 4.0f : 1.0f);
        if (worth < least)
            least = worth, b = q;
    }
    if (busy >= POOL[part].most) {
        note_let_go(b, POOL[part].cut);
        b->cut = 1;
    }
    if (!v)                              /* (`most` leaves room for some on their way out) */
        v = out ? out : b;
    was = *v;
    memset(v, 0, sizeof *v);
    if (was.s)                           /* (its wave goes on from where that one is) */
        v->to1 = was.to1, v->to2 = was.to2, v->p1 = was.p1, v->p2 = was.p2;
    else if (part == P_PAD)
        v->p1 = sd_dice, v->p2 = sd_dice * 77u;
    else                                 /* what is struck starts from rest: where a sine goes up through 0 */
        v->p1 = v->p2 = 0xDB000000u;
    v->s = s;
    v->note = name;
    v->mine = part == P_KEYS;
    v->held = 1;
    v->left = sd_ticks(len);
    /* (the pad and the loops play evenly: nothing in them is to stand out) */
    v->vel = v->vel_to = part == P_PAD ? 0.6f + 0.4f * vel : part == P_LOOPS ? 0.22f + 0.68f * vel : 0.04f + 0.96f * vel;
    v->level = 1e-4f * (float)s->level * fm_exp2f((60.0f - (float)note) / 80.0f);      /* (high ones seem louder) */
    v->to = (float)note + (part == P_PAD ? 0.0f : sd_among(-0.015f, 0.015f));
    if (s->up2 < 50)
        v->to -= 0.005f * (float)s->up2;      /* (the pair of them round the note) */
    v->semi = v->to + 0.01f * (float)s->scoop;
    v->slide = sd_ease(0.025f);
    v->step = SD_STEP0 * fm_exp2f(v->semi * (1.0f / 12.0f));
    v->up2 = fm_exp2f((float)s->up2 * (1.0f / 1200.0f));
    v->t1 = sd_wave_for(s->w1, v->to);
    v->t2 = sd_wave_for(s->w2, v->to);
    v->w1 = sd_among(0.0f, 1.0f);
    v->w2 = sd_among(0.0f, 1.0f);
    soft = 0.001f * (float)s->soft * fm_exp2f(vel * fm_log2f((float)s->hard / (float)s->soft));
    ring = 0.001f * fm_exp2f((60.0f - (float)note) / 24.0f);      /* the high ones die sooner */
    v->e = v->sh = v->rel = 1.0f;
    v->stay = 0.01f * (float)s->stay;
    v->k_fall = 1.0f - sd_fade((float)s->fall * ring);
    v->k_ring = s->ring ? sd_fade((float)s->ring * ring) : 1.0f;
    v->k_shine = 1.0f - sd_fade((float)s->shine_fall * ring);
    v->k_off = sd_fade(0.001f * (float)s->off);
    v->shine = 0.01f * (float)s->shine;
    v->hit = 0.01f * (float)s->hit;
    v->bark = 0.001f * (float)s->bend * fm_minf(fm_exp2f((60.0f - (float)note) / 16.0f), 1.0f);     /* (the low ones) */
    v->knock = 0.02f * (float)s->knock * v->vel * v->vel * v->level;
    if (part == P_LOOPS || part >= P_KEYS)
        v->pan = fm_clampf(((float)note - 63.0f) / 24.0f, -1.0f, 1.0f) * 0.35f;
    if (SWELLS(s, vel)) {
        v->back = 1;
        v->left = 0;
        v->level *= 0.45f;               /* (it is loudest at its end: what is struck has died away by then) */
        v->knock = 0.0f;
        v->k_off = sd_fade(0.08f);
        soft = 0.8f * (len > 0.0f ? len : 1.5f);
    }
    v->da = 1.0f / fm_maxf(soft * TICKS, 1.0f);
}

/* ---------------------------------------------------------- the far voice --- */
typedef struct {
    const throat_t *s;                   /* 0: silent */
    const int16_t *t;
    uint32_t p, q, d, dq, wait;          /* the source and the one beside it */
    float semi, to, slide, vel, vel_to, a, da, rel, age, turn, stray, stray_to;
    float vowel, vowel_to, g, to_g, power;      /* (what has come out of the mouth lately) */
    float c[3][4], z[3][2];              /* the resonances: numbers, and what they hold */
    int32_t left, low;                   /* ticks until it is let go; the note its breath began on */
    uint8_t note, held;
} voice_t;
static voice_t sd_voice[2] PLAT_POOL;    /* one sings; the other one's last note rings out */

static void voice_tick(voice_t *v)
{
    const throat_t *s = v->s;
    float x, lv;
    uint32_t i, j;
    v->g = v->to_g;
    if (v->left && !--v->left)
        v->held = 0;
    v->a = fm_minf(v->a + v->da, 1.0f);
    if (!v->held)
        v->rel *= sd_fade(0.6f);
    v->vel += (v->vel_to - v->vel) * 0.01f;
    lv = v->a * v->a * (3.0f - 2.0f * v->a) * v->rel * v->vel * s->level * (0.8f + 0.2f * fm_minf(v->age, 1.0f));
    /* some notes ring in the mouth far more than others: as a singer does, it takes most of that back */
    lv *= fm_exp2f(-0.35f * fm_log2f(fm_clampf(v->power / s->usual, 0.1f, 20.0f)));
    if (!v->held && lv < 3e-5f) {
        if (v->g == 0.0f) {
            v->s = 0;
            return;
        }
        lv = 0.0f;
    }
    v->to_g = lv;
    v->age += 1.0f / TICKS;
    v->semi += (v->to - v->semi) * v->slide;
    v->turn += (5.0f + 0.4f * v->stray) / TICKS;
    if (v->turn >= 1.0f) {               /* each turn of the vibrato a little different */
        v->turn -= 1.0f;
        v->stray_to = sd_noise();
    }
    v->stray += (v->stray_to - v->stray) * 0.004f;
    x = s->vib * fm_clampf(v->age - 0.6f, 0.0f, 1.0f);
    lv = SD_STEP0 * fm_exp2f(v->semi * (1.0f / 12.0f));
    v->d = (uint32_t)(lv * (1.0f + 0.01f * SEMI * (x * sd_slow_sine(v->turn) + 7.0f * v->stray)));
    x = v->turn + 0.37f + 0.2f * v->stray;
    x = 0.6f * s->vib * sd_slow_sine(x - fm_floorf(x)) - 9.0f * v->stray + 5.0f;
    v->dq = (uint32_t)(lv * (1.0f + 0.01f * SEMI * x));
    v->vowel += (v->vowel_to - v->vowel) * 0.0015f;
    j = v->vowel >= 1.0f;
    x = v->vowel - (float)j;
    for (i = 0; i < 3u; i++) {           /* a resonance: f Hz, w wide, 1 at its top */
        static const float WIDE[3] = {80.0f, 100.0f, 180.0f}, SIGN[3] = {1.0f, -1.0f, 1.0f};
        float f = (VOWEL[j][i] + (VOWEL[j + 1u][i] - VOWEL[j][i]) * x) * s->size;
        float g = fm_tanf(FM_PI / HS * f), k = WIDE[i] * s->size / f, a = 1.0f / (1.0f + g * (g + k));
        v->c[i][0] = a, v->c[i][1] = g * a, v->c[i][2] = g * g * a;
        v->c[i][3] = SIGN[i] * k * (i ? VOWEL[j][2u + i] + (VOWEL[j + 1u][2u + i] - VOWEL[j][2u + i]) * x : 1.0f);
    }
}

static void voice_run(voice_t *v, float *o, uint32_t n)
{
    while (n) {
        uint32_t i, j, m;
        float y[TICK], out[TICK] = {0}, g, dg, x, breath = v->s->breath, body = v->s->body, two = v->s->two * 6e-9f;
        if (!v->wait) {
            voice_tick(v);
            if (!v->s)
                return;
            v->wait = TICK;
        }
        m = v->wait < n ? v->wait : n;
        dg = (v->to_g - v->g) * (1.0f / (float)TICK);
        g = v->g + dg * (float)(TICK - v->wait);
        for (i = 0; i < m; i++) {
            const int16_t *t = v->t + (v->p >> 24);
            x = (float)(t[0] * 16384 + (t[1] - t[0]) * (int32_t)(v->p >> 10 & 0x3FFFu)) * 6e-9f;
            t = v->t + (v->q >> 24);
            x += (float)(t[0] * 16384 + (t[1] - t[0]) * (int32_t)(v->q >> 10 & 0x3FFFu)) * two;
            y[i] = x + sd_noise() * breath * (0.4f + x);
            v->p += v->d;
            v->q += v->dq;
        }
        for (j = 0; j < 3u; j++) {
            float a = v->c[j][0], b = v->c[j][1], c = v->c[j][2], k = v->c[j][3];
            float z0 = v->z[j][0], z1 = v->z[j][1];
            for (i = 0; i < m; i++) {
                float e = y[i] - z1, bp = a * z0 + b * e, lo = z1 + b * z0 + c * e;
                z0 = 2.0f * bp - z0;
                z1 = 2.0f * lo - z1;
                out[i] += k * bp + (j ? 0.0f : body * y[i]);
            }
            v->z[j][0] = fm_flush(z0), v->z[j][1] = fm_flush(z1);
        }
        for (i = 0, x = 0.0f; i < m; i++) {
            x += out[i] * out[i];
            o[i] += out[i] * g;
            g += dg;
        }
        v->power += (x - v->power * (float)m) * 2.27e-4f;    /* (0.2 s) */
        v->wait -= m;
        n -= m;
        o += m;
    }
}

static void voice_start(int32_t note, float vel, float len)
{
    const throat_t *s = &THROAT[sd.env];
    voice_t *v = sd_voice, was;
    if (v[1].s && v[1].held)
        v++;
    if (v->s != s || !v->held || note > v->low + 9) {     /* a new breath (or it climbs too far), in the quieter one */
        v->held = 0;
        v = sd_voice + (sd_voice[1].to_g < sd_voice[0].to_g);
        if (!sd_voice[0].s)
            v = sd_voice;
        was = *v;
        memset(v, 0, sizeof *v);
        v->to_g = was.to_g, v->p = was.p;
        memcpy(v->z, was.z, sizeof v->z);
        v->s = s;
        v->low = note;
        v->semi = (float)note - 0.6f;
        v->vel = v->vel_to = vel;
        v->rel = 1.0f;
        v->vowel = s->from;
        v->power = s->usual;
        v->da = 1.0f / (s->soft * TICKS);
        v->t = sd_wave_for(s->wave, (float)note);
    }
    v->to = (float)note;
    v->note = (uint8_t)note;
    v->slide = sd_ease(s->slide * 0.33f);
    v->vel_to = 0.5f * (v->vel_to + vel);
    v->vowel_to = sd_among(s->from, s->to);
    v->held = 1;
    v->left = sd_ticks(len);
}

/* ----------------------------------------------------------------- events --- */
/* what the music asks for in the block about to be made, in the order it is to happen */
typedef struct { uint16_t at; uint8_t part, note, on; float vel, len; } event_t;
#define EVENTS 64u
static event_t sd_ev[EVENTS] PLAT_POOL;
static uint32_t sd_evs;

static void event_now(const event_t *e)
{
    if (e->on) {
        if (e->part == P_VOICE)
            voice_start(e->note, e->vel, e->len);
        else
            note_start(e->part, e->note, e->vel, e->len);
        return;
    }
    if (e->part == P_VOICE) {
        for (uint32_t i = 0; i < 2u; i++)
            if (sd_voice[i].note == e->note)
                sd_voice[i].held = 0, sd_voice[i].left = 0;
        return;
    }
    for (uint32_t i = POOL[e->part].from; i < POOL[e->part].end; i++)
        if (sd_note[i].s && sd_note[i].held && sd_note[i].note == e->note)
            note_let_go(&sd_note[i], 0.0f);
    if (e->part == P_KEYS)
        sd_press[e->note] = sd_press[128];       /* (the next time it is not pressed yet) */
}
static void event_put(uint32_t at, uint32_t part, int32_t note, uint32_t on, float vel, float len)
{
    event_t e = {(uint16_t)(at / 2u), (uint8_t)part, (uint8_t)(note & 127), (uint8_t)on, vel, len};
    uint32_t i = sd_evs;
    if (part >= NPARTS)
        return;
    if (i == EVENTS) {                   /* no room (it takes 64 in one block): what waits happens now, in its order. */
        for (i = 0; i < EVENTS; i++)     /* (A note let go before it is there would never end) */
            event_now(&sd_ev[i]);
        i = sd_evs = 0;
    }
    for (; i && sd_ev[i - 1u].at > e.at; i--)
        sd_ev[i] = sd_ev[i - 1u];
    sd_ev[i] = e;
    sd_evs++;
}
static void snd_on(uint32_t at, uint32_t part, int32_t note, float vel, float len)
{
    event_put(at, part, note, 1, fm_clampf(vel, 0.0f, 1.0f), len);
}
static void snd_off(uint32_t at, uint32_t part, int32_t note) { event_put(at, part, note, 0, 0.0f, 0.0f); }
static void snd_drum(uint32_t at, uint32_t drum, float vel)
{
    if (drum == D_KICK)
        sd.duck_to = 0.33f * vel;
    beat_hit(at / 2u, drum, vel);
}
static void snd_press(int32_t note, float p)
{
    uint32_t i = note < 0 ? 0u : (uint32_t)note & 127u, end = note < 0 ? 129u : i + 1u;
    for (; i < end; i++)
        sd_press[i] = (uint8_t)(fm_clampf(p, 0.0f, 1.0f) * 127.0f);
}
static void snd_rest(void) { sd_rest++; }
static void snd_panic(void) { sd_panic++; }

/* the notes of a part from frame a to frame b, into l and r (the voice: into l) */
static uint32_t part_run(uint32_t part, float *l, float *r, uint32_t a, uint32_t b)
{
    uint32_t i, any = 0;
    if (a == b)
        return 0;
    if (part == P_VOICE) {
        for (i = 0; i < 2u; i++)
            if (sd_voice[i].s)
                voice_run(&sd_voice[i], l + a, b - a), any = 1;
        return any;
    }
    for (i = POOL[part].from; i < POOL[part].end; i++)
        if (sd_note[i].s)
            note_run(&sd_note[i], l + a, r + a, b - a), any = 1;
    return any;
}
/* a whole block of a part, its events at their own frames; 0: silent */
static uint32_t part_make(uint32_t part, float *l, float *r, uint32_t n)
{
    uint32_t i, t = 0, any = 0;
    memset(l, 0, n * sizeof *l);
    memset(r, 0, n * sizeof *r);
    for (i = 0; i < sd_evs; i++)
        if (sd_ev[i].part == part) {
            uint32_t at = sd_ev[i].at < n ? sd_ev[i].at : n - 1u;
            any |= part_run(part, l, r, t, at);
            event_now(&sd_ev[i]);
            t = at;
        }
    return any | part_run(part, l, r, t, n);
}

/* ------------------------------------------------------------- the space --- */
/* long delays: rings of int16 written a tick at a time, their first two ticks again after the end, so that a tick can
 * always be read in one go */
typedef struct { int16_t *b; uint32_t n, w; } ring_t;       /* n: a multiple of TICK */
#define RING(len) (((len) + TICK - 1u) / TICK * TICK)
#define RING_SCALE 32767.0f
static inline int16_t to16(float x) { return (int16_t)(int32_t)fm_clampf(x, -32767.0f, 32767.0f); }
static inline const int16_t *ring_at(const ring_t *q, uint32_t back)
{
    return q->b + q->w - back + (q->w < back ? q->n : 0u);
}
static void ring_next(ring_t *q)         /* a tick has been written at b + w */
{
    if (q->w < 2u * TICK)
        memcpy(q->b + q->n + q->w, q->b + q->w, TICK * sizeof *q->b);
    q->w = q->w + TICK < q->n ? q->w + TICK : 0u;
}

static float sd_mix[2][HN] PLAT_POOL, sd_room_in[HN] PLAT_POOL, sd_echo_in[HN] PLAT_POOL;

/* ---- the pad's ensemble: three heads on one short delay, each on its own way, slow and fast; then its low-pass */
static float sd_ens[512] PLAT_POOL;
static struct { uint32_t w; float at[3], slow, fast, breath, breath2, z[2]; } ens;

static void sd_ensemble(float *l, float *r, uint32_t n)
{
    uint32_t t, i, j;
    float f, g, a1, a2, a3;
    ens.breath += sd.dt * 0.05f;
    ens.breath2 += sd.dt * 0.031f;
    ens.breath -= fm_floorf(ens.breath);
    ens.breath2 -= fm_floorf(ens.breath2);
    f = sd.at.pad_top * fm_exp2f(0.3f * sd_slow_sine(ens.breath) + 0.2f * sd_slow_sine(ens.breath2));
    g = fm_tanf(FM_PI / HS * f);
    a1 = 1.0f / (1.0f + g * (g + 1.5f)), a2 = g * a1, a3 = g * a2;
    for (t = 0; t < n; t += TICK) {
        float x[3], d[3];
        ens.slow += 0.43f / TICKS;
        ens.fast += 5.7f / TICKS;
        ens.slow -= fm_floorf(ens.slow);
        ens.fast -= fm_floorf(ens.fast);
        for (j = 0; j < 3u; j++) {
            float to = (7.0f + 2.5f * (float)j + sd.at.pad_slow * sd_slow_sine(ens.slow + (float)j / 3.0f) +
                        sd.at.pad_fast * sd_slow_sine(ens.fast + (float)j / 3.0f)) * (HS / 1000.0f);
            x[j] = ens.at[j];
            d[j] = (to - x[j]) * (1.0f / (float)TICK);
            ens.at[j] = to;
        }
        for (i = t; i < t + TICK; i++) {
            float e = l[i] - ens.z[1], bp = a1 * ens.z[0] + a2 * e, lo = ens.z[1] + a2 * ens.z[0] + a3 * e, y[3];
            ens.z[0] = 2.0f * bp - ens.z[0];
            ens.z[1] = 2.0f * lo - ens.z[1];
            sd_ens[ens.w & 511u] = lo;
            for (j = 0; j < 3u; j++) {
                uint32_t k = (uint32_t)x[j];
                float q = x[j] - (float)k, u = sd_ens[(ens.w - k) & 511u];
                y[j] = u + (sd_ens[(ens.w - k - 1u) & 511u] - u) * q;
                x[j] += d[j];
            }
            ens.w++;
            l[i] = y[0] + 0.75f * y[1];
            r[i] = y[2] + 0.75f * y[1];
        }
    }
    ens.z[0] = fm_flush(ens.z[0]);
    ens.z[1] = fm_flush(ens.z[1]);
}

/* ---- the echo: one tape, two heads, each to its own side; the first one's sound goes round again, darker */
#define ECHO_LEN RING(16800u)
static int16_t sd_tape[ECHO_LEN + 2u * TICK] PLAT_POOL;
static struct { ring_t q; float at[2], part, len, wob, lp, lp2, hp; } echo;

static void sd_echo(const float *in, float *l, float *r, float *room, uint32_t n)
{
    float beat = snd.beat, to, fb = 0.30f + 0.32f * sd.now[C_SPACE];
    uint32_t t, i, j;
    /* three quarters of a beat, or half of one where that is too long. (But never to and fro: a clock from outside may
     * be at 60 beats a minute, and is never quite exact) */
    if (echo.part == 0.0f || fm_fabsf(beat - 1.0f) > 0.01f)
        echo.part = beat <= 1.0f ? 0.75f : 0.5f;
    to = fm_clampf(beat * echo.part, 0.1f, 0.75f) * HS;
    if (echo.len <= 0.0f)
        echo.len = to;
    for (t = 0; t < n; t += TICK) {
        float d[2], x[2];
        int16_t *w = echo.q.b + echo.q.w;
        const int16_t *p[2];
        echo.len += fm_clampf((to - echo.len) * 0.004f, -0.4f, 0.4f);    /* the tape's speed: half a semitone at most */
        echo.wob += 0.71f / TICKS;
        echo.wob -= fm_floorf(echo.wob);
        for (j = 0; j < 2u; j++) {
            float a = echo.len * (j ? 0.6667f : 1.0f) + 5.0f * sd_slow_sine(echo.wob);
            uint32_t k = (uint32_t)echo.at[j];
            if (echo.at[j] < 100.0f)
                k = (uint32_t)(echo.at[j] = a);
            p[j] = ring_at(&echo.q, k + 1u);
            x[j] = echo.at[j] - (float)k;
            d[j] = (a - echo.at[j]) * (1.0f / (float)TICK);
            echo.at[j] = a;
        }
        for (i = 0; i < TICK; i++) {
            float a = (float)p[0][i + 1u], b = (float)p[1][i + 1u], y;
            a += ((float)p[0][i] - a) * x[0];
            b += ((float)p[1][i] - b) * x[1];
            x[0] += d[0], x[1] += d[1];
            echo.lp += (a - echo.lp) * 0.47f;
            echo.lp2 += (echo.lp - echo.lp2) * 0.6f;
            echo.hp += (echo.lp2 - echo.hp) * 0.042f;
            y = in[t + i] * RING_SCALE + (echo.lp2 - echo.hp) * fb;
            y = fm_clampf(y, -20000.0f, 20000.0f);
            w[i] = (int16_t)(int32_t)(y - y * y * y * 4e-10f);
            a = (echo.lp2 - echo.hp) * (1.0f / RING_SCALE);
            b *= 1.0f / RING_SCALE;
            l[t + i] += a * 0.8f + b * 0.15f;
            r[t + i] += b * 0.6f + a * 0.2f;
            room[t + i] += (a + b) * 0.25f;
        }
        ring_next(&echo.q);
    }
    echo.lp = fm_flush(echo.lp), echo.lp2 = fm_flush(echo.lp2), echo.hp = fm_flush(echo.hp);
}

#define APS 6u
/* ---- the room: six short all-passes thicken what comes in, then eight lines feed each other, all to all. Each loses
 * its share of the decay and a little more of the top each time round, and strays a little, so that nothing rings */
static const uint16_t AP_LEN[APS] = {37, 61, 97, 157, 251, 409};
static const uint16_t LINE_LEN[8] = {887, 1151, 1361, 1597, 1877, 2137, 2423, 2749};
#define ROOM_SIZE (1100u + 14182u + 8u * 40u + 14u * 2u * TICK)
static int16_t sd_room_mem[ROOM_SIZE] PLAT_POOL;
static struct { ring_t ap[APS], line[8]; float at[8], z[8], turn[8], hp[2], g[8], p[8], fade, out; } room;

static void sd_room_init(void)
{
    int16_t *b = sd_room_mem;
    uint32_t i;
    for (i = 0; i < APS; i++) {
        room.ap[i] = (ring_t){b, RING(AP_LEN[i]), 0};
        b += room.ap[i].n + 2u * TICK;
    }
    for (i = 0; i < 8u; i++) {
        room.line[i] = (ring_t){b, RING(LINE_LEN[i] + 32u), 0};
        b += room.line[i].n + 2u * TICK;
        room.at[i] = LINE_LEN[i];
    }
}

/* how long it rings: t60 at 500 Hz, a third of it at 4 kHz: a one-pole low-pass in each line that has both */
static void sd_room_set(float t60)
{
    for (uint32_t i = 0; i < 8u; i++) {
        float turn = -9.965784f * (float)LINE_LEN[i] / (HS * t60), r2 = fm_exp2f(4.0f * turn), a = 1.0f - r2;
        float b = 1.0f - r2 * 0.417960f;     /* (the cosine of 4 kHz) */
        room.p[i] = (b - fm_sqrtf(b * b - a * a)) / a;
        room.g[i] = fm_exp2f(turn) * (1.0f - room.p[i]);
    }
}

static void sd_room(const float *in, float *l, float *r, uint32_t n, float gain)
{
    static const float HZ[8] = {0.33f, 0.51f, 0.69f, 0.93f, 0.39f, 0.57f, 0.81f, 1.11f};
    uint32_t t, i, j;
    float s = sd.now[C_SPACE], pk = 0.0f, out = room.out, by;
    for (i = 0; i < n; i += 2u)
        pk = fm_maxf(pk, fm_fabsf(in[i]));
    if (pk > 1e-5f)
        room.fade = 1.0f;
    else if (room.fade <= 0.0f)          /* it is empty */
        return;
    s = 1.8f * fm_exp2f(s * (2.31f + 0.03f * s));
    sd_room_set(s);
    room.out = gain * room.fade * 1.7f * fm_rsqrtf(s) * (1.0f / RING_SCALE);     /* (as loud however long it rings) */
    by = (room.out - out) / (float)n;
    for (t = 0; t < n; t += TICK) {
        float x[TICK], f[8], df[8];
        const int16_t *from[8];
        for (i = 0; i < TICK; i++) {
            float y = fm_clampf(in[t + i], -1.5f, 1.5f);      /* (a soft ceiling: the rings hold no more) */
            y = (y - y * y * y * 0.148f) * 0.5f * RING_SCALE;
            room.hp[0] += (y - room.hp[0]) * 0.034f;
            y -= room.hp[0];
            room.hp[1] += (y - room.hp[1]) * 0.034f;
            x[i] = y - room.hp[1];
        }
        for (j = 0; j < APS; j++) {
            const int16_t *a = ring_at(&room.ap[j], AP_LEN[j]);
            int16_t *b = room.ap[j].b + room.ap[j].w;
            float g = j < 3u ? 0.7f : 0.62f;
            for (i = 0; i < TICK; i++) {
                float d = (float)a[i], v = x[i] + d * g;
                b[i] = to16(v);
                x[i] = d - v * g;
            }
            ring_next(&room.ap[j]);
            if (j >= APS - 2u)           /* the first of it is there before the lines are */
                for (i = 0; i < TICK; i++)
                    (j & 1u ? l : r)[t + i] += x[i] * 0.7f * (out + by * (float)i);
        }
        for (j = 0; j < 8u; j++) {       /* where each line is read, and how far that strays in this tick */
            uint32_t k = (uint32_t)room.at[j];
            float to;
            room.turn[j] += HZ[j] / TICKS;
            room.turn[j] -= fm_floorf(room.turn[j]);
            to = (float)LINE_LEN[j] + 13.0f + 12.0f * sd_slow_sine(room.turn[j]);
            from[j] = ring_at(&room.line[j], k + 1u);
            f[j] = 1.0f - (room.at[j] - (float)k);
            df[j] = (room.at[j] - to) * (1.0f / (float)TICK);
            room.at[j] = to;
        }
        {
#define EACH(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7)
#define OWN(k) \
            const int16_t *r##k = from[k]; int16_t *w##k = room.line[k].b + room.line[k].w; \
            float z##k = room.z[k], f##k = f[k]; \
            const float d##k = df[k], p##k = room.p[k], g##k = room.g[k];
            EACH(OWN)
            for (i = 0; i < TICK; i++) {
                float a, b0, b1, b2, b3, b4, b5, b6, b7, c0, c1, c2, c3, c4, c5, c6, c7, in8 = x[i] * 0.7f;
#define READ(k) \
                a = (float)r##k[i], a += ((float)r##k[i + 1u] - a) * f##k, f##k += d##k, z##k = z##k * p##k + a * g##k;
                EACH(READ)
/* (rounded, not cut off: a tail keeps its length down to the last bit) */
#define WRITE(k, sum) \
                a = fm_clampf((sum) * 0.353553f + in8, -32767.0f, 32766.0f); \
                w##k[i] = (int16_t)((int32_t)(a + 32768.5f) - 32768);
                l[t + i] += (z0 - z2 + z4 - z6) * out;
                r[t + i] += (z1 - z3 + z5 - z7) * out;
                out += by;
                b0 = z0 + z1, b1 = z0 - z1, b2 = z2 + z3, b3 = z2 - z3;
                b4 = z4 + z5, b5 = z4 - z5, b6 = z6 + z7, b7 = z6 - z7;
                c0 = b0 + b2, c1 = b1 + b3, c2 = b0 - b2, c3 = b1 - b3;
                c4 = b4 + b6, c5 = b5 + b7, c6 = b4 - b6, c7 = b5 - b7;
                WRITE(0, c0 + c4)
                WRITE(1, c1 + c5)
                WRITE(2, c2 + c6)
                WRITE(3, c3 + c7)
                WRITE(4, c0 - c4)
                WRITE(5, c1 - c5)
                WRITE(6, c2 - c6)
                WRITE(7, c3 - c7)
            }
#define KEEP(k) room.z[k] = fm_flush(z##k); pk = fm_maxf(pk, fm_fabsf(z##k)); ring_next(&room.line[k]);
            EACH(KEEP)
#undef EACH
#undef OWN
#undef READ
#undef WRITE
#undef KEEP
        }
    }
    if (pk < 8.0f && (room.fade -= sd.dt) <= 0.0f)      /* only the chance of the last bit is left: it goes too */
        memset(sd_room_mem, 0, sizeof sd_room_mem);
    room.hp[0] = fm_flush(room.hp[0]), room.hp[1] = fm_flush(room.hp[1]);
}

/* ------------------------------------------------------------ the master --- */
static struct {
    float a1, a2, a3, lo, hi, top;       /* tone's filter, its tilt and its top, */
    float z[2][2], tilt[2], top_z[2], dc[2];     /* and what they hold */
    float air, air_z[2];
    float turn, sway, flut, at, rate, rate_to, cents;      /* wear: the record's turning, */
    float dip, dip_to, dip_left;         /* and the moments the needle hardly holds it */
    float lim, pk[3], was[2][3];         /* the limiter's gain; the last ticks' peaks; each side's last frames */
    float gain;                          /* MASTER */
    uint32_t w, dw;
} ms;
static float sd_wow[2][256] PLAT_POOL, sd_look[2][2u * TICK] PLAT_POOL, sd_half[2][25u + HN] PLAT_POOL;

/* TONE: a gentle low-pass, 700 Hz .. 10.4 kHz (6 kHz in the middle), and a tilt round 600 Hz; from the middle on, where
 * the low-pass is open and would no longer be heard, what is over 3 kHz comes forward. The dust stays out of these two.
 * WEAR takes some of the top too */
static void sd_tone(float *l, float *r, const float *air_l, const float *air_r, uint32_t n)
{
    float w = sd.now[C_WEAR], t = fm_clampf(sd.now[C_TONE] + sd.tide_tone - 0.04f * (1.0f - sd.near), 0.0f, 1.0f);
    float u = (1.0f - t) * (1.0f - t) * (1.0f - 0.36f * t);
    float hz = 700.0f * fm_exp2f(3.9f - 3.9f * u) * (1.0f - 0.3f * w * w), g = fm_tanf(FM_PI / HS * hz);
    float a1 = 1.0f / (1.0f + g * (g + 1.45f)), a2 = g * a1, a3 = g * a2, k = 1.0f / (float)n, drive = 0.7f + w;
    float less = 9.0f * fm_maxf(t - 0.66f, 0.0f), top = t * t * t;     /* (brighter still, the limiter would be heard) */
    float lo = fm_db2lin(1.3f - 2.8f * t - less), hi = fm_db2lin(-2.5f + t * (9.5f + 1.5f * t) - less);
    float air = 1.0f - fm_exp2f(-4.11e-4f * (2.0f * hz + 1500.0f));
    float d1 = (a1 - ms.a1) * k, d2 = (a2 - ms.a2) * k, d3 = (a3 - ms.a3) * k;
    float dl = (lo - ms.lo) * k, dh = (hi - ms.hi) * k, dt = (top - ms.top) * k;
    for (uint32_t c = 0; c < 2u; c++) {
        float *o = c ? r : l, z0 = ms.z[c][0], z1 = ms.z[c][1], ti = ms.tilt[c], dc = ms.dc[c], az = ms.air_z[c];
        float b1 = ms.a1, b2 = ms.a2, b3 = ms.a3, gl = ms.lo, gh = ms.hi, gt = ms.top, tz = ms.top_z[c];
        const float *a = c ? air_r : air_l;
        for (uint32_t i = 0; i < n; i++) {
            float x = o[i], e, bp, y;
            dc += (x - dc) * 0.005f;     /* (17 Hz) */
            x = fm_clampf((x - dc) * drive, -3.0f, 3.0f);
            x = x * (27.0f + x * x) / ((27.0f + 9.0f * x * x) * drive);     /* the tape: a soft tanh */
            e = x - z1;
            bp = b1 * z0 + b2 * e;
            y = z1 + b2 * z0 + b3 * e;
            z0 = 2.0f * bp - z0;
            z1 = 2.0f * y - z1;
            ti += (y - ti) * 0.157f;
            tz += (y - tz) * 0.575f;
            az += (a[i] - az) * air;
            o[i] = ti * gl + (y - ti + (y - tz) * gt) * gh + az;
            b1 += d1, b2 += d2, b3 += d3, gl += dl, gh += dh, gt += dt;
        }
        ms.z[c][0] = fm_flush(z0), ms.z[c][1] = fm_flush(z1), ms.tilt[c] = fm_flush(ti), ms.dc[c] = fm_flush(dc);
        ms.air_z[c] = fm_flush(az), ms.top_z[c] = fm_flush(tz);
    }
    ms.a1 = a1, ms.a2 = a2, ms.a3 = a3, ms.lo = lo, ms.hi = hi, ms.top = top;
}

/* WEAR: the record's pitch swings a little, once a turn and as it likes; high up it also gets softer now and then */
static void sd_wear(float *l, float *r, uint32_t n)
{
    float w = sd.now[C_WEAR];
    ms.cents += (1.0f + 15.0f * w * fm_sqrtf(w) - ms.cents) * sd_k(0.4f);      /* (at once, it would jump) */
    for (uint32_t t = 0; t < n; t += TICK) {
        float to, x, d, g, dg;
        ms.turn += 0.5556f / TICKS;
        ms.sway += ms.rate / TICKS;
        ms.flut += 7.3f / TICKS;
        ms.turn -= fm_floorf(ms.turn);
        ms.flut -= fm_floorf(ms.flut);
        if (ms.sway >= 1.0f) {
            ms.sway -= 1.0f;
            ms.rate_to = sd_among(0.4f, 0.7f);
        }
        ms.rate += (ms.rate_to - ms.rate) * 0.001f;
        /* cents to frames of delay: 5.78e-4 x HS / (2 pi x Hz) */
        to = 1.8f * sd_slow_sine(ms.turn) + 2.0f * sd_slow_sine(ms.sway) + 0.04f * sd_slow_sine(ms.flut);
        to = 72.0f + ms.cents * to;
        x = ms.at;
        d = (to - x) * (1.0f / (float)TICK);
        ms.at = to;
        if ((ms.dip_left -= 1.0f / TICKS) <= 0.0f) {
            ms.dip_to = ms.dip_to > 0.0f || w < 0.5f ? 0.0f : sd_among(0.1f, 0.2f) * (2.0f * w - 1.0f);
            ms.dip_left = ms.dip_to > 0.0f ? sd_among(0.05f, 0.15f) : sd_among(1.5f, 8.0f);
        }
        g = 1.0f - ms.dip;
        ms.dip = sd_go(ms.dip, ms.dip_to, 0.03f);
        dg = (1.0f - ms.dip - g) * (1.0f / (float)TICK);
        for (uint32_t i = t; i < t + TICK; i++) {
            uint32_t k = (uint32_t)x, c;
            float f = x - (float)k, f1 = f * f, a, b, e, h;
            k = ms.w - k;
            sd_wow[0][ms.w & 255u] = l[i];
            sd_wow[1][ms.w & 255u] = r[i];
            /* four points: a cubic through the middle two with the slopes of the outer ones */
            a = 0.5f * (-f + 2.0f * f1 - f1 * f), b = 0.5f * (2.0f - 5.0f * f1 + 3.0f * f1 * f);
            e = 0.5f * (f + 4.0f * f1 - 3.0f * f1 * f), h = 0.5f * (f1 * f - f1);
            for (c = 0; c < 2u; c++) {
                const float *q = sd_wow[c];
                float y = q[(k + 1u) & 255u] * a + q[k & 255u] * b + q[(k - 1u) & 255u] * e + q[(k - 2u) & 255u] * h;
                (c ? r : l)[i] = y * g;
            }
            x += d;
            g += dg;
            ms.w++;
        }
    }
}

/* the limiter sees two ticks ahead: its gain is a line that has come down before the peak comes, and goes up slowly.
 * It looks between the frames too, where sd_up will put one more */
#define CEILING 0.76f
static void sd_limit(float *l, float *r, uint32_t n)
{
    for (uint32_t t = 0; t < n; t += TICK) {
        float pk = 0.0f, need, g = ms.lim, dg;
        for (uint32_t c = 0; c < 2u; c++) {
            const float *x = (c ? r : l) + t;
            float a = ms.was[c][0], b = ms.was[c][1], d = ms.was[c][2];
            for (uint32_t i = 0; i < TICK; i++) {
                float between = 0.5625f * (b + d) - 0.0625f * (a + x[i]);
                pk = fm_maxf(pk, fm_maxf(fm_fabsf(x[i]), fm_fabsf(between)));
                a = b, b = d, d = x[i];
            }
            ms.was[c][0] = a, ms.was[c][1] = b, ms.was[c][2] = d;
        }
        ms.pk[0] = ms.pk[1], ms.pk[1] = ms.pk[2], ms.pk[2] = pk;
        need = fm_maxf(fm_maxf(ms.pk[0], ms.pk[1]), pk);
        need = need > CEILING ? CEILING / need : 1.0f;
        ms.lim = need < g ? need : g + (need - g) * 0.004f;
        dg = (ms.lim - g) * (1.0f / (float)TICK);
        for (uint32_t i = 0; i < TICK; i++) {
            float *a = &sd_look[0][ms.dw + i], *b = &sd_look[1][ms.dw + i], x = l[t + i], y = r[t + i];
            l[t + i] = *a * g;
            r[t + i] = *b * g;
            *a = x;
            *b = y;
            g += dg;
        }
        ms.dw ^= TICK;
    }
}

/* up to 44.1 kHz: the samples as they are, and between them a filter flat to 9.5 kHz, what it folds over 63 dB down.
 * MASTER, and 24 bits */
static void sd_up(const float *x, float *h, int32_t *lr, uint32_t n, float gain)
{
    static const float C[13] = {0.634345f, -0.205462f, 0.116347f, -0.076114f, 0.052544f, -0.036901f, 0.025845f,
                                -0.017806f, 0.011924f, -0.007663f, 0.004648f, -0.002593f, 0.001545f};
    const float top = 0.905f * 8388607.0f, dg = (gain - ms.gain) / (float)n * 8388607.0f;
    float g = ms.gain * 8388607.0f;
    memcpy(h + 25, x, n * sizeof *x);
    for (uint32_t i = 0; i < n; i++) {
        const float *q = h + i;
        float y = (q[12] + q[13]) * C[0] + (q[11] + q[14]) * C[1] + (q[10] + q[15]) * C[2] + (q[9] + q[16]) * C[3] +
                  (q[8] + q[17]) * C[4] + (q[7] + q[18]) * C[5] + (q[6] + q[19]) * C[6] + (q[5] + q[20]) * C[7] +
                  (q[4] + q[21]) * C[8] + (q[3] + q[22]) * C[9] + (q[2] + q[23]) * C[10] + (q[1] + q[24]) * C[11] +
                  (q[0] + q[25]) * C[12];
        lr[4u * i] = (int32_t)fm_clampf(q[12] * g, -top, top);
        lr[4u * i + 2u] = (int32_t)fm_clampf(y * g, -top, top);
        g += dg;
    }
    memcpy(h, h + n, 16u * sizeof *h);   /* (n may be 16: the 25 in one go would overlap) */
    memcpy(h + 16, h + n + 16, 9u * sizeof *h);
}

/* ------------------------------------------------------------ all of it --- */
/* a part into the mix, the room and the echo, its gains gliding over the block. m: what those two get; 0: it is silent,
 * and only its gains go on, so that its next note has the right ones from the start */
static void sd_send(uint32_t bus, const float *l, const float *r, const float *m, uint32_t n, float left, float right)
{
    float s = sd.now[C_SPACE], over = fm_db2lin(sd.at.to[bus].near + (sd.at.to[bus].far - sd.at.to[bus].near) * s);
    float wet = fm_rsqrtf(1.0f + over * over), dry = over * wet, level = 0.5f * (left + right);
    float to[4], *was = sd.gain[bus];
    float a = was[0], b = was[1], c = was[2], d = was[3], k = 1.0f / (float)n;
    float da, db, dc, dd;
    if (bus == BUS_BEAT)                 /* (only some of it goes to the room: the rest stays where it is) */
        wet /= dry, dry = 1.0f;
    wet *= fm_db2lin(3.0f * s * s);      /* (a great room is heard as more than its share) */
    to[0] = left * dry, to[1] = right * dry;
    to[2] = level * wet, to[3] = level * sd.at.to[bus].echo * (0.4f + 1.2f * s);
    da = (to[0] - a) * k, db = (to[1] - b) * k, dc = (to[2] - c) * k, dd = (to[3] - d) * k;
    for (uint32_t i = 0; i < n && m; i++) {
        float x = m[i];
        sd_mix[0][i] += l[i] * a;
        sd_mix[1][i] += r[i] * b;
        sd_room_in[i] += x * c;
        sd_echo_in[i] += x * d;
        a += da, b += db, c += dc, d += dd;
    }
    memcpy(was, to, sizeof to);
}

/* for the picture: about how high a block goes; a level that goes up in 30 ms and down in 400 */
static float sd_peak(const float *l, const float *r, uint32_t n)
{
    float pk = 0.0f;
    for (uint32_t i = 0; i < n; i += 4u)
        pk = fm_maxf(pk, fm_fabsf(l[i] + r[i]));
    return 0.5f * pk;
}
static void sd_see(volatile float *v, float x)
{
    *v = sd_go(*v, fm_minf(x, 1.0f), sd_k(x > *v ? 0.03f : 0.4f));
}

static void snd_render(int32_t *lr, uint32_t n, float gain)
{
    enum { SEE_KEYS = NLAYERS };
    static const float SEE[NLAYERS + 1] = {1.7f, 1.8f, 3, 1.8f, 5.2f, 25, 3};     /* (each one alone reaches about 0.6) */
    static const uint8_t LAYER[NPARTS] = {L_BASS, L_PAD, L_LOOPS, L_VOICE, SEE_KEYS, SEE_KEYS};
    static float l[HN] PLAT_POOL, r[HN] PLAT_POOL, m[HN] PLAT_POOL;
    uint32_t hn = n / 2u, part, i, any;
    float near, level, duck, trem, sway, seen[NLAYERS + 1] = {0};
    sd.dt = (float)hn / HS;
    sd_controls();
    if (sd_rest != sd_rest_done) {       /* all let go */
        sd_rest_done = sd_rest;
        for (i = 0; i < NNOTES; i++)
            note_let_go(&sd_note[i], 0.0f);
        sd_voice[0].held = sd_voice[1].held = 0;
    }
    if (sd.since == 0.0f) {              /* another environment: what the music holds has one second more */
        for (i = 0; i < V_KEYS; i++)
            if (sd_note[i].held && sd_note[i].age > 0.1f && (!sd_note[i].left || sd_note[i].left > (int32_t)TICKS))
                sd_note[i].left = (int32_t)TICKS;
        for (i = 0; i < 2u; i++)
            if (sd_voice[i].held && sd_voice[i].age > 0.1f && (!sd_voice[i].left || sd_voice[i].left > (int32_t)TICKS))
                sd_voice[i].left = (int32_t)TICKS;
    }
    near = 0.84f + 0.16f * sd.near;
    sd.duck = sd_go(sd.duck, sd.duck_to, sd_k(0.01f));
    sd.duck_to = sd_go(sd.duck_to, 0.0f, sd_k(0.07f));
    duck = 1.0f - sd.duck * fm_minf(sd_level(sd.now[C_LEVEL + L_BEAT]) * sd.run[L_BEAT], 1.0f);
    sd.trem += sd.at.trem_hz * sd.dt;
    sd.trem -= fm_floorf(sd.trem);
    sd.sway += sd.at.sway_hz * sd.dt;
    sd.sway -= fm_floorf(sd.sway);
    trem = 1.0f - sd.at.trem * (0.5f + 0.5f * sd_slow_sine(sd.trem));
    sway = sd.at.sway * sd_slow_sine(sd.sway);
    memset(sd_mix, 0, sizeof sd_mix);
    memset(sd_room_in, 0, sizeof sd_room_in);
    memset(sd_echo_in, 0, sizeof sd_echo_in);
    for (part = 0; part < NPARTS; part++) {
        uint32_t lay = LAYER[part];
        const float *right = r, *mono = m;
        float left, side = part >= P_KEYS ? sway : 0.0f;
        any = part_make(part, l, r, hn);
        if (part == P_PAD)
            sd_ensemble(l, r, hn);
        else if (!any)
            mono = 0;
        if (part == P_BASS || part == P_VOICE)
            right = l, mono = any ? l : 0;
        for (i = 0; i < hn && mono == m; i++)
            m[i] = 0.5f * (l[i] + r[i]);
        level = lay == SEE_KEYS ? sd_level(sd.now[C_KEYS]) * (part == P_KEPT ? sd.run[L_LOOPS] : 1.0f)
                                : sd_level(sd.now[C_LEVEL + lay]) * sd.run[lay] * sd.tide[lay];
        level *= near * (part == P_PAD ? duck * (1.0f - 0.25f * sd.aside)
                                       : part == P_LOOPS || part >= P_KEYS ? trem : 1.0f);
        left = level * (1.0f + side);
        sd_send(part, l, right, mono, hn, left, level * (1.0f - side));
        if (mono)
            seen[lay] = fm_maxf(seen[lay], level * sd_peak(l, right, hn));
        if (part == P_KEYS)              /* (it is mostly the pad that would cover them) */
            sd.aside = seen[lay] > 0.004f ? sd_go(sd.aside, 1.0f, sd_k(0.08f)) : sd_go(sd.aside, 0.0f, sd_k(1.5f));
    }
    sd_evs = 0;
    memset(l, 0, sizeof l);
    memset(r, 0, sizeof r);
    memset(m, 0, sizeof m);
    beat_render(l, r, m, hn);
    level = sd_level(sd.now[C_LEVEL + L_BEAT]) * sd.run[L_BEAT] * sd.tide[L_BEAT] * near;
    sd_send(BUS_BEAT, l, r, m, hn, level, level);
    seen[L_BEAT] = level * sd_peak(l, r, hn);
    sd_echo(sd_echo_in, sd_mix[0], sd_mix[1], sd_room_in, hn);
    sd_room(sd_room_in, sd_mix[0], sd_mix[1], hn, duck);
    memset(l, 0, sizeof l);
    memset(r, 0, sizeof r);
    air_render(l, r, hn);
    level = sd_level(sd.now[C_LEVEL + L_DUST]) * sd.run[L_DUST] * sd.tide[L_DUST];
    for (i = 0; i < hn; i++)
        l[i] *= level, r[i] *= level;
    seen[L_DUST] = sd_peak(l, r, hn);
    sd_tone(sd_mix[0], sd_mix[1], l, r, hn);
    sd_wear(sd_mix[0], sd_mix[1], hn);
    sd_limit(sd_mix[0], sd_mix[1], hn);
    for (i = 0; i < NLAYERS; i++)
        sd_see(&snd_view.layer[i], seen[i] * SEE[i]);
    sd_see(&snd_view.keys, seen[SEE_KEYS] * SEE[SEE_KEYS]);
    sd_see(&snd_view.out, sd_peak(sd_mix[0], sd_mix[1], hn));
    if (sd_panic != sd_panic_done)       /* silence now: this block goes down to it, then nothing is left */
        gain = 0.0f;
    else
        gain = sd_go(ms.gain, gain, sd_k(0.01f));
    sd_up(sd_mix[0], sd_half[0], lr, hn, gain);
    sd_up(sd_mix[1], sd_half[1], lr + 1, hn, gain);
    ms.gain = gain;
    if (sd_panic != sd_panic_done) {     /* (after it all is as at boot; MASTER comes back up in a moment) */
        sd_panic_done = sd_panic;
        beat_quiet();
        sd_clear();
    }
}

static void sd_clear(void)               /* nothing sounds, nothing rings, nothing is held back anywhere */
{
    memset(sd_note, 0, sizeof sd_note);
    memset(sd_voice, 0, sizeof sd_voice);
    memset(sd_tape, 0, sizeof sd_tape);
    memset(sd_room_mem, 0, sizeof sd_room_mem);
    memset(sd_ens, 0, sizeof sd_ens);
    memset(sd_wow, 0, sizeof sd_wow);
    memset(sd_look, 0, sizeof sd_look);
    memset(sd_half, 0, sizeof sd_half);
    memset(&ens, 0, sizeof ens);
    memset(&echo, 0, sizeof echo);
    memset(&room, 0, sizeof room);
    memset(&ms, 0, sizeof ms);
    echo.q = (ring_t){sd_tape, ECHO_LEN, 0};
    sd_room_init();
    ms.lim = 1.0f;
    ms.at = 72.0f;
    ms.rate = ms.rate_to = 0.5f;
}

static void snd_init(void)
{
    sd_waves(sd_mix[0]);
    sd_clear();
    sd.env = snd.env % ENVS;
    sd.at = PLACE[sd.env];
    beat_init();
}
static void snd_work(void) {}            /* (nothing is made ahead) */

#undef TICK                              /* (words of this file only: the rest of the program comes after it) */
#undef TICKS
#undef SEMI
#undef RING
#undef RING_SCALE
#undef CEILING
#undef EVENTS
#undef APS
