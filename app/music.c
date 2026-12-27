/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* The clock and the composer: which notes come, and when. sound.c makes them sound.
 *
 * mus_block moves the time on, block by block. A little before each sixteenth mu_step asks every part what it has
 * there; the answers wait in a queue (mu_put) until their own frame comes (mu_fire). A part's step is always early or
 * late by the same small amount: a groove is a habit.
 *
 * There are two kinds of chance. mu_habit is always the same for the same seed: it is what an environment is (its
 * loops, its beat, its bass). mu_rnd goes on and on: where the music strays this time, before it comes back.
 *
 * All of it is audio interrupt, but the calls vellomir.h marks "main loop": they leave a wish in mu_ask, and mus_block
 * grants it. Notes are MIDI numbers, times are ticks (96 to a beat) or steps (sixteenths), velocities 0..1. */

/* ----------------------------------------------------------------- the environments --- */
/* Chords in semitones above the root; a set of notes is a mask, bit 0 the root .. bit 11 */
#define MU_SET2(a, b) (1u << (a) | 1u << (b))
#define MU_SET4(a, b, c, d) (MU_SET2(a, b) | MU_SET2(c, d))
#define MU_SET5(a, b, c, d, e) (MU_SET4(a, b, c, d) | 1u << (e))
#define MU_SET6(a, b, c, d, e, f) (MU_SET5(a, b, c, d, e) | 1u << (f))
#define MU_CHORDS 6u
typedef struct {
    uint16_t pad, must, fits;            /* what the pad plays; what of it may not be missing; everything that fits */
    uint8_t bass;                        /* the bass's note */
    uint8_t to[MU_CHORDS];               /* how gladly each chord follows it */
} mu_chord_t;

#define MU_LOOPS 7u
typedef struct {
    mu_chord_t chord[MU_CHORDS];         /* the first is home */
    uint8_t round[9][2];                 /* the way round: a chord, its bars (0: the end) */
    uint8_t pad_mid, pad_wide, pad_gap;  /* the pad's middle; how far apart its voices sit; steps between two moves */
    /* The beat: two bars of sixteenths a drum. A digit is a hit's weight: 9 always there and full, 1 the last to come
     * as NOTES goes up, and the softest. Of the places with the same letter one has a hit, and it may move to another
     * one later: a and b weigh 6, c and d 5, e and f 4, g and h 3 */
    const char *beat[NDRUMS];
    uint8_t beat_vel;                    /* how hard it is played, percent */
    /* The bass: two bars. r the chord's root, f its fifth, o its octave, s its seventh, n a step towards the next
     * chord's bass (only just before it). R is always there, the others with enough NOTES, and not every time. '.' the
     * note goes on, '-' a breath before the next one */
    const char *bass[3];
    /* The loops: how many steps a unit has, the lengths to choose from (in units), each loop's place (semitones above
     * the root near C3), how many more notes than one a loop may have */
    uint8_t unit, len[8];
    int8_t place[MU_LOOPS];
    uint8_t more, swells;                /* swells: percent of them that swell backwards (velocity under 0.35) */
    float ring, rate;                    /* seconds a loop's note rings; loop notes a second, at most */
    uint8_t low, high;                   /* the far voice's range, where all its notes are as loud: an octave or more */
} mu_env_t;

static const mu_env_t MU_ENV[ENVS] = {
    {   /* 1: slow and grave; the bass goes down step by step */
        .chord = {
            {MU_SET4(3, 7, 0, 2), MU_SET2(3, 2), MU_SET6(0, 2, 3, 5, 7, 10), 0, {0, 3, 3, 2, 1, 4}},
            {MU_SET4(0, 3, 7, 10), MU_SET2(0, 7), MU_SET6(0, 3, 5, 7, 8, 10), 8, {2, 0, 3, 5, 1, 0}},
            {MU_SET4(8, 0, 3, 7), MU_SET2(8, 7), MU_SET6(0, 3, 5, 7, 8, 10), 5, {3, 3, 0, 3, 1, 0}},
            {MU_SET4(7, 0, 2, 5), MU_SET2(2, 5), MU_SET5(0, 2, 5, 7, 10), 7, {5, 2, 1, 0, 0, 0}},
            {MU_SET4(5, 8, 0, 3), MU_SET2(5, 0), MU_SET6(0, 1, 3, 5, 8, 10), 1, {4, 0, 1, 1, 0, 0}},
            {MU_SET4(3, 7, 0, 2), MU_SET2(3, 2), MU_SET6(0, 2, 3, 5, 7, 10), 10, {0, 5, 2, 0, 0, 0}},
        },
        .round = {{0, 8}, {5, 4}, {1, 4}, {3, 4}, {0, 8}, {2, 4}, {1, 4}, {3, 4}},
        .pad_mid = 59, .pad_wide = 7, .pad_gap = 4,
        .beat = {
            [D_KICK] = "9....a.a..bb....8..c...c..d....d",
            [D_SNARE] = "...c.c..8..a.c.a.....b.b9..d.d.b",
            [D_RIM] = "................................",
            [D_HAT] = "726a736372637a637263736b73627a6b",
            [D_OPEN] = "..............g...............g.",
            [D_SHAKE] = ".1.2.1.2.1.2.1.2.1.2.1.2.1.2.1.2",
        },
        .beat_vel = 100,
        .bass = {"R..........................-f..n",
                 "R............-r...........-.f.n.",
                 "R..............-r.........-.s.f."},
        .unit = 2, .len = {17, 19, 23, 29, 31, 37, 41, 43}, .place = {19, 14, 24, 10, 26, 7, 17},
        .more = 1, .swells = 0, .ring = 3.0f, .rate = 0.95f,
        .low = 50, .high = 64,
    },
    {   /* 2: soft hammers that interlock over few chords */
        .chord = {
            {MU_SET4(3, 7, 10, 5), MU_SET2(3, 10), MU_SET6(0, 2, 3, 5, 7, 10), 0, {0, 4, 3, 2, 1, 0}},
            {MU_SET4(0, 3, 5, 7), MU_SET2(3, 7), MU_SET5(0, 3, 5, 7, 9), 5, {5, 0, 2, 2, 1, 0}},
            {MU_SET4(10, 0, 2, 5), MU_SET2(2, 0), MU_SET5(0, 2, 5, 7, 10), 10, {5, 3, 0, 1, 0, 0}},
            {MU_SET4(7, 10, 2, 5), MU_SET2(10, 2), MU_SET5(0, 2, 5, 7, 10), 7, {4, 3, 2, 0, 0, 0}},
            {MU_SET4(7, 10, 0, 2), MU_SET2(7, 2), MU_SET6(0, 2, 3, 5, 7, 10), 3, {2, 3, 2, 0, 0, 0}},
        },
        .round = {{0, 8}, {1, 8}, {0, 8}, {2, 8}, {0, 8}, {3, 8}},
        .pad_mid = 61, .pad_wide = 5, .pad_gap = 2,
        .beat = {
            [D_KICK] = "9......a..aa....8.....bb..b.....",
            [D_SNARE] = ".......c.c..............d......d",
            [D_RIM] = "....6.......9..c....6..c....7..e",
            [D_HAT] = "................................",
            [D_OPEN] = "................................",
            [D_SHAKE] = "53735375537453735373537553735475",
        },
        .beat_vel = 92,
        .bass = {"R.....-...r..-..f.....-...s..-n.",
                 "R..-..r......-..R..-......f..-n.",
                 "R.......-.f..-..r.....-.s.....n."},
        .unit = 1, .len = {13, 15, 17, 19, 21, 23, 25, 11}, .place = {12, 19, 5, 24, 15, 27, 9},
        .more = 2, .swells = 0, .ring = 2.0f, .rate = 4.7f,
        .low = 67, .high = 81,
    },
    {   /* 3: deep and wide */
        .chord = {
            {MU_SET4(3, 7, 10, 2), MU_SET2(3, 2), MU_SET6(0, 2, 3, 5, 7, 10), 0, {0, 4, 4, 3, 2, 1}},
            {MU_SET4(0, 3, 7, 10), MU_SET2(0, 10), MU_SET6(0, 3, 5, 7, 8, 10), 8, {2, 0, 4, 1, 2, 1}},
            {MU_SET5(8, 0, 3, 7, 10), MU_SET2(8, 10), MU_SET6(0, 3, 5, 7, 8, 10), 5, {4, 1, 0, 2, 3, 1}},
            {MU_SET4(7, 10, 2, 5), MU_SET2(7, 5), MU_SET6(0, 2, 3, 5, 7, 10), 3, {1, 2, 4, 0, 1, 0}},
            {MU_SET4(0, 2, 5, 10), MU_SET2(10, 5), MU_SET5(0, 2, 5, 7, 10), 7, {5, 2, 0, 0, 0, 0}},
            {MU_SET4(5, 8, 0, 3), MU_SET2(5, 0), MU_SET6(0, 1, 3, 5, 8, 10), 1, {5, 0, 0, 0, 0, 0}},
        },
        .round = {{0, 8}, {1, 4}, {2, 4}, {0, 4}, {3, 4}, {2, 4}, {4, 4}},
        .pad_mid = 60, .pad_wide = 6, .pad_gap = 3,
        .beat = {
            [D_KICK] = "9..a..a...bb....8......c..c...c.",
            [D_SNARE] = ".....c..9....cc....d.d..8..d..e.",
            [D_RIM] = "......c....c...e......c....c...e",
            [D_HAT] = "3.7.3.6.3.7..5..3.7..5..3.7.3.6.",
            [D_OPEN] = "......c.......c.......c.......c.",
            [D_SHAKE] = ".2...1.2.2...1.2.2...1.2.2...1.2",
        },
        .beat_vel = 100,
        .bass = {"R........-.r..........-.f.....n.",
                 "R.............-.r.......-.f..s..",
                 "R.....-r...............-..o...n."},
        .unit = 2, .len = {13, 17, 19, 21, 23, 27, 29, 31}, .place = {12, 19, 7, 22, 15, 3, 24},
        .more = 1, .swells = 45, .ring = 2.4f, .rate = 0.95f,
        .low = 53, .high = 66,
    },
};

/* how hard a hit of each weight is played, percent */
static const uint8_t MU_HARD[NDRUMS][10] = {
    [D_KICK] = {0, 26, 30, 36, 44, 54, 66, 76, 84, 90},
    [D_SNARE] = {0, 8, 10, 12, 15, 18, 23, 62, 70, 74},
    [D_RIM] = {0, 13, 16, 20, 25, 30, 36, 42, 46, 50},
    [D_HAT] = {0, 10, 12, 14, 17, 20, 24, 30, 33, 36},
    [D_OPEN] = {0, 12, 14, 16, 18, 21, 24, 27, 30, 33},
    [D_SHAKE] = {0, 9, 11, 13, 16, 19, 23, 28, 31, 34},
};
/* how late each drum is, in ms: from, and up to so much more (each step of the cell its own) */
static const int8_t MU_LATE[NDRUMS][2] = {
    [D_KICK] = {0, 3}, [D_SNARE] = {9, 6}, [D_RIM] = {7, 6}, [D_HAT] = {-4, 8}, [D_OPEN] = {-2, 7}, [D_SHAKE] = {-4, 9},
};

/* the far voice's lines: steps of the scale from the first note, and how long each lasts, in half seconds or so (0: the
 * end): a singer's breath does not change with the tempo */
static const int8_t MU_LINE[8][5][2] = {
    {{0, 5}, {-1, 3}, {-2, 8}}, {{0, 4}, {1, 2}, {0, 3}, {-1, 8}},
    {{0, 6}, {-2, 8}}, {{0, 3}, {-1, 3}, {0, 4}, {-2, 3}, {-1, 8}},
    {{0, 3}, {2, 5}, {1, 3}, {0, 8}}, {{0, 6}, {-1, 2}, {-3, 8}},
    {{0, 4}, {-1, 4}, {-2, 4}, {-3, 8}}, {{0, 7}, {1, 3}, {-1, 8}},
};
/* a held key's repeats over a bar: eighths, and a soft sixteenth to lead back */
static const uint8_t MU_PULSE[16] = {100, 0, 60, 0, 80, 0, 56, 0, 90, 0, 62, 0, 76, 0, 58, 34};

/* ----------------------------------------------------------------- what there is --- */
#define MU_DRUM NPARTS                   /* the beat as a part, after the pitched ones */
#define MU_BEAT 96.0f                    /* ticks */
#define MU_STEP 24.0f
#define MU_AHEAD 2.0f                    /* a step is worked out this many ticks before its time: a hit may be early */
#define MU_KEPT 24u
#define MU_HELD 16u
#define MU_QUEUE 60u
#define MU_ON 56u
#define MU_TIDES (NLAYERS + 2u)          /* the layers, the tone, the number of notes */
#define MU_PAD_LO 46                     /* the pad's range */
#define MU_PAD_HI 72

typedef struct {                         /* a note of the player's that comes round again, every 4 bars */
    uint8_t note, vel;                   /* vel as in MIDI */
    uint16_t tick;                       /* its place in the 4 bars */
    uint8_t len;                         /* in sixteenths of a second */
    uint8_t soft;                        /* how much softer it has become, in half dB */
    uint32_t last;                       /* the step it sounded at (not saved) */
} mu_kept_t;

#define MU_FENCE() __asm__ volatile("" ::: "memory")        /* the compiler moves nothing across this */
/* the main loop's wishes: it writes, mus_block reads */
static struct {
    volatile uint32_t play;              /* 2 more is a new one; the lowest bit: to play, or to stop */
    volatile uint32_t fresh, home, load; /* one more is a new one */
    volatile uint32_t seed[ENVS];        /* each environment's own */
    volatile uint32_t keys, key[32];     /* the panel's: note | velocity << 8 | down << 16 */
    uint32_t first;                      /* the seed at boot */
    mu_kept_t kept[MU_KEPT];             /* what was saved; mus_block takes it when load moves */
    volatile uint32_t nkept;
} mu_ask;

static struct {
    uint32_t rng, seed;
    uint32_t play, fresh, home, load;    /* the wishes granted */
    volatile uint32_t keys;              /* (mus_key looks) */
    /* time */
    uint32_t n;                          /* frames of the last block */
    uint32_t beats;                      /* since the start */
    float t, lost;                       /* ticks into the beat, at the block's first frame; what rounding took */
    float tempo, glide;                  /* beats a minute; seconds until it is where it goes */
    uint32_t step;                       /* the next sixteenth to work out, counted from the start */
    uint32_t tick24;                     /* the next clock to send, 24 to a beat */
    uint8_t begun, bars;                 /* it has played a step; bars since it began, up to 2 */
    /* the settings as last seen: a change is answered */
    uint8_t env, root, notes, drift, own_tempo, layer[NLAYERS];
    /* harmony */
    uint8_t chord, low, bars_left;       /* the chord now; what the bass stands on, above the root; bars left */
    uint8_t next, next_low, next_bars, place;    /* the one after it, and its place in the round */
    uint8_t pad[5], npad;                /* the note each voice of the pad holds, 0 none */
    uint32_t since[MU_PAD_HI - MU_PAD_LO + 1];   /* the step the pad last struck each of its notes at */
    /* the parts */
    uint8_t seat[NDRUMS][8];             /* which of its places each hit with a letter has */
    uint8_t vary;                        /* which of the bass's small notes there are, for four bars */
    uint8_t move_hit, move_voice, move_loop;     /* bars until one of these moves by itself */
    uint8_t turn;                        /* the first of the loops that play */
    uint8_t bass_ask, beat_ask;          /* to be heard at the next eighth */
    uint8_t had;                         /* the drums the last step had, and the bass (bit NDRUMS) */
    struct {
        uint32_t start;                  /* the step it began at */
        uint8_t len, n, ask;             /* units; notes; to be heard at the next eighth */
        uint8_t at[4], vel[4], from[4];  /* each note: its unit, how hard (percent), the NOTES it comes in at */
        int8_t home[4], stray[4];        /* semitones above mu_base; steps of the scale away from there, now */
    } loop[MU_LOOPS];
    float purse;                         /* loop notes there is room for */
    struct { uint8_t n, i, note[5], eighths[5]; int32_t wait, rest; } sing;    /* the voice's line; steps until its next
                                          * note, and until its next line */
    mu_kept_t kept[MU_KEPT];
    volatile uint32_t nkept, kept_seq;   /* (mus_store looks) */
    struct { uint8_t note, panel; float vel; uint32_t step, age; } held[MU_HELD];     /* the player's keys down */
    uint32_t nheld, since_key;           /* since_key: frames since the last one */
    float pulse_t;                       /* the repeats' own time while the music is stopped, ticks */
    uint32_t pulse_step;
    /* what waits, what sounds */
    struct { float wait, late, vel, len; uint8_t part, note, who; } q[MU_QUEUE];
    struct { int32_t left; uint8_t part, note, panel, sent; } on[MU_ON];      /* left: frames, -1 held */
    uint32_t nq, non, owed;              /* owed: note-offs still to send */
    /* what it does by itself, slowly */
    float tide[MU_TIDES], level[MU_TIDES], tide_wait, tide_fast;
    float wish;                          /* NOTES, and how far it has strayed */
} mu PLAT_POOL;

/* another's clock: a line through the clocks seen, closer the more of them there are */
static struct {
    uint8_t on, song;                    /* clocks come; they have a place in a song, which runs */
    uint8_t arm;                         /* at the next clock: 1 it starts, 2 it goes on, 3 the song that runs jumps */
    uint8_t worth;                       /* a clock in ticks: 4, or 2 from a fast sender: this music is slow */
    uint32_t n, m;                       /* clocks in the line; since the song began */
    uint32_t count, quiet, armed, halt;  /* the last one's place; frames since it; since arm; until a Stop is one */
    float t, per, off;                   /* when the last one was, from this block's start; frames a clock; how wrong */
    float miss, rough;                   /* how far the last one was from the line; how unevenly they come */
    float chose;                         /* the sender's tempo when worth was chosen for good, 0: not yet */
} mu_ck;

/* ----------------------------------------------------------------- chance --- */
static uint32_t mu_mix(uint32_t x)
{
    x = (x ^ x >> 16) * 0x9E3779B1u;
    x = (x ^ x >> 15) * 0x85EBCA6Bu;
    return x ^ x >> 14;
}
static float mu_unit(uint32_t h) { return (float)(h >> 8) * (1.0f / 16777216.0f); }      /* 0..1 */
static float mu_rnd(void) { return mu_unit(mu_mix(mu.rng += 0x6C8E9CF5u)); }
static float mu_habit(uint32_t what, uint32_t k) { return mu_unit(mu_mix(mu.seed + what * 0x1000193u + mu_mix(k))); }
enum { H_LATE = 1, H_FROM, H_SEAT, H_LENS, H_HOME, H_NOTES, H_AT, H_VEL, H_CELL, H_LINE };  /* a habit of what */

/* ------------------------------------------------------------- notes out --- */
/* each part's MIDI channel, counted from 0, and the drums' notes */
static const uint8_t MU_CH[NPARTS + 1] = {[P_BASS] = 1, [P_PAD] = 2, [P_LOOPS] = 3, [P_VOICE] = 4, [P_KEYS] = 0,
                                          [P_KEPT] = 5, [MU_DRUM] = 9};
static const uint8_t MU_GM[NDRUMS] = {36, 38, 37, 42, 46, 70};

static int mu_sends(uint32_t part)       /* MIDI is on, and so is the part's layer */
{
    static const uint8_t LAYER[NPARTS + 1] = {[P_BASS] = S_BASS, [P_PAD] = S_PAD, [P_LOOPS] = S_LOOPS,
                                              [P_VOICE] = S_VOICE, [MU_DRUM] = S_BEAT};
    return set_get(S_MIDI_NOTES) && (!LAYER[part] || set_get(LAYER[part]));
}
static void mu_midi(uint32_t part, uint32_t note, uint32_t vel)      /* vel 0: off */
{
    uint32_t cin = vel ? 9u : 8u;
    plat_midi_send(cin | (cin << 4 | MU_CH[part]) << 8 | note << 16 | (vel ? vel : 64u) << 24, TO_USB | TO_BLE);
}
static void mu_realtime(uint32_t status)
{
    if (plat_midi_out_room(TO_USB | TO_BLE) > mu.owed)       /* (the rest is for the note-offs) */
        plat_midi_send(0xFu | status << 8, TO_USB | TO_BLE);
}
/* a note-on, if there is room for it and for every note-off owed. No room at all: nobody listens */
static void mu_midi_on(uint32_t i, float vel)
{
    uint32_t v = (uint32_t)(fm_clampf(vel, 0.0f, 1.0f) * 127.0f + 0.5f);
    if (!mu_sends(mu.on[i].part) || (mu.on[i].part == P_KEYS && !mu.on[i].panel) ||
        plat_midi_out_room(TO_USB | TO_BLE) < mu.owed + 2u)
        return;
    mu_midi(mu.on[i].part, mu.on[i].note, v ? v : 1u);
    mu.on[i].sent = 1;
    mu.owed++;
}
static void mu_midi_off(uint32_t i)
{
    if (!mu.on[i].sent)
        return;
    mu.on[i].sent = 0;
    mu.owed--;
    if (plat_midi_out_room(TO_USB | TO_BLE))
        mu_midi(mu.on[i].part, mu.on[i].note, 0);
}
static void mu_gone(uint32_t i)          /* note i of mu.on has ended */
{
    mu_midi_off(i);
    mu.on[i] = mu.on[--mu.non];
}
static void mu_note(uint32_t part, uint32_t note, float vel, int32_t left, int panel)    /* it sounds now: into mu.on */
{
    uint32_t i, least = MU_ON;
    for (i = 0; i < mu.non; i++)             /* the same note again: the first one's note-off comes before it */
        if (mu.on[i].part == part && mu.on[i].note == note && mu.on[i].left >= 0) {
            left = left >= 0 && left < mu.on[i].left ? mu.on[i].left : left;     /* (it rings on under this one) */
            mu_gone(i);
            break;
        }
    if (mu.non == MU_ON) {                   /* full: the one that ends first makes room */
        for (i = 0; i < MU_ON; i++)
            if (mu.on[i].left >= 0 && (least == MU_ON || mu.on[i].left < mu.on[least].left))
                least = i;
        if (least == MU_ON)
            return;
        mu_gone(least);
    }
    i = mu.non++;
    mu.on[i].part = (uint8_t)part;
    mu.on[i].note = (uint8_t)note;
    mu.on[i].panel = (uint8_t)panel;
    mu.on[i].left = left;
    mu.on[i].sent = 0;
    mu_midi_on(i, vel);
}
static void mu_sound(uint32_t at, uint32_t part, uint32_t note, float vel, float len, int panel)     /* len 0: held */
{
    snd_on(at, part, (int32_t)note, vel, len);
    mu_note(part, note, vel, len > 0.0f ? (int32_t)(len * FS) + (int32_t)at : -1, panel);
}
static void mu_let_go(uint32_t at, uint32_t part, uint32_t note)
{
    for (uint32_t i = 0; i < mu.non; i++)
        if (mu.on[i].part == part && mu.on[i].note == note) {
            snd_off(at, part, (int32_t)note);
            mu_gone(i);
            return;
        }
}

/* ----------------------------------------------------------------- the queue --- */
/* a note to come: wait ticks from the block's start, and late ms after that. who: the loop, the pad's voice; for a key,
 * 1 the panel's */
static void mu_put(uint32_t part, int32_t note, float vel, float len, float wait, float late, uint32_t who)
{
    uint32_t i = mu.nq;
    if (i == MU_QUEUE)
        return;
    mu.nq++;
    mu.q[i].part = (uint8_t)part;
    mu.q[i].note = (uint8_t)note;
    mu.q[i].vel = fm_clampf(vel, 0.02f, 1.0f);
    mu.q[i].len = len;
    mu.q[i].wait = wait;
    mu.q[i].late = late * (FS * 0.001f);
    mu.q[i].who = (uint8_t)who;
}
static void mu_drop(uint32_t part, int32_t note)     /* what waits of a part is not to come. note -1: all of it */
{
    for (uint32_t i = mu.nq; i-- > 0;)
        if (mu.q[i].part == part && (note < 0 || mu.q[i].note == note))
            mu.q[i] = mu.q[--mu.nq];
}
static void mu_end(uint32_t part)        /* all of a part's notes let go, and none to come */
{
    mu_drop(part, -1);
    for (uint32_t i = mu.non; i-- > 0;)
        if (mu.on[i].part == part) {
            if (part != MU_DRUM)
                snd_off(0, part, mu.on[i].note);
            mu_gone(i);
        }
}

/* --------------------------------------------------------------- harmony --- */
static const mu_chord_t *mu_chord(uint32_t c) { return &MU_ENV[mu.env].chord[c]; }
static uint32_t mu_up(uint32_t set, uint32_t by) { return (set << by | set >> (12u - by)) & 0xFFFu; }     /* by 0..12 */
static uint32_t mu_turned(uint32_t set) { return mu_up(set, mu.root); }      /* a set from the root up, now from C up */
static uint32_t mu_field(void) { return mu_turned(mu_chord(mus_view.playing ? mu.chord : 0u)->fits); }
static uint32_t mu_steps_left(void) { return mu.bars_left * 16u - mu.step % 16u; }       /* until the chord changes */
static int mu_has(uint32_t set, int32_t note) { return (int)(set >> ((uint32_t)note % 12u) & 1u); }
/* two notes that rub: a semitone, or that and octaves. The other way round, a major seventh, is a colour */
static int mu_rubs(int32_t a, int32_t b) { return (a > b ? a - b : b - a) % 12 == 1; }

static int mu_clean(int32_t note, int pad)       /* it rubs against nothing that sounds or is to come (pad: that too) */
{
    uint32_t i;
    for (i = 0; i < mu.non; i++)
        if (mu.on[i].part != MU_DRUM && (pad || mu.on[i].part != P_PAD) && mu_rubs(note, mu.on[i].note) &&
            (mu.on[i].left < 0 || mu.on[i].left > (int32_t)(0.35f * FS)))
            return 0;
    for (i = 0; i < mu.nq; i++)
        if (mu.q[i].part != MU_DRUM && (pad || mu.q[i].part != P_PAD) && mu_rubs(note, mu.q[i].note))
            return 0;
    for (i = mu.sing.i; i < mu.sing.n; i++)      /* (the line being sung) */
        if (mu_rubs(note, mu.sing.note[i]))
            return 0;
    return 1;
}
/* the nearest note to want that fits and is clean, 0 when there is none within a fourth. len: how long it rings, in
 * seconds: if the chord changes before that, it had better fit the next one too, and rub against nothing of its pad */
static int32_t mu_fit(int32_t want, float len)
{
    uint32_t field = mu_field(), set = field;
    if ((float)mu_steps_left() * 15.0f / mu.tempo < len - 0.2f) {
        uint32_t pad = mu_turned(mu_chord(mu.next)->pad);
        set &= mu_turned(mu_chord(mu.next)->fits) & ~(mu_up(pad, 1) | mu_up(pad, 11));
    }
    for (;; set = field) {
        for (int32_t k = 0; k < 11; k++) {
            int32_t note = want + (k & 1 ? -(k + 1) / 2 : k / 2);
            if (mu_has(set, note) && mu_clean(note, 1))
                return note;
        }
        if (set == field)
            return 0;
    }
}
static int32_t mu_walk(int32_t note, int32_t steps, uint32_t set)    /* so many notes of the set up or down */
{
    int32_t d = steps < 0 ? -1 : 1;
    for (steps *= d; steps > 0;)
        steps -= mu_has(set, note += d);
    return note;
}
static int32_t mu_base(void) { return 48 + (int32_t)mu.root - (mu.root > 6u ? 12 : 0); }      /* the root near C3 */

/* the chord after this one: the next of the round, and with DRIFT now and then another that goes well between its
 * neighbours; home always comes when it is due. The bass stands on its root, or now and then stays on the home one */
static void mu_choose(void)
{
    const mu_env_t *e = &MU_ENV[mu.env];
    float drift = (float)mu.drift * 0.01f, sum = 0.0f, x;
    uint32_t len = 0, c, b, then;
    while (e->round[len][1])
        len++;
    mu.place = (uint8_t)((mu.place + 1u) % len);
    c = e->round[mu.place][0];
    b = e->round[mu.place][1];
    then = e->round[(mu.place + 1u) % len][0];
    if (c && mu_rnd() < 0.6f * drift) {
        for (uint32_t k = 0; k < MU_CHORDS; k++)
            sum += (float)(mu_chord(mu.chord)->to[k] * mu_chord(k)->to[then]);
        x = mu_rnd() * sum;
        for (uint32_t k = 0; k < MU_CHORDS && x > 0.0f; k++) {
            uint32_t w = (uint32_t)mu_chord(mu.chord)->to[k] * mu_chord(k)->to[then];
            x -= (float)w;
            c = w ? k : c;
        }
    }
    if (mu_rnd() < 0.5f * drift)
        b = mu_rnd() < 0.5f ? (b > 4u ? b - 2u : 4u) : (b < 8u ? b + 2u : 8u);
    mu.next = (uint8_t)c;
    mu.next_bars = (uint8_t)b;
    mu.next_low = mu_chord(c)->fits & 2u || mu_rnd() >= 0.3f * drift ? mu_chord(c)->bass : 0u;
}
/* so many bars from bar line b on, or one more: a chord ends where a cell of two bars ends */
static uint8_t mu_even(uint32_t bars, uint32_t b) { return (uint8_t)(bars + ((bars + b) & 1u)); }
static void mu_go_home(void)             /* the round from its beginning, here */
{
    mu.chord = mu.low = mu.place = 0;
    mu.bars_left = mu_even(MU_ENV[mu.env].round[0][1], mu.step / 16u);
    mu_choose();
}

/* ------------------------------------------------------------------- the pad --- */
static int32_t mu_bass_note(uint32_t low) { return 30 + (int32_t)((mu.root + low + 6u) % 12u); }     /* 30..41 */

/* for how many bars voice v of the pad has held its note */
static float mu_stood(uint32_t v)
{
    return mu.pad[v] ? (float)(mu.step - mu.since[mu.pad[v] - MU_PAD_LO]) * (1.0f / 16.0f) : 0.0f;
}
/* what it costs that one voice of the pad has the note low, another one high */
static float mu_sits(int32_t low, int32_t high)
{
    int32_t up = high - low;
    return up < 2 || mu_rubs(up, 0) ? 1000.0f : up % 12 == 0 ? 9.0f :        /* they rub; the same note twice; */
           up == 2 || (up < 5 && low < 53) ? 2.5f : 0.0f;                    /* thick */
}
/* the best way for the pad's n voices to sit on the chord there is now: near the notes in from, near their own places,
 * clean, nothing missing; and the note held the longest goes after some minutes. -> 0: there is none so near */
#define MU_WAYS 4u
static int mu_seats(const int32_t *from, uint32_t n, int32_t *to)
{
    const mu_env_t *e = &MU_ENV[mu.env];
    uint32_t set = mu_turned(mu_chord(mu.chord)->pad), must = mu_turned(mu_chord(mu.chord)->must);
    uint32_t way[5] = {0}, old = 0, v, w, i;
    int32_t opt[5][MU_WAYS], a[5];
    float own[5][MU_WAYS], cost[5] = {0}, best = 900.0f, least[6] = {0};     /* least: of the voices from here up */
    for (v = 1; v < n; v++)
        old = mu_stood(v) > mu_stood(old) ? v : old;
    for (v = n; v-- > 0;) {                  /* where each may go: the nearest of the chord's notes, the best first */
        float place = (float)e->pad_mid + ((float)v - 0.5f * (float)(n - 1u)) * (float)e->pad_wide;
        w = 0;
        for (int32_t k = 0; w < MU_WAYS; k++) {
            int32_t far = (k + 1) / 2, note = from[v] + (k & 1 ? -far : far);
            float c = (float)(far > 4 ? 2 * far - 4 : far) + 0.5f * fm_fabsf((float)note - place);
            if (k >= 24)                     /* (there are no more) */
                c = 1000.0f;
            else if (!mu_has(set, note) || note < MU_PAD_LO || note > MU_PAD_HI)
                continue;
            c += (mu_clean(note, 0) ? 0.0f : 7.0f) + 0.02f * (float)mu.drift * mu_rnd();
            c += note == mu.pad[old] ? fm_clampf(0.25f * (mu_stood(old) - 24.0f), 0.0f, 20.0f) : 0.0f;
            for (i = w++; i && own[v][i - 1u] > c; i--) {
                own[v][i] = own[v][i - 1u];
                opt[v][i] = opt[v][i - 1u];
            }
            own[v][i] = c;
            opt[v][i] = note;
        }
        least[v] = least[v + 1u] + own[v][0];
    }
    for (v = 0; v < n;) {                    /* (at last it goes back below 0) */
        float c = way[v] < MU_WAYS ? cost[v] + own[v][way[v]] : 1000.0f;
        if (c + least[v + 1u] >= best) {     /* too much, as all this voice has left: back to the one before */
            v--;
            continue;
        }
        a[v] = opt[v][way[v]++];
        for (w = 0; w < v; w++)
            c += mu_sits(a[w], a[v]);
        if (v + 1u < n) {
            if (c + least[v + 1u] < best) {  /* so far so good: the next voice */
                cost[++v] = c;
                way[v] = 0;
            }
            continue;
        }
        for (w = 0, i = must; w < n; w++)    /* i: what is missing */
            i &= ~(1u << a[w] % 12);
        c += (i ? 9.0f : 0.0f) + (i & (i - 1u) ? 9.0f : 0.0f);
        if (c < best) {
            best = c;
            memcpy(to, a, n * sizeof *to);
        }
    }
    return best < 900.0f;
}
static void mu_pad_voice(uint32_t v, int32_t note, float wait)
{
    mu_put(P_PAD, note, 0.46f + 0.0068f * (float)(note - MU_PAD_LO) + 0.06f * mu_rnd(), 0.0f, wait,
           14.0f * mu_habit(H_LATE, 700u + v), v);
}
/* the pad goes to the chord there is now. Its voices move one after the other, gap ticks apart, first those that would
 * rub */
static void mu_pad(float gap)
{
    const mu_env_t *e = &MU_ENV[mu.env];
    uint32_t n = 3u + (mu.notes >= 12u) + (mu.notes >= 85u), v, w, busy = 0;
    int32_t from[5], place[5], to[5];
    mu_drop(P_PAD, -1);
    for (v = n; v < mu.npad; v++) {          /* (fewer voices than before) */
        mu_let_go(0, P_PAD, mu.pad[v]);
        mu.pad[v] = 0;
    }
    mu.npad = (uint8_t)n;
    for (v = 0; v < n; v++)                  /* from low to high, which voice is which does not matter */
        for (w = v + 1u; w < n; w++)
            if (mu.pad[w] && mu.pad[w] < mu.pad[v]) {
                uint8_t low = mu.pad[w];
                mu.pad[w] = mu.pad[v];
                mu.pad[v] = low;
            }
    for (v = 0; v < n; v++) {
        place[v] = e->pad_mid + ((int32_t)(2u * v) - (int32_t)(n - 1u)) * e->pad_wide / 2;
        from[v] = mu.pad[v] ? mu.pad[v] : place[v];
    }
    if (!mu_seats(from, n, to) && !mu_seats(place, n, to))
        return;
    for (v = 0; v < n; v++)                  /* a voice that has one of the new notes keeps it */
        for (w = 0; w < n; w++)
            if (to[w] == mu.pad[v]) {
                to[w] = to[v];
                to[v] = mu.pad[v];
            }
    for (v = 0; v < n; v++) {
        busy |= (uint32_t)(to[v] != mu.pad[v]) << v;
        from[v] = mu.pad[v] ? from[v] : to[v];       /* (one that joins has no note to leave) */
    }
    for (float wait = 0.0f, by = 0.0f; busy; by = gap) {
        uint32_t first = 0, wrong = 0;
        float most = -1000.0f;
        for (v = 0; v < n; v++) {
            int fits = mu_has(mu_field(), from[v]);
            float s = mu_rnd() + (mu_rubs(from[v], mu_bass_note(mu.low)) ? 9.0f : 0.0f) + (fits ? 0.0f : 20.0f);
            wrong |= !fits;
            for (w = 0; w < n; w++)
                if (w != v) {                /* (what is in another's way goes before it) */
                    s += (mu_rubs(from[v], to[w]) ? 4.0f : 0.0f) - (mu_rubs(to[v], from[w]) ? 40.0f : 0.0f);
                    wrong |= (uint32_t)mu_rubs(from[v], from[w]);
                }
            if (busy >> v & 1u && s > most) {
                most = s;
                first = v;
            }
        }
        wait += wrong ? fm_minf(by, 9.0f) : by;      /* (what fits no more does not wait, nor what rubs) */
        mu_pad_voice(first, to[first], wait);
        from[first] = to[first];
        busy &= ~(1u << first);
    }
}
/* now and then, by itself: a voice of the pad goes up or down an octave, if there is room for it: of those that can,
 * the one that has stood still the longest. -> 0: not now */
static int mu_revoice(void)
{
    uint32_t who = 0, v, w;
    int32_t to = 0;
    for (v = 0; v < mu.nq; v++)
        if (mu.q[v].part == P_PAD)
            return 0;
    for (v = 0; v < mu.npad; v++) {
        int32_t note = mu.pad[v] + (mu.pad[v] < 59 ? 12 : -12);
        if (mu_stood(v) < 1.5f)              /* (a new chord has only just come) */
            return 0;
        for (w = 0; w < mu.npad; w++)
            if (w != v && mu_sits(note < mu.pad[w] ? note : mu.pad[w], note < mu.pad[w] ? mu.pad[w] : note) > 0.0f)
                break;
        if (w == mu.npad && mu_clean(note, 1) && (!to || mu_stood(v) > mu_stood(who))) {
            who = v;
            to = note;
        }
    }
    if (to)
        mu_pad_voice(who, to, 0.0f);
    return to != 0;
}

/* ------------------------------------------------------------- the loops --- */
/* loops for this seed. lead: units until the first of them is heard; the others follow, ever later */
static void mu_make_loops(uint32_t lead)
{
    static const uint8_t FIRST[MU_LOOPS] = {0, 3, 6, 10, 15, 21, 28};
    const mu_env_t *e = &MU_ENV[mu.env];
    uint32_t fits = e->chord[0].fits, h = (uint32_t)(mu_habit(H_LENS, 0) * 32.0f), now = mu.step + (mu.step & 1u);
    mu.turn = 0;
    for (uint32_t i = 0; i < MU_LOOPS; i++) {
        uint32_t len = e->len[(i * (1u + 2u * (h & 3u)) + (h >> 2)) & 7u], n, at = 0;
        int32_t note = 48 + e->place[i] + (int32_t)(mu_habit(H_HOME, i) * 5.0f) - 2;
        int swell = mu_habit(H_VEL, 100u + i) * 100.0f < (float)e->swells;
        while (!mu_has(fits, note))
            note--;
        for (uint32_t k = 0; k < i; k++)         /* (no two begin on the same note) */
            if (mu.loop[k].home[0] == note - 48) {
                note = mu_walk(note, 1, fits);
                k = ~0u;
            }
        n = e->more > 1u ? 2u + (mu_habit(H_NOTES, i) < 0.5f) : 1u + (mu_habit(H_NOTES, i) < 0.35f);
        for (uint32_t j = 0; j < n; j++) {
            float r = mu_habit(H_HOME, 50u + i * 4u + j);
            uint32_t from = 30u * j - 16u + (uint32_t)(28.0f * mu_habit(H_FROM, 200u + i * 4u + j));
            mu.loop[i].at[j] = (uint8_t)at;
            mu.loop[i].home[j] = (int8_t)(note - 48);
            mu.loop[i].stray[j] = 0;
            mu.loop[i].from[j] = (uint8_t)(j ? from : 0u);
            mu.loop[i].vel[j] = (uint8_t)(swell ? 18.0f + 13.0f * mu_habit(H_VEL, i * 4u + j)
                                                : (j ? 37.0f : 45.0f) + 20.0f * mu_habit(H_VEL, i * 4u + j));
            at += 2u + (uint32_t)(mu_habit(H_AT, i * 4u + j) * (float)(len / n - 2u) * 1.3f);
            note = mu_walk(note, r < 0.24f ? -1 : r < 0.5f ? -2 : r < 0.7f ? 1 : r < 0.9f ? 2 : 3, fits);
            note -= note > 78 ? 12 : 0;
            if (at + 2u > len)
                n = j + 1u;
        }
        mu.loop[i].n = (uint8_t)n;
        mu.loop[i].len = (uint8_t)len;
        at = lead + FIRST[i] + (i ? (uint32_t)(mu_habit(H_AT, 40u + i) * 2.9f) : 0u);
        mu.loop[i].start = now + at % len * e->unit;
        mu.loop[i].ask = !i && !lead;            /* (the first one at once) */
        mus_view.loop[i].note = (uint8_t)(mu_base() + mu.loop[i].home[0]);
        mus_view.loop[i].len = (float)(len * e->unit) * 0.25f;
    }
}
static uint32_t mu_loop_count(void) { return 2u + mu.notes * 5u / 100u; }
static uint32_t mu_loop_at(uint32_t k) { return (mu.turn + k) % MU_LOOPS; }      /* the k-th of those that play */
static int mu_loop_on(uint32_t i) { return (i + MU_LOOPS - mu.turn) % MU_LOOPS < mu_loop_count(); }

static void mu_loops(float wait)
{
    const mu_env_t *e = &MU_ENV[mu.env];
    float drift = (float)mu.drift * 0.01f;
    uint32_t now = 0;
    mu.purse = fm_minf(mu.purse + e->rate * 15.0f / mu.tempo, e->rate > 2.0f ? 2.5f : 1.6f);
    if (mu.step % e->unit)
        return;
    for (uint32_t i = 0; i < MU_LOOPS; i++) {
        uint32_t ask = mu.loop[i].ask && !(mu.step & 1u) && now < 2u;       /* (else at the next eighth) */
        uint32_t len = mu.loop[i].len, begun = (int32_t)(mu.step - mu.loop[i].start) >= 0, p, j, swell;
        float vel, ring = e->ring;
        int32_t note;
        if (!begun && !ask)
            continue;
        p = begun ? (mu.step - mu.loop[i].start) / e->unit % len : 0u;
        if (ask) {                           /* asked for: its first note, now. Its round goes on as it was; but if */
            mu.loop[i].ask = 0;              /* that has not begun, or has a note soon, it begins here */
            for (j = 0; j < mu.loop[i].n && (mu.loop[i].at[j] + len - p) % len > 4u; j++)
                ;
            if (!begun || j < mu.loop[i].n)
                mu.loop[i].start = mu.step;
            p = 0;
        }
        for (j = 0; j < mu.loop[i].n && mu.loop[i].at[j] != p; j++)
            ;
        if (j == mu.loop[i].n)
            continue;
        if (mu_rnd() < (mu.loop[i].stray[j] ? 0.65f : 0.4f * drift))     /* it strays to a neighbour, or comes home */
            mu.loop[i].stray[j] = mu.loop[i].stray[j] ? 0 : mu_rnd() < 0.5f ? -1 : 1;
        if (!mu_loop_on(i) || (float)mu.loop[i].from[j] > mu.wish || (!ask && (mu.purse < 1.0f || now > 1u)))
            continue;                        /* (never more than two at once, nor for long more than its rate) */
        swell = e->swells && mu.loop[i].vel[j] < 32u;
        if (swell)                           /* it swells for 0.8 of its length: two beats, or three */
            ring = (mu_habit(H_VEL, 60u + i) < 0.5f ? 2.0f : 3.0f) * 75.0f / mu.tempo;
        note = mu_walk(mu_base() + mu.loop[i].home[j], mu.loop[i].stray[j], mu_field());
        note = mu_fit(note < MU_PAD_LO ? MU_PAD_LO : note, ring);        /* (above the bass) */
        if (!note)
            continue;
        /* how hard: as it is meant, slowly a little more and less, and softer under the far voice */
        vel = 0.86f + 0.14f * fm_sin_turns((float)(mu.step % (128u + 32u * i)) / (float)(128u + 32u * i));
        vel *= (float)mu.loop[i].vel[j] * 0.01f * (0.95f + 0.1f * mu_rnd()) * (mu.sing.n ? 0.85f : 1.0f);
        vel = e->swells && !swell ? fm_maxf(vel, 0.36f) : vel;
        mu_put(P_LOOPS, note, vel, ring, wait, 14.0f * mu_habit(H_LATE, 300u + i * 4u + j) - 4.0f, i);
        mu.purse = fm_maxf(mu.purse - 1.0f, 0.0f);
        now++;
    }
}

/* -------------------------------------------------------------- the beat --- */
static uint32_t mu_weight(uint32_t drum, uint32_t s)     /* of the hit at step s of the two bars, 0: none */
{
    const char *cell = MU_ENV[mu.env].beat[drum];
    char c = cell[s];
    uint32_t all = 0, before = 0;
    if (c <= '9')
        return c >= '1' ? (uint32_t)(c - '0') : 0u;
    for (uint32_t i = 0; i < 32u; i++)
        if (cell[i] == c) {
            all++;
            before += i < s;
        }
    return mu.seat[drum][c - 'a'] % all == before ? 6u - (uint32_t)(c - 'a') / 2u : 0u;
}
static void mu_beat(float wait)
{
    uint32_t s = mu.step % 32u;
    float notes = fm_minf(mu.wish, mu.bars == 0 ? 8.0f : mu.bars == 1u ? 30.0f : 100.0f);    /* (it comes in slowly) */
    for (uint32_t d = NDRUMS; d-- > 0;) {            /* (the open hat before the closed one: never both) */
        uint32_t w = mu_weight(d, s), k = d * 32u + s;
        float from = (float)(9u - w) * 10.5f - 5.0f + 10.0f * mu_habit(H_FROM, k), vel;
        if (!w || (w < 9u && notes < from) || mu.had >> d & 1u || (d == D_HAT && mu.had >> D_OPEN & 1u))
            continue;
        if (w <= 6u && mu_rnd() < (d == D_OPEN || d == D_RIM ? 0.35f : 0.08f))      /* (not every time) */
            continue;
        vel = (float)MU_HARD[d][w] * 0.0001f * (float)MU_ENV[mu.env].beat_vel * (0.94f + 0.12f * mu_rnd());
        if (w < 9u)
            vel *= fm_minf(0.6f + (notes - from) * 0.04f, 1.0f);
        if (!mu.bars)
            vel *= 0.75f;
        mu_put(MU_DRUM, (int32_t)d, vel, 0.0f, wait,
               (float)MU_LATE[d][0] + (float)MU_LATE[d][1] * mu_habit(H_LATE, k), 0);
        mu.had |= 1u << d;
    }
    if (mu.beat_ask && !(mu.step & 1u)) {            /* just switched on: heard now, however few hits there are */
        if (!mu.had)
            mu_put(MU_DRUM, D_KICK, 0.45f, 0.0f, wait, 0.0f, 0);
        mu.beat_ask = 0;
    }
}

/* -------------------------------------------------------------- the bass --- */
static int mu_bass_has(char c)           /* this letter of the cell is played now */
{
    uint32_t k = (uint32_t)c - 'a';
    if (c < 'a')
        return c == 'R';
    if (c == 'n' && (mu.bars_left != 1u || mu.next_low == mu.low))
        return 0;
    return mu.wish > 22.0f + 26.0f * mu_habit(H_FROM, 400u + k) && mu_unit(mu_mix(mu.vary * 32u + k)) < 0.75f;
}
static void mu_bass(float wait)
{
    const char *cell = MU_ENV[mu.env].bass[(uint32_t)(mu_habit(H_CELL, 0) * 3.0f)];
    uint32_t s = mu.step % 32u, len, breath = 0, slide = 0;
    int32_t root = mu_bass_note(mu.low), note = root, k;
    char c = cell[s];
    if (mu.bass_ask && !(mu.step & 1u))
        c = 'R';                             /* asked for: the root, now */
    else if (!mu_bass_has(c) || mu.had >> NDRUMS)
        return;
    mu.bass_ask = 0;
    mu.had |= 1u << NDRUMS;
    if (c == 'f')
        note += root > 32 ? -5 : 7;
    else if (c == 's')
        note -= 2;
    else if (c == 'o')
        note += root > 37 ? -12 : root < 30 ? 12 : 0;
    else if (c == 'n')
        note = mu_bass_note(mu.next_low) + (mu_bass_note(mu.next_low) > root ? -2 : 2);
    for (k = 0; k < 4 && !(mu_has(mu_field(), note) && mu_clean(note, 1) && note >= 26 && note <= 41); k++)
        note += note > root ? -1 : 1;
    if (k == 4)
        note = root;
    for (len = 1; len < 64u; len++) {        /* to the next note, or the breath before it */
        char x = cell[(s + len) % 32u];
        if (x == '-') {
            breath = len;
        } else if (x != '.' && mu_bass_has(x)) {
            slide = !breath && ((c | 32) != 'r' || (x | 32) != 'r');     /* (to another note, not from root to root) */
            break;
        } else if (x != '.') {
            breath = 0;
        }
    }
    mu_put(P_BASS, note, (note == root ? 0.72f : 0.6f) * (0.95f + 0.1f * mu_rnd()),
           ((float)(breath ? breath : len) + (slide ? 0.25f : -0.2f)) * 15.0f / mu.tempo, wait,
           5.0f + 5.0f * mu_habit(H_LATE, 500u + s), 0);
}

/* -------------------------------------------------------- the far voice --- */
/* a line for the voice, if there is one that suits this moment. It begins so many semitones above what the bass stands
 * on, and ends before the chord does (now: it may be cut short). Half the time it is the one this environment is
 * fond of */
static void mu_sing(uint32_t begin, int now)
{
    const mu_env_t *e = &MU_ENV[mu.env];
    const int8_t (*line)[2] = MU_LINE[(uint32_t)((mu_rnd() < 0.5f ? mu_habit(H_LINE, 0) : mu_rnd()) * 8.0f)];
    int32_t first = e->low + 5, note, last = 0;
    uint32_t all = 0, n = 0, field = mu_field();
    first += (int32_t)((mu.root + mu.low + begin + 144u - (uint32_t)first) % 12u);
    first -= first > e->high ? 12 : 0;
    if (!mu_has(field, first) || !mu_clean(first, 1))
        return;
    for (uint32_t i = 0; i < 5u && line[i][1]; i++) {
        float eighths = mu.tempo * (1.0f / 30.0f);       /* in a second */
        float len = ((float)line[i][1] - 0.3f + 0.6f * mu_rnd()) * 0.44f * eighths;
        int32_t by = line[i][0];
        if (i && line[i][1] < 8 && mu_rnd() < 0.25f)     /* a turn of its own */
            by += mu_rnd() < 0.5f ? 1 : -1;
        note = mu_walk(first, by, field);
        for (uint32_t k = 0; k < 4u && !(mu_clean(note, 1) && note >= e->low && note <= e->high); k++)
            note = mu_walk(note, note < e->low || (by > 0 && note <= e->high) ? 1 : -1, field);
        if (!mu_clean(note, 1) || note < e->low || note > e->high)
            return;
        len = fm_maxf(len + 0.5f, 0.86f * eighths + 0.999f);         /* (a second at least) */
        if (note == last) {                  /* the same again: one note, as long as the longer of them */
            all -= mu.sing.eighths[--n];
            len = fm_maxf(len, (float)mu.sing.eighths[n]);
        }
        mu.sing.note[n] = (uint8_t)(last = note);
        mu.sing.eighths[n] = (uint8_t)len;
        all += mu.sing.eighths[n++];
    }
    if (n < 2u || (!now && all * 2u > mu_steps_left()))
        return;
    mu.sing.n = (uint8_t)n;
    mu.sing.i = 0;
    mu.sing.wait = 0;
}
static void mu_voice(float wait)
{
    static const uint8_t BEGIN[3] = {2, 5, 7};       /* the ninth, the fourth, the fifth */
    if (!mu.sing.n) {
        mu.sing.rest--;
        if (mu.step % 4u || mu.sing.rest > 0 ||
            (mu.sing.rest > -400 && mu.since_key < 5u * 44100u))     /* (it does not sing over the player) */
            return;
        for (uint32_t k = 0; k < (mu.sing.rest < -400 ? 16u : 4u) && !mu.sing.n; k++)      /* (asked for: anywhere) */
            mu_sing(k < 4u ? BEGIN[(uint32_t)(mu_rnd() * 3.0f)] : k % 12u, k > 3u);
        if (!mu.sing.n)
            return;
    }
    if (mu.sing.wait-- > 0)
        return;
    if (mu.sing.i == mu.sing.n || !mu_has(mu_field(), mu.sing.note[mu.sing.i])) {    /* sung: it rests, 25 s to 60 s */
        mu.sing.n = 0;                       /* (and then up to 10 s until a line suits the moment) */
        mu.sing.rest = (int32_t)((54.0f - 0.25f * (float)mu.notes) * (0.88f + 0.24f * mu_rnd()) * mu.tempo / 15.0f);
        return;
    }
    mu_put(P_VOICE, mu.sing.note[mu.sing.i], 0.56f + 0.12f * mu_rnd() - (mu.sing.i ? 0.0f : 0.06f),
           (float)mu.sing.eighths[mu.sing.i] * 30.0f / mu.tempo + 0.14f, wait,
           8.0f + 26.0f * mu_habit(H_LATE, 710u + mu.sing.i), 0);
    mu.sing.wait = mu.sing.eighths[mu.sing.i++] * 2 - 1;
}

/* ----------------------------------------------------- the player's notes --- */
/* how many ticks later the second sixteenth of a pair comes: up to a triplet */
static float mu_swing(uint32_t step) { return step & 1u ? set_frac(S_SWING) * 8.0f : 0.0f; }

static void mu_forget(uint32_t i)        /* the kept note i is gone */
{
    for (mu.nkept--; i < mu.nkept; i++)
        mu.kept[i] = mu.kept[i + 1u];
}
/* remember it: every four bars it comes round again. Its time is drawn towards the grid */
static void mu_keep(int32_t note, float vel)
{
    float t = (float)(mu.beats % 16u) * MU_BEAT + mu.t, off = 1000.0f;
    uint32_t i;
    for (uint32_t k = (uint32_t)t / 24u, last = k + 1u; k <= last; k++) {
        float d = (float)k * MU_STEP + mu_swing(k) - t;
        off = fm_fabsf(d) < fm_fabsf(off) ? d : off;
    }
    if (mu.nkept == MU_KEPT)                 /* the oldest goes */
        mu_forget(0);
    i = mu.nkept++;
    mu.kept[i].note = (uint8_t)note;
    mu.kept[i].vel = (uint8_t)(vel * 127.0f + 0.5f);
    mu.kept[i].tick = (uint16_t)((uint32_t)(t + 0.7f * off + 1536.5f) % 1536u);
    mu.kept[i].len = 8;
    mu.kept[i].soft = 0;
    mu.kept[i].last = mu.step;
    mu.kept_seq++;
}
static void mu_kept(float wait)
{
    for (uint32_t i = 0; i < mu.nkept; i++) {
        mu_kept_t *k = &mu.kept[i];
        uint32_t tick = k->tick + (uint32_t)MU_AHEAD;        /* (one that comes just before a step belongs to it) */
        float off = (float)(tick % 24u) - MU_AHEAD, len = (float)k->len * (1.0f / 16.0f);
        int32_t note;
        if (tick / 24u % 64u != mu.step % 64u || mu.step - k->last < 40u)
            continue;
        k->last = mu.step;
        k->soft = set_get(S_KEEP) ? 8u : (uint8_t)(k->soft + 5u);        /* 2.5 dB each time; kept: 4 dB once */
        mu.kept_seq++;
        if (k->soft > 36u) {                 /* after seven times it has become part of the place */
            mu_forget(i--);
            continue;
        }
        note = mu_fit(k->note, len + off * 0.625f / mu.tempo);
        if (note > 0 && note < 128)
            mu_put(P_KEPT, note, (float)k->vel * (1.0f / 127.0f) * fm_db2lin(-0.5f * (float)k->soft), len,
                   wait + off, 0.0f, 0);
    }
}
static float mu_pulse_len(void) { return 40.0f / MU_BEAT * 60.0f / mu.tempo; }
static void mu_pulse(uint32_t step, float wait)      /* the keys held play again */
{
    uint32_t hard = MU_PULSE[step % 16u];
    if (!set_get(S_PULSE) || !hard)
        return;
    mu_drop(P_KEYS, -1);                     /* (some of the last ones wait when a sender's song has just jumped) */
    for (uint32_t i = 0; i < mu.nheld; i++)
        if (mu.held[i].age > (uint32_t)(0.12f * FS))         /* (not right after the key itself) */
            mu_put(P_KEYS, mu.held[i].note, mu.held[i].vel * (float)hard * 0.01f * (0.95f + 0.1f * mu_rnd()),
                   mu_pulse_len(), wait, 3.0f + 7.0f * mu_habit(H_LATE, 600u + step % 16u) + 4.0f * (float)(i & 3u),
                   mu.held[i].panel);
}
static void mu_key_up(uint32_t i)        /* the held key i is let go */
{
    uint32_t note = mu.held[i].note, len = mu.held[i].age / (44100u / 16u);
    len = len < 4u ? 4u : len > 64u ? 64u : len;
    mu_drop(P_KEYS, (int32_t)note);
    mu_let_go(0, P_KEYS, note);
    for (uint32_t k = 0; k < mu.nkept; k++)
        if (mu.kept[k].note == note && mu.kept[k].last == mu.held[i].step && mu.kept[k].len != len) {
            mu.kept[k].len = (uint8_t)len;
            mus_view.kept_new[0]++;
        }
    for (mu.nheld--; i < mu.nheld; i++)
        mu.held[i] = mu.held[i + 1u];
}
static void mu_key(int32_t note, float vel, int on, int panel)
{
    uint32_t i;
    if (note < 0 || note > 127)
        return;
    for (i = 0; i < mu.nheld && mu.held[i].note != note; i++)
        ;
    if (i < mu.nheld)                        /* (pressed again: then first let go) */
        mu_key_up(i);
    if (!on)
        return;
    if (mu.nheld == MU_HELD)                 /* (a pedal can hold any number: the oldest makes room) */
        mu_key_up(0);
    mu.since_key = 0;
    mu_sound(0, P_KEYS, (uint32_t)note, vel, set_get(S_PULSE) ? mu_pulse_len() : 0.0f, panel);
    if (mus_view.playing) {
        mu_keep(note, vel);
        mus_view.kept_new[0]++;
    } else if (!mu.nheld) {                  /* stopped: the repeats begin with this key */
        mu.pulse_t = 0.0f;
        mu.pulse_step = 1;
    }
    i = mu.nheld++;
    mu.held[i].note = (uint8_t)note;
    mu.held[i].panel = (uint8_t)panel;
    mu.held[i].vel = vel;
    mu.held[i].step = mu.step;
    mu.held[i].age = 0;
}

/* ------------------------------------------------------------ a note's time --- */
static void mu_fire(uint32_t at, uint32_t i)
{
    uint32_t part = mu.q[i].part, note = mu.q[i].note, who = mu.q[i].who;
    float vel = mu.q[i].vel;
    switch (part) {
    case MU_DRUM:
        snd_drum(at, note, vel);
        mus_view.drum_vel[note] = vel;
        mus_view.drum_hits[note]++;
        if (mu_sends(MU_DRUM))
            mu_note(MU_DRUM, MU_GM[note], vel, (int32_t)(0.09f * FS), 0);
        return;
    case P_PAD:
        if (mu.pad[who])
            mu_let_go(at, P_PAD, mu.pad[who]);
        mu.pad[who] = (uint8_t)note;
        mu.since[note - MU_PAD_LO] = mu.step;
        mus_view.pad_moves++;
        break;
    case P_BASS:
        if (note == mus_view.bass_note)      /* (the same again is struck again; another one, it slides there) */
            mu_let_go(at, P_BASS, note);
        break;
    case P_LOOPS:
        mus_view.loop[who].note = (uint8_t)note;
        mus_view.loop[who].vel = vel;
        mus_view.loop[who].hits++;
        break;
    case P_VOICE:
        mus_view.voice_note = (uint8_t)note;
        mus_view.voice_hits++;
        break;
    case P_KEPT:
        mus_view.kept_note = (uint8_t)note;
        mus_view.kept_vel = vel;
        mus_view.kept_hits++;
        break;
    default:                                 /* a key repeating */
        mu_let_go(at, P_KEYS, note);
        if (mus_view.playing) {
            mu_keep((int32_t)note, vel);
            mus_view.kept_new[1]++;
        }
        break;
    }
    mu_sound(at, part, note, vel, mu.q[i].len, part == P_KEYS && who);
    if (part == P_BASS) {
        if (note != mus_view.bass_note)
            mu_let_go(at, P_BASS, mus_view.bass_note);
        mus_view.bass_note = (uint8_t)note;
        mus_view.bass_hits++;
    }
}

/* -------------------------------------------------------------- a bar line --- */
static void mu_wander(void)              /* one hit of the beat moves to another of its places */
{
    for (uint32_t k = 0; k < 12u; k++) {
        uint32_t d = (uint32_t)(mu_rnd() * (float)NDRUMS), s = (uint32_t)(mu_rnd() * 32.0f);
        char c = MU_ENV[mu.env].beat[d][s];
        if (c >= 'a') {
            mu.seat[d][c - 'a']++;
            return;
        }
    }
}
static void mu_bar(void)
{
    if (mu.bars < 2u)
        mu.bars++;
    if (mu.bars_left % 4u == 1u)             /* (with each chord, and four bars before the next) */
        mu.vary = (uint8_t)(mu_rnd() * 255.0f);
    if (!--mu.bars_left) {
        mu.chord = mu.next;
        mu.low = mu.next_low;
        mu.bars_left = mu_even(mu.next_bars, mu.step / 16u);
        mu_choose();
        mu_pad((float)MU_ENV[mu.env].pad_gap * MU_STEP);
    } else if (!mu.sing.n && !--mu.move_voice) {     /* (not under the far voice) */
        mu.move_voice = mu_revoice() ? (uint8_t)(24.0f + 32.0f * mu_rnd()) : 1u;
    }
    if (!--mu.move_hit) {
        mu.move_hit = (uint8_t)(32u - mu.drift / 6u);
        if (mu.drift)
            mu_wander();
    }
    if (!--mu.move_loop) {                   /* a loop steps back and another one comes */
        mu.move_loop = (uint8_t)((36.0f - 0.2f * (float)mu.drift) * (0.75f + 0.5f * mu_rnd()));
        if (mu.drift && !mu.loop[mu.turn].ask)       /* (one just asked for stays) */
            mu.turn = (uint8_t)mu_loop_at(1);
    }
}

/* ------------------------------------------------------------- start and stop --- */
static int mu_clock_out(void) { return set_get(S_MIDI_CLOCK) && !mu_ck.on; }
static void mu_make(uint32_t lead)       /* this environment's loops, beat and bass, from its seed */
{
    mu.seed = mu_ask.seed[mu.env];
    for (uint32_t k = 0; k < sizeof mu.seat; k++)
        mu.seat[k / 8u][k % 8u] = (uint8_t)(mu_habit(H_SEAT, k) * 240.0f);
    mu_make_loops(lead);
    mu.bass_ask = 1;
}
static void mu_pad_new(void)             /* the pad lets go and begins anew */
{
    mu_end(P_PAD);
    memset(mu.pad, 0, sizeof mu.pad);
    mu_pad(5.0f);
}
static void mu_hush(void)                /* the notes of the old harmony end, but for the pad's */
{
    mu_end(P_BASS);
    mu_end(P_LOOPS);
    mu_end(P_VOICE);
    mu_end(P_KEPT);
    mu.sing.n = 0;
}
static void mu_enter(uint32_t lead)      /* the environment the settings say, from here: its harmony from home */
{
    mu.env = (uint8_t)set_get(S_ENV);
    mu.root = (uint8_t)set_get(S_ROOT);
    mu.notes = (uint8_t)set_get(S_NOTES);
    mu.drift = (uint8_t)set_get(S_DRIFT);
    for (uint32_t i = 0; i < NLAYERS; i++)
        mu.layer[i] = (uint8_t)set_get(S_BEAT + i);
    mu_go_home();
    mu_make(lead);
    mu_hush();
    mu.sing.rest = (int32_t)((9.0f + 9.0f * mu_rnd()) * mu.tempo / 15.0f);
    mu.purse = 1.5f;
    mu.move_hit = 24;
    mu.move_voice = 26;
    mu.move_loop = 20;
    if (mus_view.playing)
        mu_pad_new();
}
static void mu_placed(float wait)        /* what has its place in a song, and is not there yet */
{
    mu_kept(wait);
    wait += mu_swing(mu.step);
    mu_beat(wait);
    mu_bass(wait);
}
/* it plays from here: ticks after a song's beginning, and a part of one. on: it goes on as it was, else from home */
static void mu_start(uint32_t tick, float part, int on)
{
    uint32_t step = (tick + 20u) / 24u, was = on && mus_view.playing, by, again;     /* (one just gone is played too) */
    float wait = (float)(int32_t)(24u * step - tick) - part;
    /* when a song in a cycle jumps, the step to come has been worked out already, as the next one of the old place */
    again = was && fm_fabsf((float)(int32_t)(mu.step - 1u - 4u * mu.beats) * MU_STEP - mu.t - wait) < 4.0f;
    by = step + again - mu.step;
    mu.beats = tick / 96u;
    mu.t = (float)(tick % 96u) + part;
    mu.lost = 0.0f;
    mu.tick24 = (tick % 96u + 3u) / 4u;
    mu.step = step;
    mu.begun &= was;
    mus_view.playing = 1;
    snd.run = 1.0f;
    if (mu_clock_out())
        mu_realtime(on ? 0xFBu : 0xFAu);
    for (uint32_t i = 0; i < mu.nkept; i++)
        mu.kept[i].last = on ? mu.kept[i].last + by : mu.step - 64u;
    if (on) {
        for (uint32_t i = 0; i < MU_LOOPS; i++)
            mu.loop[i].start += by & ~1u;
        for (uint32_t i = 0; i <= MU_PAD_HI - MU_PAD_LO; i++)
            mu.since[i] += by;
        for (uint32_t i = 0; i < mu.nheld; i++)
            mu.held[i].step += by;
        if (!was) {
            mu.bars_left = mu_even(mu.bars_left, step / 16u);
            mu_pad_new();
            mu.bass_ask = 1;
        }
        if (again) {                         /* (but what is only at this place comes now) */
            if (step % 16u == 0 && by % 16u)
                mu_bar();
            mu_placed(wait);
            mu.step++;
        }
        return;
    }
    mu.bars = 0;
    mu.nq = 0;
    mu_enter(MU_ENV[set_get(S_ENV)].unit == 1u ? 5u : 2u);
}
static void mu_stop(void)
{
    mus_view.playing = 0;
    snd.run = 0.0f;
    mu_hush();
    mu_end(P_PAD);
    mu_end(MU_DRUM);
    memset(mu.pad, 0, sizeof mu.pad);
    mu.npad = 0;
    if (mu_clock_out())
        mu_realtime(0xFCu);
}

/* ----------------------------------------------------------------- a step --- */
static void mu_step(void)
{
    float wait = (float)(int32_t)(mu.step - 4u * mu.beats) * MU_STEP - mu.t;
    if (mu.step % 16u == 0 && mu.begun)
        mu_bar();
    mu.begun = 1;
    if (mu.step % 4u == 0 && mu.env != set_get(S_ENV))
        mu_enter(0);
    if (mu.fresh != mu_ask.fresh && !(mu.step & 1u)) {       /* new ones: a loop at once, beat and bass from here */
        mu.fresh = mu_ask.fresh;
        mu_make(0);
    }
    mu.had = 0;
    mu_placed(wait);
    wait += mu_swing(mu.step);
    mu_loops(wait);
    mu_voice(wait);
    mu_pulse(mu.step, wait);
    mu.step++;
}

/* --------------------------------------------- what the player does, answered --- */
static void mu_answer(void)
{
    uint32_t notes = (uint32_t)set_get(S_NOTES), drift = (uint32_t)set_get(S_DRIFT), was = mu_loop_count(), i;
    int playing = mus_view.playing;
    if (mu.env != set_get(S_ENV)) {          /* another place: from the next beat */
        if (!playing)
            mu_enter(0);
        return;
    }
    if (mu.root != set_get(S_ROOT)) {
        mu.root = (uint8_t)set_get(S_ROOT);
        if (playing) {
            mu_hush();
            mu.sing.rest = 16;
            mu_pad(9.0f);
            mu.bass_ask = 1;
        }
    }
    if (mu.notes != notes) {
        int more = notes > mu.notes;
        mu.notes = (uint8_t)notes;
        if (playing && more)                 /* the loop that joins is heard, or else one of the others */
            mu.loop[mu_loop_at(mu_loop_count() > was ? was : mu.step / 2u % was)].ask = 1;
        if (playing && mu.npad != 3u + (notes >= 12u) + (notes >= 85u))
            mu_pad(12.0f);
    }
    if (mu.drift != drift) {
        mu.drift = (uint8_t)drift;
        for (i = 0; i < MU_TIDES && mu.tide_fast < 2.0f; i++)        /* (once for a turn, not at each click of it) */
            mu.tide[i] = ((i ^ mu.beats) & 1u ? 1.5f : -1.5f) * (0.6f + 0.4f * mu_rnd());
        mu.tide_fast = 3.0f;
        for (i = 0; i < MU_LOOPS * 4u; i++)
            mu.loop[i / 4u].stray[i % 4u] = (int8_t)(mu_rnd() * 100.0f < (float)drift ? (mu_rnd() < 0.5f ? -1 : 1) : 0);
        if (playing)
            mu.loop[mu_loop_at(mu.step / 2u % was)].ask = 1;
    }
    for (i = 0; i < NLAYERS; i++) {          /* a layer switched on is heard at once */
        int on = set_get(S_BEAT + i), new = playing && on && !mu.layer[i];
        mu.layer[i] = (uint8_t)on;
        if (!new)
            continue;
        if (i == L_BEAT)
            mu.beat_ask = 1;
        if (i == L_BASS)
            mu.bass_ask = 1;
        if (i == L_LOOPS)
            mu.loop[mu_loop_at(0)].ask = mu.loop[mu_loop_at(1)].ask = 1;
        if (i == L_VOICE) {
            mu.sing.n = 0;
            mu.sing.rest = -1000;
        }
        for (uint32_t v = 0; i == L_PAD && v < mu.npad; v++)
            if (mu.pad[v]) {
                mu_let_go(0, P_PAD, mu.pad[v]);
                mu_sound(0, P_PAD, mu.pad[v], 0.5f, 0.0f, 0);
            }
    }
}

/* ------------------------------------------------------------------- tides --- */
/* each layer's level goes a few dB up and down over half a minute or so, all of them together staying where they are;
 * so do the tone and the number of notes. After DRIFT is turned they move faster for a moment, to be heard */
static void mu_tides(float dt)
{
    static const float SPREAD[MU_TIDES] = {2.5f, 1.5f, 2.0f, 3.0f, 3.0f, 2.0f, 0.045f, 8.0f};
    float to[MU_TIDES], step;
    mu.tide_wait += dt;
    if (mu.tide_wait < 0.09f)
        return;
    dt = mu.tide_wait;
    mu.tide_wait = 0.0f;
    mu.tide_fast = fm_maxf(mu.tide_fast - dt, 0.0f);
    step = fm_sqrtf(dt * 2.0f / 30.0f) * 1.73f;
    for (uint32_t i = 0; i < MU_TIDES; i++) {
        mu.tide[i] += (mu_rnd() * 2.0f - 1.0f) * step - mu.tide[i] * dt * (1.0f / 30.0f);
        to[i] = 1.25f * SPREAD[i] * mu.tide[i];
    }
    for (uint32_t k = 0; k < 3u; k++) {      /* what the layers have in common taken away, each within its limits */
        float all = 0.0f;
        for (uint32_t i = 0; i < NLAYERS; i++)
            all += to[i] * (1.0f / (float)NLAYERS);
        for (uint32_t i = 0; i < MU_TIDES; i++)
            to[i] = fm_clampf(to[i] - (i < NLAYERS ? all : 0.0f), -2.2f * SPREAD[i], 2.2f * SPREAD[i]);
    }
    for (uint32_t i = 0; i < MU_TIDES; i++) {
        float most = dt * (mu.tide_fast > 0.0f ? 2.5f : 0.34f) * (i < NLAYERS ? 1.0f : SPREAD[i] * 0.4f);
        float by = (float)mu.drift * 0.01f * to[i] - mu.level[i];
        by *= mu.tide_fast > 0.0f ? 1.0f : dt * (1.0f / 10.0f);
        mu.level[i] += fm_clampf(by, -most, most);
        if (!mu.drift && fm_fabsf(mu.level[i]) < 0.002f)
            mu.level[i] = 0.0f;
        if (i < NLAYERS)
            snd.tide[i] = mu.level[i] == 0.0f ? 1.0f : fm_db2lin(mu.level[i]);
    }
    snd.tide_tone = mu.level[NLAYERS];
}

/* --------------------------------------------------------------- the clock --- */
#define MU_CK_MOST 72u                   /* clocks the line goes through */
#define MU_FAST 103.0f                   /* a sender's tempo above TEMPO's own range is played at half time, */
#define MU_SLOW 38.5f                    /* and one below it at double time */
static float mu_ck_tempo(void) { return 0.625f * FS * (float)mu_ck.worth / mu_ck.per; }
static float mu_ck_since(void) { return -(float)mu_ck.worth * mu_ck.t / mu_ck.per; }     /* ticks since the last one */
static void mu_join(int on)                  /* it plays from where the sender's song is */
{
    float since = fm_maxf(mu_ck_since(), 0.0f);
    mu_start(mu_ck.count * mu_ck.worth + (uint32_t)since, since - fm_floorf(since), on);
}
static void mus_midi_clock(void)
{
    int sure;
    float seen = -0.5f * (float)mu.n, all, r, by, most, bpm;     /* (it came some time during the last block) */
    if (mu_ck.on) {
        mu_ck.n += mu_ck.n < MU_CK_MOST;
        mu_ck.m++;
        if (mu_ck.arm % 3u) {                /* a song need not begin in time with the clocks before it: its place is */
            mu_ck.t = seen - mu_ck.per;      /* looked for anew, from this one on; the tempo is known */
            mu_ck.off = mu_ck.miss = 0.0f;
            mu_ck.m = 0;
        }
        r = seen - mu_ck.t - mu_ck.per;
        if (mu_ck.n > 4u)                    /* (a computer's buffers or a radio link bring them in bunches) */
            mu_ck.rough = fm_maxf(mu_ck.rough * 0.998f, fm_fabsf(r - mu_ck.miss));
        most = fm_maxf(0.005f * FS, 0.8f * mu_ck.rough);     /* further off than this is no chance any more */
        mu_ck.off += (r - mu_ck.off) * 0.25f;
        if (mu_ck.n > 11u && fm_fabsf(mu_ck.off) > most) {   /* all of them off the same way: another tempo */
            mu_ck.n = 5;
            mu_ck.off = mu_ck.rough = 0.0f;
        }
        all = (float)((mu_ck.n + 1u) * (mu_ck.n + 2u));      /* (the best line through n + 1 of them) */
        by = r * fm_clampf((float)(4u * mu_ck.n + 2u) / all, 1.0f / (float)(mu_ck.m + 1u), 1.0f);
        mu_ck.miss = r - by;
        mu_ck.t += mu_ck.per + by;
        mu_ck.per = fm_clampf(mu_ck.per + r * 6.0f / all, FS * 2.5f / 300.0f, FS * 2.5f / 20.0f);
        bpm = 2.5f * FS / mu_ck.per;
        sure = mu_ck.n > 23u && (float)mu_ck.n * mu_ck.per > 40.0f * mu_ck.rough;
        if ((mu_ck.chose > 0.0f ? sure : mu_ck.n > 3u) && fm_fabsf(bpm - mu_ck.chose) > 0.08f * mu_ck.chose) {
            mu_ck.worth = 4;                 /* fast: half time, a beat for two of the sender's; slow: double time. */
            while (mu_ck_tempo() > MU_FAST)  /* Chosen for good when its tempo is certain, until it clearly changes */
                mu_ck.worth /= 2u;
            while (mu_ck_tempo() < MU_SLOW)
                mu_ck.worth *= 2u;
            mu_ck.chose = sure ? bpm : 0.0f;
        }
    } else {
        mu_ck.on = 1;
        mu_ck.worth = 4;
        mu_ck.n = mu_ck.m = 0;
        mu_ck.off = mu_ck.miss = mu_ck.rough = mu_ck.chose = 0.0f;
        mu_ck.per = FS * 2.5f / mu.tempo;
        mu_ck.t = seen;
    }
    mu_ck.quiet = 0;
    mu_ck.count += mu_ck.song || mu_ck.arm;
    if (mu_ck.arm) {
        mu_ck.song = 1;
        if (mu_ck.arm < 3u || mus_view.playing)      /* (stopped by hand, it does not begin because the song jumps) */
            mu_join(mu_ck.arm > 1u);
        mu_ck.arm = 0;
    }
}
static void mu_ck_arm(uint8_t what)          /* (a song that runs, or ran until just now, can only jump) */
{
    mu_ck.arm = mu_ck.song || mu_ck.halt ? 3 : what;
    mu_ck.armed = mu_ck.halt = 0;
}
static void mus_midi_start(void)
{
    mu_ck_arm(1);
    mu_ck.count = ~0u;                       /* (the next clock is 0) */
}
static void mus_midi_continue(void) { mu_ck_arm(2); }
static void mus_midi_stop(void)
{
    if (mu_ck.song)                          /* (a song in a cycle: Stop, and Continue or Start within 20 ms) */
        mu_ck.halt = (uint32_t)(0.02f * FS);
    else if (mus_view.playing)
        mu_stop();
    mu_ck.arm = mu_ck.song = 0;
}
static void mus_midi_song(uint32_t sixteenths)
{
    mu_ck.count = sixteenths * 6u - 1u;      /* (the next clock is there) */
    if (mu_ck.song)
        mu_ck_arm(3);
}

/* the tempo now; -> how far the n frames of this block go, in ticks */
static float mu_time(uint32_t n)
{
    float dt = (float)n * (1.0f / FS), to = (float)set_get(S_TEMPO), go;
    if (mu_ck.on && (mu_ck.quiet += n) > (uint32_t)(0.6f * FS)) {        /* it has stopped coming: slowly back */
        mu_ck.on = mu_ck.song = 0;
        mu.glide = 4.0f;
    }
    if (mu_ck.arm && !mu_ck.on && (mu_ck.armed += n) > (uint32_t)(0.3f * FS)) {      /* a start, but no clock */
        if (mu_ck.arm < 3u)
            mu_start((mu_ck.count + 1u) * 4u, 0.0f, mu_ck.arm > 1u);
        mu_ck.arm = 0;
    }
    if (mu_ck.halt && !(mu_ck.halt -= mu_ck.halt < n ? mu_ck.halt : n) && mus_view.playing)
        mu_stop();
    if (mu_ck.on) {
        to = mu_ck.n > 3u ? fm_clampf(mu_ck_tempo(), MU_SLOW / 1.1f, MU_FAST * 1.1f) : mu.tempo;
        mu.glide = fm_minf(mu.glide, 0.1f);
        mu.own_tempo = (uint8_t)set_get(S_TEMPO);
    } else if (mu.own_tempo != set_get(S_TEMPO)) {
        mu.own_tempo = (uint8_t)set_get(S_TEMPO);
        mu.glide = 0.15f;
    }
    mu.tempo += (to - mu.tempo) * (mu.glide > dt ? dt / mu.glide : 1.0f);
    mu.glide = fm_maxf(mu.glide - dt, 0.0f);
    go = dt * mu.tempo * (MU_BEAT / 60.0f);
    if (mu_ck.song && !mu_ck.arm && mus_view.playing) {      /* its place too: what is missing, in a quarter second */
        float off = (float)(int32_t)(mu_ck.count * mu_ck.worth - 96u * mu.beats) - mu.t + mu_ck_since();
        if (fm_fabsf(off) > 40.0f)
            mu_join(1);
        else
            go += fm_clampf(off * dt * 4.0f, -0.4f * go, 0.4f * go);
    }
    mu_ck.t -= (float)n;
    return go;
}

/* --------------------------------------------------------------- a block --- */
static void mu_view(void)
{
    uint32_t unit = MU_ENV[mu.env].unit;
    mus_view.follows = mu_ck.on;
    mus_view.tempo = mu.tempo;
    mus_view.beats = mu.beats;
    mus_view.beat = mu.t * (1.0f / MU_BEAT);
    mus_view.root = mu.root;
    mus_view.chord = mus_view.playing ? mu.chord : 0u;
    mus_view.field = mu_field();
    mus_view.kept = (uint8_t)mu.nkept;
    mus_view.pad_notes = mu.npad;
    for (uint32_t v = 0; v < 5u; v++)
        mus_view.pad_note[v] = mu.pad[v];
    for (uint32_t i = 0; i < MU_LOOPS; i++) {
        uint32_t len = mu.loop[i].len * unit, p = (4u * mu.beats - mu.loop[i].start + 64u * len) % len;
        float x = ((float)p + mu.t * (1.0f / MU_STEP)) / (float)len;
        mus_view.loop[i].on = (uint8_t)mu_loop_on(i);
        if (mus_view.playing)
            mus_view.loop[i].phase = x < 1.0f ? x : x - 1.0f;
    }
    snd.beat = 60.0f / mu.tempo;
}
static void mu_wishes(void)              /* what the main loop asks for */
{
    uint32_t play = mu_ask.play, i;
    if (mu.load != mu_ask.load) {            /* saved notes to take over */
        mu.load = mu_ask.load;
        memcpy(mu.kept, mu_ask.kept, sizeof mu.kept);
        mu.nkept = mu_ask.nkept;
        for (i = 0; i < mu.nkept; i++)
            mu.kept[i].last = mu.step - 64u;
        mu.kept_seq++;
    }
    if (mu.home != mu_ask.home) {            /* the player's notes melt away; with the next bar the harmony is home */
        mu.home = mu_ask.home;
        mu.nkept = 0;
        mu.kept_seq++;
        mu_end(P_KEPT);
        mu.next = mu.next_low = mu.place = 0;
        mu.next_bars = MU_ENV[mu.env].round[0][1];
        mu.bars_left = 1;
    }
    if (play != mu.play) {
        mu.play = play;
        if (!(play & 1u) && mus_view.playing)
            mu_stop();
        else if ((play & 1u) && !mus_view.playing && mu_ck.song)
            mu_join(0);
        else if ((play & 1u) && !mus_view.playing)
            mu_start(0, 0.0f, 0);
    }
    if (!mus_view.playing && mu.fresh != mu_ask.fresh) {     /* (stopped: there when it starts) */
        mu.fresh = mu_ask.fresh;
        mu_enter(0);
    }
    while (mu.keys != mu_ask.keys) {
        uint32_t k = mu_ask.key[mu.keys++ % 32u];
        mu_key((int32_t)(k & 127u), (float)(k >> 8 & 127u) * (1.0f / 127.0f), (int)(k >> 16), 1);
    }
}
static void mus_block(uint32_t n)
{
    float go, per, t;                    /* ticks this block goes on, frames a tick takes */
    uint32_t i;
    mu.n = n;
    mu.rng += n;                             /* (so when PLAY is pressed matters: no two evenings are the same) */
    mu.since_key += mu.since_key < 0x7FFFFFFFu ? n : 0u;
    mu_wishes();
    mu_answer();
    for (i = 0; i < mu.nheld; i++)
        mu.held[i].age += n;
    go = mu_time(n);
    for (; (float)mu.tick24 * 4.0f < mu.t + go; mu.tick24++)
        if (mu_clock_out())
            mu_realtime(0xF8u);
    if (mus_view.playing) {
        mu.wish = fm_maxf((float)mu.notes + mu.level[NLAYERS + 1u], 0.0f);
        while ((float)(int32_t)(mu.step - 4u * mu.beats) * MU_STEP - MU_AHEAD < mu.t + go)
            mu_step();
    } else if (mu.nheld) {
        for (; (float)mu.pulse_step * MU_STEP - MU_AHEAD < mu.pulse_t + go; mu.pulse_step++)
            mu_pulse(mu.pulse_step, (float)mu.pulse_step * MU_STEP - mu.pulse_t + mu_swing(mu.pulse_step));
        mu.pulse_t += go;
        if (mu.pulse_step > 16u) {           /* (a bar on: small numbers, so that it is right for hours) */
            mu.pulse_step -= 16u;
            mu.pulse_t -= 16.0f * MU_STEP;
        }
    }
    per = (float)n / go;
    for (i = mu.nq; i-- > 0;) {              /* what is due in this block goes out, at its frame */
        float at = mu.q[i].wait * per + mu.q[i].late;
        if (at < (float)n) {
            mu_fire(at > 0.0f ? (uint32_t)at : 0u, i);
            mu.q[i] = mu.q[--mu.nq];
        } else {
            mu.q[i].wait -= go;
        }
    }
    for (i = mu.non; i-- > 0;) {             /* what sounds goes on, or has ended */
        if (mu.on[i].left >= 0 && (mu.on[i].left -= (int32_t)n) <= 0)
            mu_gone(i);
        else if (mu.on[i].sent && !mu_sends(mu.on[i].part))
            mu_midi_off(i);
        else if (!mu.on[i].sent && mu.on[i].part == P_PAD)
            mu_midi_on(i, 0.5f);
    }
    go -= mu.lost;                           /* (so that it is right for hours) */
    t = mu.t + go;
    mu.lost = (t - mu.t) - go;
    mu.t = t;
    if (mu.t >= MU_BEAT) {
        mu.t -= MU_BEAT;
        mu.tick24 -= 24u;
        mu.beats++;
    }
    mu_tides((float)n * (1.0f / FS));
    mu_view();
}

/* ------------------------------------------------------------ the main loop --- */
static void mus_init(uint32_t seed)
{
    memset(&mu, 0, sizeof mu);
    memset(&mu_ck, 0, sizeof mu_ck);
    memset(&mu_ask, 0, sizeof mu_ask);
    memset((void *)&mus_view, 0, sizeof mus_view);
    mu_ck.count = ~0u;                       /* (a sender's first clock is its song's first, also after Continue) */
    mu_ask.first = seed;
    mu.rng = seed;
    mu.own_tempo = (uint8_t)set_get(S_TEMPO);
    mu.tempo = (float)mu.own_tempo;
    mu.since_key = 0x7FFFFFFFu;
    for (uint32_t i = 0; i < NLAYERS; i++)
        snd.tide[i] = 1.0f;
    snd.tide_tone = snd.run = 0.0f;
    mus_restore(0, 0);
    mu_enter(0);
    mu_view();
}
static uint32_t mu_first_seed(uint32_t env)      /* the one an environment has when new */
{
    static const uint32_t FIRST[ENVS] = {6, 261, 147};        /* (chosen by hand from hundreds) */
    return mu_mix(mu_ask.first + FIRST[env]);
}
static uint32_t mus_seed(uint32_t env)   /* the seed it has now: 0 its first */
{
    uint32_t seed = mu_ask.seed[env];
    return seed == mu_first_seed(env) ? 0u : seed;
}
static void mus_play(int on) { mu_ask.play = (mu_ask.play & ~1u) + 2u + (uint32_t)(on != 0); }
static void mus_new(uint32_t seed)
{
    mu_ask.seed[set_get(S_ENV)] = seed;
    mu_ask.fresh++;
}
static void mus_home(void)
{
    mus_new(mu_first_seed((uint32_t)set_get(S_ENV)));
    mu_ask.home++;
}
static void mus_key(int32_t note, float vel, int on)
{
    uint32_t w = mu_ask.keys;
    if (note < 0 || note > 127 || w - mu.keys >= (on ? 16u : 32u))       /* (there is always room to let go) */
        return;
    mu_ask.key[w % 32u] = (uint32_t)note | (uint32_t)(fm_clampf(vel, 0.0f, 1.0f) * 127.0f + 0.5f) << 8 |
                          (uint32_t)(on != 0) << 16;
    mu_ask.keys = w + 1u;
}
static void mus_midi_key(int32_t note, float vel, int on) { mu_key(note, vel, on, 0); }
static int32_t mus_snap(int32_t note)
{
    uint32_t field = mus_view.field;
    for (int32_t k = 0; k < 12; k++) {
        int32_t to = note + (k & 1 ? -(k + 1) / 2 : k / 2);
        if (to >= 0 && to < 128 && mu_has(field, to))
            return to;
    }
    return note;
}

/* what is saved: a version, how many environments, each one's seed (4 bytes, the lowest first), how many notes are
 * kept, then for each its note, velocity, tick (2), length and softness */
#define MU_SAVE 1u
static uint32_t mus_store(uint8_t *to, uint32_t room)
{
    mu_kept_t kept[MU_KEPT];
    uint32_t seq, n, k = 2;
    do {                                     /* (the interrupt may change them while they are copied: then again) */
        seq = mu.kept_seq;
        n = set_get(S_KEEP) && mu.home == mu_ask.home ? mu.nkept : 0u;       /* (HOME has just let them go) */
        MU_FENCE();
        memcpy(kept, mu.kept, sizeof kept);
        MU_FENCE();
    } while (seq != mu.kept_seq);
    if (room < 3u + 4u * ENVS + 6u * n)
        return 0;
    to[0] = MU_SAVE;
    to[1] = ENVS;
    for (uint32_t i = 0; i < 4u * ENVS; i++)
        to[k++] = (uint8_t)(mu_ask.seed[i / 4u] >> (8u * (i % 4u)));
    to[k++] = (uint8_t)n;
    for (uint32_t i = 0; i < n; i++) {
        to[k++] = kept[i].note;
        to[k++] = kept[i].vel;
        to[k++] = (uint8_t)kept[i].tick;
        to[k++] = (uint8_t)(kept[i].tick >> 8);
        to[k++] = kept[i].len;
        to[k++] = kept[i].soft;
    }
    return k;
}
static void mus_restore(const uint8_t *from, uint32_t n)
{
    uint32_t envs = n > 2u && from[0] == MU_SAVE ? from[1] : 0u, k = 2u + 4u * envs, kept = 0, i;
    int ok = envs && n > k && (kept = from[k]) <= MU_KEPT && n == k + 1u + 6u * kept;
    for (i = 0; ok && i < kept; i++) {
        const uint8_t *p = from + k + 1u + 6u * i;
        ok = p[0] < 128u && p[1] < 128u && (p[2] | p[3] << 8) < 1536 && p[4] && p[4] <= 64u && p[5] <= 36u;
    }
    for (i = 0; i < ENVS; i++)
        mu_ask.seed[i] = ok && i < envs ? (uint32_t)from[2u + 4u * i] | (uint32_t)from[3u + 4u * i] << 8 |
                         (uint32_t)from[4u + 4u * i] << 16 | (uint32_t)from[5u + 4u * i] << 24 : mu_first_seed(i);
    mu_ask.nkept = 0;
    MU_FENCE();
    for (i = 0; ok && i < kept; i++) {
        const uint8_t *p = from + k + 1u + 6u * i;
        mu_ask.kept[i] = (mu_kept_t){p[0], p[1], (uint16_t)(p[2] | p[3] << 8), p[4], p[5], 0};
    }
    MU_FENCE();
    mu_ask.nkept = i;
    mu_ask.load++;
    mu_ask.fresh++;
}
