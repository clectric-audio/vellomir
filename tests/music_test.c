/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* app/music.c by itself. The sound is a notebook here: every note is written down with the frame it starts on, and
 * hours of music take seconds. From the top folder, with nothing but a C compiler:
 *
 *   mkdir -p app/build/tests && gcc -std=gnu99 -O2 -ffp-contract=off -Wall -Wextra -Wno-unused-function \
 *       -Iapp -Ifm1-base/include tests/music_test.c -lm -o app/build/tests/music_test && app/build/tests/music_test
 *
 * Each line: ok or FAIL, what was looked at, what it was, what it may be. It ends with 1 if anything failed.
 * music_test log ENV SECONDS [SEED [SETTING=VALUE ...]] prints that music instead, an event a line (ENV 0..2, SEED 0:
 * its first one, SETTING its number in the enum of settings.h). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PLAT_POOL
#define TO_USB 1u
#define TO_BLE 10u
#include "fastmath.h"
#include "vellomir.h"

/* ---------------------------------------------------------------- the notebook --- */
static uint32_t block;                   /* frames a block */
#define DRUM NPARTS
#define FOREVER 1e9
typedef struct {
    double t, end;                       /* seconds; end: let go, or its length over */
    float vel, len;
    uint32_t field;                      /* what fitted at that moment */
    uint8_t part, note, chord;
} note_t;
static note_t book[600000];
static uint32_t notes, held[NPARTS][128], twice;     /* held: its place in the book + 1; twice: held already */
static uint64_t now;                     /* frames */
static double secs(void) { return (double)now / (double)FS; }

static void put(uint32_t at, uint32_t part, int32_t note, float vel, float len)
{
    note_t *n = &book[notes++];
    if (notes == sizeof book / sizeof *book) {
        printf("FAIL  the notebook is full\n");
        exit(1);
    }
    *n = (note_t){(double)(now + at) / (double)FS, FOREVER, vel, len, 0, (uint8_t)part, (uint8_t)note, 0};
    if (part == DRUM || len > 0.0f)
        n->end = n->t + (double)len;
    if (at >= block || !(vel > 0.0f && vel <= 1.0f) || note < 0 || note > 127) {
        printf("FAIL  a call that is wrong: at %u, part %u, note %d, vel %f\n", at, part, note, (double)vel);
        exit(1);
    }
}
static void snd_drum(uint32_t at, uint32_t drum, float vel) { put(at, DRUM, (int32_t)drum, vel, 0.0f); }
static void snd_on(uint32_t at, uint32_t part, int32_t note, float vel, float len)
{
    put(at, part, note, vel, len);
    twice += held[part][note] && len <= 0.0f;
    held[part][note] = len > 0.0f ? 0 : notes;
}
static void snd_off(uint32_t at, uint32_t part, int32_t note)
{
    double t = (double)(now + at) / (double)FS;
    if (held[part][note])
        book[held[part][note] - 1u].end = t;
    for (uint32_t i = notes; !held[part][note] && i-- > 0 && book[i].t > t - 12.0;)      /* (one with a length, cut) */
        if (book[i].part == part && book[i].note == note && book[i].end > t)
            book[i].end = t;
    held[part][note] = 0;
}

/* MIDI out: a wire that takes its time, and somebody listening at its end, or nobody */
static uint32_t wire_room, wire_slow;    /* messages it holds; blocks until 8 of them have gone */
static uint32_t listens = 1, wire, sent[256], midi_on[16][128], midi_bad, midi_drums, dump;
static double clock_at[200000];          /* the clocks sent */
static uint32_t plat_midi_out_room(uint32_t to) { return listens && to == (TO_USB | TO_BLE) ? wire_room - wire : 0u; }
static void plat_midi_send(uint32_t pkt, uint32_t to)
{
    uint32_t cin = pkt & 15u, st = pkt >> 8 & 255u, note = pkt >> 16 & 127u, vel = pkt >> 24;
    uint32_t *on = &midi_on[st & 15u][note];
    if (dump)
        printf("m %.5f %08x\n", secs(), pkt);
    midi_bad += to != (TO_USB | TO_BLE) || !listens || wire == wire_room;
    wire++;
    if (st == 0xF8u)
        clock_at[sent[st] % 200000u] = secs();
    sent[st >= 0xF0u ? st : st & 0xF0u]++;
    if (st >= 0xF0u) {
        midi_bad += cin != 0xFu;
        return;
    }
    midi_bad += st >> 4 != cin || (cin == 9u ? !vel || *on : cin != 8u || !*on);     /* on while on, off while off */
    midi_drums += cin == 9u && (st & 15u) == 9u;
    *on = cin == 9u;
}
static uint32_t midi_sounding(void)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < 16u * 128u; i++)
        n += midi_on[i / 128u][i % 128u];
    return n;
}

#include "music.c"

/* ------------------------------------------------------------------- the player --- */
/* another machine's clock: bpm, each clock up to jitter seconds late; with bunch, they are handed over so far apart */
static struct { double bpm, jitter, bunch, next, late, early; uint32_t on, count, cycle, way, stopped; } sender;
/* its song in a cycle of so many clocks: when it jumped back to its beginning, and the ways of saying so. Two of them
 * say Stop first, by so many seconds early */
static double jumped[4000];
static uint32_t jumps;
static void stop_first(void)
{
    if (sender.way > 1u && sender.cycle && sender.count > sender.stopped && sender.count % sender.cycle == 0 &&
        secs() > sender.next - sender.early) {
        sender.stopped = sender.count;
        mus_midi_stop();
    }
}
static void jump_back(void)
{
    if (jumps < sizeof jumped / sizeof *jumped)
        jumped[jumps++] = sender.next;
    if (sender.way < 3u)
        mus_midi_song(0);
    if (sender.way == 3u)
        mus_midi_start();
    else if (sender.way)
        mus_midi_continue();
}
static uint32_t dice = 1;
static double chance(void) { return (dice = dice * 1664525u + 1013904223u) / 4294967296.0; }
static int clock_comes(void)
{
    double t = sender.next + sender.late;
    if (!sender.on || (sender.bunch > 0.0 ? ceil(t / sender.bunch) * sender.bunch : t) >= secs())
        return 0;
    sender.late = sender.jitter * chance();          /* (the next one's) */
    return 1;
}

static double tide_db[NLAYERS], tide_top[NLAYERS], tide_sum[NLAYERS], tide_sq[NLAYERS];
static double tide_fastest, tone_top, tide_all, tide_n;
static void watch_tides(void)            /* each of their steps, about eleven a second */
{
    static double last[NLAYERS], t;
    static float was[NLAYERS];
    uint32_t moved = 0;
    double all = 0.0;
    for (uint32_t i = 0; i < NLAYERS; i++) {
        moved += snd.tide[i] != was[i];
        was[i] = snd.tide[i];
    }
    if (secs() >= t && !moved)
        return;
    for (uint32_t i = 0; i < NLAYERS; i++) {
        double db = 20.0 * log10((double)snd.tide[i]);
        if (secs() > 5.0 && secs() > t)
            tide_fastest = fmax(tide_fastest, fabs(db - last[i]) / (secs() - t));
        tide_top[i] = fmax(tide_top[i], fabs(db));
        tide_sum[i] += db;
        tide_sq[i] += db * db;
        all += db / NLAYERS;
        tide_db[i] = last[i] = db;
    }
    tide_all = fmax(tide_all, fabs(all));
    tone_top = fmax(tone_top, fabs((double)snd.tide_tone));
    tide_n += 1.0;
    t = secs();
}
static void play(double s)               /* s seconds go by */
{
    uint64_t end = now + (uint64_t)(s * (double)FS);
    while (now < end) {
        uint32_t i = notes;
        stop_first();
        for (; clock_comes(); sender.next += 2.5 / sender.bpm) {
            if (sender.cycle && sender.count && sender.count % sender.cycle == 0)
                jump_back();
            sender.count++;
            mus_midi_clock();
        }
        if (now / block % wire_slow == 0)
            wire -= wire < 8u ? wire : 8u;
        mus_block(block);
        for (; i < notes; i++) {
            book[i].field = mus_view.field;
            book[i].chord = mus_view.chord;
        }
        watch_tides();
        now += block;
    }
}
static void turn(uint32_t s, int32_t v) { *set_at(s) = (int8_t)v; }
static void turn_any(void)               /* what matters to the music, anywhere */
{
    turn(S_NOTES, (int32_t)(chance() * 101.0));
    turn(S_DRIFT, (int32_t)(chance() * 101.0));
    turn(S_SWING, (int32_t)(chance() * 101.0));
    turn(S_TEMPO, 40 + (int32_t)(chance() * 61.0));
    turn(S_ROOT, (int32_t)(chance() * 12.0));
}
static void fresh(uint32_t env)          /* switched on, as new, in this environment */
{
    memset(held, 0, sizeof held);
    memset(sent, 0, sizeof sent);
    memset(midi_on, 0, sizeof midi_on);
    memset(&sender, 0, sizeof sender);
    memset(tide_top, 0, sizeof tide_top);
    memset(tide_sum, 0, sizeof tide_sum);
    memset(tide_sq, 0, sizeof tide_sq);
    tide_fastest = tone_top = tide_all = tide_n = 0.0;
    now = notes = twice = wire = jumps = 0;
    block = 256;
    listens = 1;
    wire_room = 64;
    wire_slow = 1;
    snd_view.out = 0.0f;                 /* (this one is the sound's: not used here) */
    for (uint32_t e = 0; e < ENVS; e++)
        for (uint32_t s = 0; s < NSET; s++) {
            set_v[e][s] = SET[s].def;
            for (uint32_t i = 0; i < 8u && ENV_DEF[e][i].s; i++)
                if (ENV_DEF[e][i].s == s)
                    set_v[e][s] = ENV_DEF[e][i].v;
        }
    set_v[0][S_ENV] = (int8_t)env;
    memset(&mu, 0xA5, sizeof mu);        /* (nobody clears the pool at boot) */
    mus_init(0x51F15EEDu);
}

/* ------------------------------------------------------------------ the verdicts --- */
static uint32_t bad;
static char where[80];
static void is(const char *what, double v, double lo, double hi)
{
    int ok = v >= lo && v <= hi;
    printf("%s  %-14s %-62s %10.3f  (%g .. %g)\n", ok ? "ok  " : "FAIL", where, what, v, lo, hi);
    bad += !ok;
}
/* the first note of a part after t (vel over least), and how long that took; FOREVER: none */
static uint32_t after(uint32_t part, double t)
{
    uint32_t i = 0;
    while (i < notes && !(book[i].part == part && book[i].t >= t))
        i++;
    return i;
}
static uint32_t kick(double t)
{
    uint32_t i = after(DRUM, t);
    while (i < notes && !(book[i].part == DRUM && book[i].note == D_KICK))
        i++;
    return i;
}
static double wait_for(uint32_t part, double t)
{
    uint32_t i = after(part, t);
    return i < notes ? book[i].t - t : FOREVER;
}
static uint32_t count(uint32_t part, double from, double to)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < notes; i++)
        n += book[i].part == part && book[i].t >= from && book[i].t < to;
    return n;
}
#define ALL 99u
static uint32_t sounding(uint32_t part, double t)        /* ALL: of every pitched part */
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < notes; i++)
        n += (book[i].part == part || part == ALL) && book[i].t <= t && book[i].end > t;
    return n;
}
static int fits(const note_t *n) { return (int)(n->field >> n->note % 12u & 1u); }

/* ------------------------------------------------------------------ long evenings --- */
/* the seconds in which two notes rub: a semitone or that and octaves apart, for more than 0.4 s. The player's may */
static int counts(const note_t *n) { return n->part != DRUM && n->part != P_KEYS; }
static double rubbing(double end)
{
    double s = 0.0, to;
    for (uint32_t i = 0; i < notes; i++)
        for (uint32_t k = i; counts(&book[i]) && k-- > 0 && book[k].t > book[i].t - 100.0;) {
            to = fmin(fmin(book[i].end, book[k].end), end);
            if (counts(&book[k]) && abs(book[k].note - book[i].note) % 12 == 1 && to > book[i].t + 0.4)
                s += to - book[i].t;
        }
    return s;
}
typedef struct {                         /* the worst of the runs so far */
    double range, field, clash, twice, pad_least, pad_most, bass, loops, loops_least, burst, most, gap;
    double rest_least, rest_most, song_least, song_most, breath_least, breath_most;
    double home_least, home_most, chord_least, chord_most, like, like_all, minutes, same, busy, loud;
    double drums_least, drums_most, pad_soft, pad_hard, ghost_soft, ghost_hard, again, alone, stands;
    double strange, last_note;
} worst_t;
static void low(double *a, double v) { *a = *a < v ? *a : v; }
static void high(double *a, double v) { *a = *a > v ? *a : v; }

/* how much of what happens in these 8 bars happens in those too, at the same place: 1 is the same music */
static double alike(double bar, uint32_t a, uint32_t b)
{
    static uint8_t in[2][128][6 + 128];  /* a step, a drum or a note of the loops, the voice and the bass */
    uint32_t both = 0, any = 0;
    memset(in, 0, sizeof in);
    for (uint32_t k = 0; k < 2u; k++) {
        double t0 = (k ? b : a) * bar;
        for (uint32_t i = after(DRUM, t0 - 0.03); i < notes && book[i].t < t0 + 8.0 * bar; i++) {
            uint32_t step = (uint32_t)((book[i].t - t0) / bar * 16.0 + 0.2);
            if (book[i].t >= t0 && step < 128u && book[i].part != P_PAD)
                in[k][step][book[i].part == DRUM ? book[i].note : 6u + book[i].note] = 1;
        }
    }
    for (uint32_t i = 0; i < 128u * 134u; i++) {
        both += in[0][i / 134u][i % 134u] & in[1][i / 134u][i % 134u];
        any += in[0][i / 134u][i % 134u] | in[1][i / 134u][i % 134u];
    }
    return any ? (double)both / any : 1.0;
}
/* the pad's note i: was it sounding until just now; and, long after the last new chord, how many moved in this bar */
static void pad_moves(worst_t *w, double bar, uint32_t i)
{
    double t = book[i].t;
    uint32_t moved = 1, k, chord = book[i].chord;
    for (k = i; k-- > 0 && book[k].t > t - 80.0;)
        w->again += book[k].part == P_PAD && book[k].note == book[i].note && book[k].end > t - 0.6 * bar;
    for (k = i; k < notes && book[k].t < t + 0.2; k++)
        chord = book[k].chord;
    for (k = i; k-- > 0 && book[k].chord == chord && book[k].t > t - 1.3 * bar;)
        moved += book[k].part == P_PAD && book[k].t > t - 0.95 * bar;
    if (k < i && book[k].chord == chord)
        high(&w->alone, moved);
}
static const int32_t ANY[1][2];          /* (for set: any settings) */
static void evening(worst_t *w, uint32_t env, uint32_t seed, double minutes, const int32_t (*set)[2])
{
    static const uint8_t RANGE[NPARTS][2] = {{26, 41}, {46, 72}, {40, 88}, {48, 84}, {0, 127}, {0, 127}};
    static int8_t set_was[ENVS][NSET];
    double end = minutes * 60.0, bar, chords[8] = {0}, whole[12] = {0}, last = 0.0, sung = 0.0, began = 0.0, t2;
    double breath = 0.0;
    uint32_t outside = 0, wrong = 0, line = 0, i, k, m;
    fresh(env);
    if (set == ANY)
        turn_any();
    for (i = 0; set && set[i][0]; i++)
        turn((uint32_t)set[i][0], set[i][1]);
    if (seed)
        mus_new(seed);
    memcpy(set_was, set_v, sizeof set_v);
    mus_play(1);
    play(end);
    bar = 240.0 / set_get(S_TEMPO);
    if (memcmp(set_was, set_v, sizeof set_v)) {
        printf("FAIL  the music changed a setting\n");
        bad++;
    }
    for (i = 0; i < notes; i++) {
        const note_t *n = &book[i];
        if (n->part == DRUM) {
            high(&w->loud, (double)n->vel - (n->note == D_KICK ? 0.2 : 0.0));
            if (n->note == D_SNARE && n->vel < 0.4f && n->t > 2.0 * bar)
                low(&w->ghost_soft, n->vel), high(&w->ghost_hard, n->vel);
            continue;
        }
        if (n->part == P_PAD) {
            low(&w->pad_soft, n->vel), high(&w->pad_hard, n->vel);
            high(&w->stands, fmin(n->end, end) - n->t);
            if (n->t > 1.0)
                pad_moves(w, bar, i);
        }
        outside += !fits(n);
        wrong += n->note < RANGE[n->part][0] || n->note > RANGE[n->part][1];
        high(&w->loud, (double)n->vel - (n->part == P_BASS || n->part == P_PAD ? 0.2 : 0.0));
        for (k = i, m = 0, t2 = n->t; k < notes && book[k].t < t2 + 2.0; k++)
            m += n->part == P_LOOPS && book[k].part == P_LOOPS;
        high(&w->burst, m);
        if (n->part != P_PAD) {
            high(&w->gap, n->t - last);
            last = n->t;
        }
        if (n->part == P_LOOPS || n->part == P_VOICE)
            whole[n->note % 12u] += 1.0;
        if (n->part == P_VOICE) {
            w->strange += n->note < MU_ENV[env].low || n->note > MU_ENV[env].high;
            if (n->t > sung + 1.0) {
                if (line) {
                    low(&w->last_note, breath);
                    low(&w->song_least, line);
                    high(&w->song_most, line);
                    low(&w->rest_least, n->t - sung);
                    high(&w->rest_most, n->t - sung);
                }
                line = 0;
            }
            breath = (double)n->len;
            low(&w->breath_least, breath);
            high(&w->breath_most, breath);
            sung = n->end;
            line++;
        }
    }
    for (i = after(P_PAD, 0.0), k = 0; i < notes; i++)
        if (book[i].part == P_BASS && (book[i].chord != book[k].chord || i + 1u == notes)) {
            chords[book[k].chord] += book[i].t - began;
            if (began > 0.0 && i + 1u < notes)
                low(&w->chord_least, (book[i].t - began) / bar), high(&w->chord_most, (book[i].t - began) / bar);
            began = book[i].t;
            k = i;
        }
    low(&w->home_least, chords[0] / end);
    high(&w->home_most, chords[0] / end);
    for (double t = 2.0; t < end; t += 1.7) {
        low(&w->pad_least, sounding(P_PAD, t));
        high(&w->pad_most, sounding(P_PAD, t));
        high(&w->most, sounding(ALL, t));
    }
    for (double t = 0.0; t < end; t += 60.0) {       /* each minute beside the whole: the same notes, as many of them */
        double here[12] = {0}, a = 0.0, b = 0.0, c = 0.0, share;
        for (i = 0; i < notes; i++)
            if ((book[i].part == P_LOOPS || book[i].part == P_VOICE) && book[i].t >= t && book[i].t < t + 60.0)
                here[book[i].note % 12u] += 1.0;
        for (i = 0; i < 12u; i++) {
            a += here[i] * here[i];
            b += whole[i] * whole[i];
            c += here[i] * whole[i];
        }
        c = a * b > 0.0 ? c / sqrt(a * b) : 0.0;
        low(&w->like, c);
        w->like_all += c;
        w->minutes += 1.0;
        share = count(P_LOOPS, t, t + 60.0) * minutes / count(P_LOOPS, 0.0, end);
        high(&w->busy, fabs(log2(share > 0.0 ? share : 1e-3)));
    }
    for (uint32_t a = 2; a < (uint32_t)(end / bar) - 8u; a += 8u)
        for (uint32_t b = a + 8u; b < (uint32_t)(end / bar) - 8u; b += 2u + (end > 700.0) * 4u)
            high(&w->same, alike(bar, a, b));
    high(&w->range, wrong);
    high(&w->field, outside);
    high(&w->clash, 100.0 * rubbing(end) / end);
    high(&w->twice, twice);
    high(&w->bass, count(P_BASS, 0.0, end) / end);
    high(&w->loops, count(P_LOOPS, 0.0, end) / end);
    low(&w->loops_least, count(P_LOOPS, 0.0, end) / end);
    low(&w->drums_least, count(DRUM, 0.0, end) * bar / end);
    high(&w->drums_most, count(DRUM, 0.0, end) * bar / end);
}
static const worst_t NOTHING = {.pad_least = 99, .loops_least = 99, .rest_least = 999, .song_least = 99, .like = 1,
                                .breath_least = 99, .home_least = 1, .chord_least = 99, .drums_least = 99,
                                .pad_soft = 1, .ghost_soft = 1, .last_note = 99};
static void test_evenings(void)
{
    static const int32_t ENDS[][4][2] = {
        {{S_NOTES, 0}}, {{S_NOTES, 100}}, {{S_DRIFT, 0}}, {{S_DRIFT, 100}}, {{S_SWING, 0}}, {{S_SWING, 100}},
        {{S_TEMPO, 40}}, {{S_TEMPO, 100}}, {{S_ROOT, 7}}, {{S_ROOT, 11}, {S_DRIFT, 100}, {S_NOTES, 100}},
        {{S_ROOT, 5}, {S_TEMPO, 100}, {S_NOTES, 100}},
    };
    for (uint32_t env = 0; env < ENVS; env++) {
        worst_t w = NOTHING;
        sprintf(where, "environment %u", env + 1u);
        for (uint32_t seed = 0; seed < 5u; seed++)
            evening(&w, env, seed * 7919u, 20.0, 0);
        is("20 min, 5 seeds: notes out of their part's range", w.range, 0, 0);
        is("notes that do not fit the harmony", w.field, 0, 0);
        is("a semitone or a minor ninth sounding, % of the time", w.clash, 0, 0.02);
        is("notes held twice", w.twice, 0, 0);
        is("pad notes held, least", w.pad_least, 3, 5);
        is("pad notes held, most", w.pad_most, 3, 5);
        is("pad notes struck again that could have been held", w.again, 0, 0);
        is("pad notes that move in one bar with no new chord", w.alone, 1, 1);
        is("a pad note stands for, s, longest", w.stands, 60, 300);
        is("everything that rings at once, most", w.most, 4, 24);
        is("bass notes a second", w.bass, 0.15, 0.7);
        is("loop notes a second, least", w.loops_least, env == 1u ? 1.5 : 0.2, 9);
        is("loop notes a second, most", w.loops, 0, env == 1u ? 3.2 : 0.65);
        is("loop notes in any 2 s, most", w.burst, 1, env == 1u ? 11 : 4);
        is("seconds without a new note, most", w.gap, 0, 9);
        is("drum hits a bar, least", w.drums_least, 5, 99);
        is("drum hits a bar, most", w.drums_most, 0, 16);
        is("the voice rests, least, s", w.rest_least, 25, 70);
        is("the voice rests, most, s", w.rest_most, 25, 70);
        is("its lines, notes, least", w.song_least, 2, 5);
        is("its lines, notes, most", w.song_most, 2, 5);
        is("its notes, s, shortest", w.breath_least, 1, 4.1);
        is("its notes, s, longest", w.breath_most, 1, 4.1);
        is("its lines' last notes, s, shortest", w.last_note, 2.9, 4.1);
        is("its notes outside this environment's range for it", w.strange, 0, 0);
        is("a chord lasts, bars, least", w.chord_least, 3.9, 8.1);
        is("a chord lasts, bars, most", w.chord_most, 4, 10.1);
        is("at home, part of the time, least", w.home_least, 0.3, 1);
        is("at home, part of the time, most", w.home_most, 0, 0.6);
        is("each minute's notes beside the whole's (1: the same mix)", w.like_all / w.minutes, 0.85, 1);
        is("the minute that is most unlike (it may hold two chords only)", w.like, 0.55, 1);
        is("each minute's rate beside the whole's (1: twice or half)", w.busy, 0, 1);
        is("the two most alike of all 8 bars (1: the same)", w.same, 0, 0.9);
        is("the loudest (kick, bass and pad less 0.2)", w.loud, 0.2, 0.8);
        is("the pad's notes, softest", w.pad_soft, 0.4, 0.7);
        is("the pad's notes, hardest", w.pad_hard, 0.4, 0.7);
        is("ghost notes, softest", w.ghost_soft, 0.08, 0.25);
        is("ghost notes, hardest", w.ghost_hard, 0.08, 0.25);
        w = NOTHING;
        for (uint32_t i = 0; i < sizeof ENDS / sizeof *ENDS; i++)
            evening(&w, env, i * 131u, 10.0, ENDS[i]);
        for (uint32_t i = 0; i < 12u; i++)
            evening(&w, env, (uint32_t)(chance() * 4e9), 10.0, ANY);
        is("settings at their ends, 12 times any: notes out of range", w.range, 0, 0);
        is("notes that do not fit", w.field, 0, 0);
        is("a semitone or a minor ninth, % of the time", w.clash, 0, 0.02);
        is("notes held twice", w.twice, 0, 0);
        is("pad notes held, least", w.pad_least, 3, 5);
        is("pad notes held, most", w.pad_most, 3, 5);
        is("pad notes struck again that could have been held", w.again, 0, 0);
        is("pad notes that move in one bar with no new chord", w.alone, 1, 1);
        is("the voice rests, least, s", w.rest_least, 25, 70);
        is("the voice rests, most, s", w.rest_most, 25, 70);
        is("its notes, s, shortest", w.breath_least, 1, 4.1);
        is("its notes, s, longest", w.breath_most, 1, 4.1);
        is("its notes outside this environment's range for it", w.strange, 0, 0);
        is("bass notes a second, most", w.bass, 0, 1.0);
        is("loop notes a second, most", w.loops, 0, env == 1u ? 5.0 : 1.0);
        is("loop notes in any 2 s, most", w.burst, 1, env == 1u ? 13 : 5);
        is("drum hits a bar, least: a kick, a snare here and there", w.drums_least, 0.9, 6);
        is("drum hits a bar, most", w.drums_most, 8, 32);
        is("the loudest", w.loud, 0.2, 0.8);
        is("the pad's notes, softest", w.pad_soft, 0.4, 0.7);
        is("the pad's notes, hardest", w.pad_hard, 0.4, 0.7);
    }
}

/* ---------------------------------------------------------------------- the grid --- */
static void test_grid(void)
{
    static const uint8_t SWING[3] = {0, 40, 100}, TEMPO[3] = {64, 97, 71};
    static const double LATE[NPARTS + 1][2] = {[P_BASS] = {4.9, 10.1}, [P_LOOPS] = {-4.1, 10.1}};
    static const double HIT[NDRUMS][2] = {{0, 3.1}, {8, 16}, {6, 14}, {-5, 5}, {-5, 6}, {-5, 6}};
    double worst = 0.0, strays = 0.0, moved = 0.0, t0;
    strcpy(where, "the grid");
    for (uint32_t run = 0; run < 9u; run++) {
        static double habit[NDRUMS + 1][32];
        memset(habit, 0, sizeof habit);
        fresh(run % 3u);
        block = 256u >> run / 3u;
        turn(S_SWING, SWING[run / 3u]);
        turn(S_TEMPO, TEMPO[run / 3u]);
        turn(S_NOTES, 100);
        play(0.5);
        mus_play(1);
        t0 = secs();
        play(600.0);
        for (uint32_t i = 0; i < notes; i++) {
            const note_t *n = &book[i];
            double t = n->t - t0, step = 15.0 / TEMPO[run / 3u], swing = SWING[run / 3u] / 300.0 * step;
            double off = FOREVER, *h;
            const double *may = n->part == DRUM ? HIT[n->note] : LATE[n->part];
            uint32_t k0 = (uint32_t)(t / step), at = 0;
            if (n->part != DRUM && n->part != P_BASS && n->part != P_LOOPS)
                continue;
            for (uint32_t k = k0 ? k0 - 1u : 0; k < k0 + 2u; k++) {
                double d = (t - k * step - (k & 1u ? swing : 0.0)) * 1000.0;
                if (fabs(d - 3.0) < fabs(off - 3.0))
                    off = d, at = k;
            }
            high(&worst, fmax(may[0] - off, off - may[1]));
            if (n->part == P_LOOPS)
                continue;
            h = &habit[n->part == DRUM ? n->note : NDRUMS][at % 32u];
            high(&strays, *h ? fabs(off - *h) : 0.0);
            *h = off;
        }
        if (!run)
            moved = book[after(DRUM, 550.0)].t;
    }
    is("ms any hit, bass or loop note is outside its part's lateness", worst, -99, 0.1);
    is("ms a hit's lateness changes from one time to the next", strays, 0, 0.1);
    is("(ten minutes in, hits still come)", moved, 550, 560);
}

/* ---------------------------------------------------------------------- the tides --- */
static void test_tides(void)
{
    static const double SPREAD[NLAYERS] = {2.5, 1.5, 2.0, 3.0, 3.0, 2.0};
    double least = 9.0, most = 0.0, top = 0.0, all = 0.0, fastest = 0.0, tone = 0.0;
    strcpy(where, "tides");
    for (uint32_t run = 0; run < 5u; run++) {
        fresh(run % 3u);
        turn(S_DRIFT, 100);
        play(0.1 * run);                 /* (PLAY a little later: another evening) */
        mus_play(1);
        play(4.0 * 3600.0);
        for (uint32_t i = 0; i < NLAYERS; i++) {
            double m = tide_sum[i] / tide_n, sd = sqrt(tide_sq[i] / tide_n - m * m) / SPREAD[i];
            low(&least, sd);
            high(&most, sd);
            high(&top, tide_top[i] / SPREAD[i]);
        }
        high(&all, tide_all);
        high(&fastest, tide_fastest);
        high(&tone, tone_top);
    }
    is("DRIFT 100, 5 times 4 hours: spread beside what is meant, least", least, 0.7, 1.3);
    is("spread beside what is meant, most", most, 0.7, 1.3);
    is("the farthest, in spreads", top, 1, 2.25);
    is("the fastest, dB a second", fastest, 0.05, 0.35);
    is("all of them together, dB", all, 0, 0.5);
    is("the tone, most", tone, 0.02, 0.1);
    is("DRIFT turned to 0: 3 s later the tides are", (turn(S_DRIFT, 0), play(3.1), 0), 0, 0);
    for (uint32_t i = 0; i < NLAYERS; i++)
        is("  exactly 1", (double)snd.tide[i], 1, 1);
    play(100.0);
    is("  and stay there", (double)snd.tide[3] + fabs((double)snd.tide_tone), 1, 1);
}

/* ------------------------------------------------------------- what the player does --- */
static double most_move(const float *from)       /* the most any layer's tide has moved, dB */
{
    double d = 0.0;
    for (uint32_t i = 0; i < NLAYERS; i++)
        high(&d, fabs(20.0 * log10((double)(snd.tide[i] / from[i]))));
    return d;
}
static uint32_t not_in(uint32_t field)   /* pitched notes sounding now that are not in it, but the keys */
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < notes; i++)
        n += book[i].part != DRUM && book[i].part != P_KEYS && book[i].t <= secs() && book[i].end > secs() + 0.05 &&
             !(field >> book[i].note % 12u & 1u);
    return n;
}
static void test_reactions(void)
{
    for (uint32_t env = 0; env < ENVS; env++) {
        double beat = 60.0 / ENV_DEF[env][0].v, bar = 4.0 * beat, t, v;
        float was[NLAYERS];
        uint32_t i, old, field;
        sprintf(where, "environment %u", env + 1u);
        /* PLAY, STOP */
        fresh(env);
        play(1.0);
        is("before PLAY: notes", notes, 0, 0);
        mus_play(1);
        t = secs();
        play(12.0 * bar);
        is("PLAY: the pad after, s", wait_for(P_PAD, t), 0, 0.1);
        is("the bass", wait_for(P_BASS, t), 0, 0.1);
        is("the kick", wait_for(DRUM, t), 0, 0.1);
        v = (double)book[kick(t + 8.0 * bar - 0.01)].vel;
        is("the first kick, part of what it is later", (double)book[kick(t)].vel / v, 0.4, 0.85);
        is("the first loop note, bars", wait_for(P_LOOPS, t) / bar, 0, 1);
        is("the beat in bars 3 and 4, a bar, part of bars 5 to 12",
           4.0 * count(DRUM, t + 2.0 * bar, t + 4.0 * bar) / count(DRUM, t + 4.0 * bar, t + 12.0 * bar), 0.75, 1.3);
        mus_play(0);
        t = secs();
        play(0.01);
        is("STOP: snd.run", (double)snd.run, 0, 0);
        is("notes held", sounding(P_PAD, secs()) + sounding(P_BASS, secs()), 0, 0);
        play(4.0 * bar);
        is("notes after", notes - after(DRUM, t) + count(P_LOOPS, t, FOREVER) + count(P_BASS, t, FOREVER), 0, 0);
        is("sounding a bar later", sounding(ALL, t + bar), 0, 0);

        /* NOTES, DRIFT */
        fresh(env);
        mus_play(1);
        play(40.0 * bar + 0.3);
        t = secs();
        turn(S_NOTES, 85);
        play(8.0 * bar);
        is("NOTES up: a loop note after, beats", wait_for(P_LOOPS, t) / beat, 0, 1);
        is("hits a bar, beside before", (double)count(DRUM, t, secs()) / count(DRUM, t - 8.0 * bar, t), 1.2, 9);
        t = secs();
        turn(S_NOTES, 5);
        play(8.0 * bar);
        v = count(DRUM, t - 8.0 * bar, t);
        is("NOTES down: hits a bar, beside before", count(DRUM, t, secs()) / v, 0, 0.4);
        turn(S_NOTES, 45);
        turn(S_DRIFT, 0);
        play(8.0 * bar);
        for (i = 0; i < NLAYERS; i++)
            was[i] = snd.tide[i];
        t = secs();
        turn(S_DRIFT, 100);
        play(2.0);
        is("DRIFT up: a layer has moved in 2 s, dB", most_move(was), 1, 6);
        is("a loop note after, beats", wait_for(P_LOOPS, t) / beat, 0, 1.05);

        /* the layers */
        for (uint32_t l = L_BEAT; l < L_DUST; l++) {
            static const uint8_t PART[L_DUST] = {DRUM, P_BASS, P_PAD, P_LOOPS, P_VOICE};
            static const char *const ON[L_DUST] = {"BEAT on: heard after, beats, most of 6", "BASS on", "PAD on",
                                                  "LOOPS on", "VOICE on"};
            v = 0.0;
            for (uint32_t go = 0; go < 6u; go++) {
                turn(S_BEAT + l, 0);
                play(3.0 * bar + 0.37 * go);
                t = secs();
                turn(S_BEAT + l, 1);
                play(3.0 * bar);
                high(&v, wait_for(PART[l], t) / beat);
            }
            is(ON[l], v, 0, 1.1);
        }

        /* ROOT */
        v = 0.0;
        for (uint32_t go = 0, wrong = 0; go < 12u; go++) {
            t = secs();
            turn(S_ROOT, (int32_t)(go * 5u % 12u));
            play(0.5 * beat);
            field = mus_view.field;
            wrong += not_in(field);
            play(0.1 * beat);
            high(&v, wait_for(P_BASS, t) / beat);
            play(2.3 * beat + 0.1 * go);
            if (go == 11u)
                is("ROOT: notes of the old key still there half a beat later", wrong, 0, 0);
        }
        is("the bass is there after, beats, most of 12", v, 0, 0.55);
        for (uint32_t go = 0; go < 24u; go++, play(0.04))        /* and turned fast */
            turn(S_ROOT, (int32_t)(go % 12u));
        is("ROOT turned fast: pad notes held", sounding(P_PAD, secs()), 3, 5);

        /* NEW, HOME */
        turn(S_ROOT, 2);
        turn(S_DRIFT, 40);
        play(5.0 * bar + 0.21);
        old = mus_view.chord;
        i = mus_view.beats;
        t = secs();
        mus_new(977u + env);
        play(0.02);
        is("NEW: the same chord", mus_view.chord == old, 1, 1);
        is("the same place in time, beats on", mus_view.beats - i, 0, 1);
        play(2.0 * bar);
        is("a loop note after, s", wait_for(P_LOOPS, t), 0, 1);
        is("loops heard within 2 bars", (mus_view.loop[0].hits > 0) + count(P_LOOPS, t, secs()), 3, 99);
        play(1.0);
        mus_key(64, 0.8f, 1);
        play(0.4);
        mus_key(64, 0.0f, 0);
        play(4.0 * bar);
        is("a key comes round", mus_view.kept, 1, 1);
        mus_home();
        t = secs();
        play(bar + 2.0);
        is("HOME: notes kept", mus_view.kept, 0, 0);
        is("kept notes sounding 2 s later", sounding(P_KEPT, t + 2.0), 0, 0);
        is("a bar later the chord is home", mus_view.chord, 0, 0);
        is("its first seed again", mu_ask.seed[env] == mu_first_seed(env) && mu.seed == mu_first_seed(env), 1, 1);
    }

    /* PLACE */
    strcpy(where, "PLACE");
    fresh(0);
    mus_play(1);
    play(33.3);
    for (uint32_t env = 1; env < 4u; env++) {
        double t = secs(), beat = 60.0 / ENV_DEF[(env + 2u) % 3u][0].v;
        turn(S_ENV, (int32_t)(env % ENVS));
        play(1.05 * beat);
        is("turned: the pad begins anew after, beats", wait_for(P_PAD, t) / beat, 0, 1.05);
        is("its chord is home", mus_view.chord, 0, 0);
        play(3.0);
        is("the bass after, beats", wait_for(P_BASS, t) / beat, 0, 1.6);
        is("a loop note after, beats", wait_for(P_LOOPS, t) / beat, 0, 2.1);
        is("pad notes held", sounding(P_PAD, secs()), 3, 5);
        play(20.0);
    }
    for (uint32_t go = 0; go < 40u; go++, play(0.13))
        turn(S_ENV, (int32_t)(go % ENVS));
    is("turned fast: pad notes held", sounding(P_PAD, secs()), 3, 5);
    is("everything ringing", sounding(ALL, secs()), 3, 18);
    is("notes held twice", twice, 0, 0);
}

/* any seed, any settings, any moment. Many with few notes and much drift, or just before the bar line at which a loop
 * steps back for the first time: there an answer is missed most easily */
static void test_any_moment(void)
{
    double up = 0.0, drift = 0.0, on = 0.0, sing = 0.0, bass = 0.0, new = 0.0, place = 0.0, t, beat;
    strcpy(where, "any moment");
    dice = 99u;
    for (uint32_t run = 0; run < 90u; run++) {
        fresh(run % ENVS);
        block = 32u + 32u * (run % 8u);
        turn_any();
        turn(S_NOTES, (int32_t)(chance() * (run & 1u ? 90.0 : 10.0)));
        turn(S_DRIFT, (int32_t)(chance() * 60.0) + 40);
        mus_new((uint32_t)(chance() * 4e9));
        beat = 60.0 / set_get(S_TEMPO);
        play(0.1);
        mus_play(1);
        play(80.0 * beat - (run & 2u ? 30.0 * chance() : 0.01));
        t = secs();
        turn(S_NOTES, set_get(S_NOTES) + 3);
        play(4.0 * beat + chance());
        high(&up, wait_for(P_LOOPS, t) / beat);
        turn(S_LOOPS, 0);
        play(9.0 * chance());
        t = secs();
        turn(S_LOOPS, 1);
        play(4.0 * beat + chance());
        high(&on, wait_for(P_LOOPS, t) / beat);
        turn(S_VOICE, 0);
        play(9.0 * chance());
        t = secs();
        turn(S_VOICE, 1);
        play(4.0 * beat + chance());
        high(&sing, wait_for(P_VOICE, t) / beat);
        t = secs();
        turn(S_ROOT, (set_get(S_ROOT) + 1 + (int32_t)(chance() * 11.0)) % 12);
        play(4.0 * beat + chance());
        high(&bass, wait_for(P_BASS, t) / beat);
        t = secs();
        mus_new((uint32_t)(chance() * 4e9));
        play(4.0 * beat + chance());
        high(&new, wait_for(P_LOOPS, t));
        t = secs();
        turn(S_DRIFT, (int32_t)(chance() * 40.0));
        play(4.0 * beat + chance());
        high(&drift, wait_for(P_LOOPS, t));
        t = secs();
        turn(S_ENV, (int32_t)((run + 1u) % ENVS));
        play(4.0);
        high(&place, wait_for(P_PAD, t) * set_get(S_TEMPO) / 60.0);
    }
    is("90 of them: NOTES up: a loop note after, beats", up, 0, 1);
    is("LOOPS on, beats", on, 0, 1);
    is("VOICE on, beats (not every line suits the moment)", sing, 0, 2.1);
    is("ROOT: the bass, beats", bass, 0, 0.6);
    is("NEW: a loop note, s", new, 0, 1);
    is("DRIFT: a loop note, s", drift, 0, 2);
    is("PLACE: the pad, beats", place, 0, 1.1);
}

/* NOTES or DRIFT turned far in half a second, a click each 20 ms: an answer, but no heap of notes, no hole after it */
static void test_twist(void)
{
    static const uint8_t TURN[5][3] = {{S_NOTES, 0, 100}, {S_NOTES, 30, 60}, {S_NOTES, 45, 70}, {S_DRIFT, 0, 100},
                                       {S_DRIFT, 100, 0}};
    double most = 0.0, t;
    strcpy(where, "twisted");
    for (uint32_t env = 0; env < ENVS; env++) {
        double soon = 0.0, later = 0.0, hole = 0.0;
        for (uint32_t run = 0; run < 100u; run++) {
            const uint8_t *how = TURN[run % 5u];
            int32_t from = how[1], to = how[2];
            uint32_t i, k;
            fresh(env);
            dice = 7u + run * 31u;
            turn(how[0], from);
            mus_play(1);
            play(12.0 + 20.0 * chance());
            t = secs();
            for (int32_t c = 1; c <= 25; c++) {
                turn(how[0], from + (to - from) * c / 25);
                play(0.02);
            }
            play(60.0);
            for (i = after(P_LOOPS, t); i < notes && book[i].t < t + 4.0; i++) {
                double heap = 0.0;
                for (k = i; k < notes && book[k].t < book[i].t + 0.02; k++)
                    heap += book[k].part == P_LOOPS;
                high(&most, heap);
            }
            soon += count(P_LOOPS, t + 2.0, t + 10.0) / 8.0;
            later += count(P_LOOPS, t + 20.0, t + 60.0) / 40.0;
            high(&hole, wait_for(P_LOOPS, t + 2.0));
        }
        sprintf(where, "twisted, env %u", env + 1u);
        is("loop notes 2 to 10 s after, part of what they are later", soon / later, 0.75, 1.3);
        is("the longest wait for one from 2 s on, s", hole, 0, env == 1u ? 2 : 8);
    }
    strcpy(where, "twisted");
    is("loop notes at once, most", most, 1, 2);
}

/* ------------------------------------------------------------------------ the tempo --- */
static void test_tempo(void)
{
    double beats, t, wrong = 0.0;
    strcpy(where, "TEMPO");
    fresh(0);
    mus_play(1);
    play(10.0);
    turn(S_TEMPO, 90);
    beats = mus_view.beats + (double)mus_view.beat;
    play(0.02);
    is("turned: the place does not jump, beats", mus_view.beats + (double)mus_view.beat - beats, 0.01, 0.05);
    play(0.18);
    is("0.2 s later", (double)mus_view.tempo, 89.99, 90.01);
    turn(S_TEMPO, 73);
    play(1.0);
    beats = mus_view.beats + (double)mus_view.beat;
    t = secs();
    play(5.0 * 3600.0);
    beats = mus_view.beats + (double)mus_view.beat - beats;
    is("five hours later: it is off by, ms", (beats / 73.0 * 60.0 - (secs() - t)) * 1000.0, -10, 10);
    is("and still plays, loop notes in the last minute", count(P_LOOPS, secs() - 60.0, FOREVER), 8, 60);

    strcpy(where, "clock out");
    fresh(1);
    turn(S_MIDI_CLOCK, 1);
    play(1.0);
    is("stopped: Start sent", sent[0xFA], 0, 0);
    mus_play(1);
    play(0.01);
    beats = sent[0xF8];
    play(60.0);
    is("Start", sent[0xFA], 1, 1);
    is("clocks in a minute at 74", sent[0xF8] - beats, 74 * 24 - 1, 74 * 24 + 1);
    for (uint32_t i = 100; i < 1000u; i++)
        high(&wrong, fabs(clock_at[i + 24u] - clock_at[i] - 60.0 / 74.0));
    is("a beat between 24 of them, s off (a block at most)", wrong, 0, 0.006);
    mus_play(0);
    play(1.0);
    is("Stop", sent[0xFC], 1, 1);
}

/* ----------------------------------------------------------------- another's clock --- */
static double half(double bpm) { return bpm > 103.0 ? 2.0 : 1.0; }       /* (a fast sender is played at half time) */
static double late(void)                 /* how far it is ahead of the sender's place, ms */
{
    double clocks = sender.count - 1.0 + (secs() - (sender.next - 2.5 / sender.bpm)) / (2.5 / sender.bpm);
    double per = 24.0 * half(sender.bpm);
    clocks = sender.cycle ? fmod(clocks, sender.cycle) : clocks;
    return (mus_view.beats + (double)mus_view.beat - clocks / per) * per * 2500.0 / sender.bpm;
}
static void send_from(double bpm, double jitter)
{
    sender.bpm = bpm;
    sender.jitter = jitter;
    sender.late = jitter * chance();
    sender.bunch = sender.early = 0.0;
    sender.next = secs();
    sender.count = sender.cycle = sender.stopped = 0;
    sender.on = 1;
}
static void test_follow(void)
{
    double t, tempo_off = 0.0, place_off[2] = {0}, plays = 0.0;
    strcpy(where, "a clock");
    dice = 7u;
    for (uint32_t run = 0; run < 120u; run++) {
        double bpm = 42.0 + 2.0 * (run % 60u) + (run % 60u > 30u ? 7.0 : 0.0), mine = bpm / half(bpm);
        fresh(run % ENVS);
        block = run < 60u ? 128 : 256;   /* (256 as on the FM-1) */
        turn(S_TEMPO, 40 + (int32_t)(chance() * 61.0));
        play(0.5 + chance());
        send_from(bpm, 0.006);           /* 3 ms either way, and the blocks' own 2.9 or 5.8 */
        mus_midi_start();
        play(2.0);
        plays += mus_view.playing && mus_view.follows;
        for (uint32_t i = 0; i < 7000u; i++) {
            play(0.0029);
            high(&tempo_off, 100.0 * fabs((double)mus_view.tempo / mine - 1.0));
            high(&place_off[run / 60u], fabs(late() + 3.0));     /* (they come 3 ms late, on average) */
        }
    }
    is("120 senders, 42 to 167 bpm: it plays and follows", plays, 120, 120);
    is("2 s after Start: tempo off, %, most", tempo_off, 0, 0.3);
    is("place off, ms, most", place_off[0], 0, 2);
    is("with blocks of 256 (each clock is known to 5.8 ms only)", place_off[1], 0, 2.5);
    /* the sender changes its tempo */
    fresh(0);
    send_from(70.0, 0.006);
    mus_midi_start();
    play(20.0);
    sender.bpm = 80.0;
    play(1.5);
    is("two beats after the sender went from 70 to 80", (double)mus_view.tempo, 79.2, 80.8);
    play(1.0);
    is("then its place, ms off", late() + 3.0, -2, 2);
    /* it goes away */
    sender.on = 0;
    t = mus_view.beats + (double)mus_view.beat;
    play(0.55);
    is("the clocks stop: it plays on at that tempo", (double)mus_view.tempo, 79, 81);
    play(2.0);
    is("on its way back to 64", (double)mus_view.tempo, 67, 77);
    play(2.2);
    is("there", (double)mus_view.tempo, 63.99, 64.01);
    is("it follows no more", mus_view.follows, 0, 0);
    is("still playing, beats since", mus_view.beats + (double)mus_view.beat - t, 5, 7);
    /* clocks alone move the tempo, not the place */
    fresh(1);
    mus_play(1);
    play(17.13);
    t = mus_view.beats + (double)mus_view.beat;
    send_from(80.0, 0.006);
    play(0.1);
    is("clocks without Start: the place does not jump, beats", mus_view.beats + (double)mus_view.beat - t, 0.1, 0.2);
    play(2.0);
    is("the tempo follows", (double)mus_view.tempo, 79.7, 80.3);
    /* Stop, Continue, Song Position */
    fresh(2);
    send_from(75.0, 0.0);
    mus_midi_start();
    play(16.0 * 0.8 + 0.4);
    mus_midi_stop();
    t = mus_view.beats + (double)mus_view.beat;
    play(1.0);
    is("Stop: playing", mus_view.playing, 0, 0);
    mus_midi_continue();
    play(0.1);
    is("Continue: from there, beats", mus_view.beats + (double)mus_view.beat - t, 0.05, 0.2);
    play(0.2);
    is("the pad is back", sounding(P_PAD, secs()), 3, 5);
    mus_midi_stop();
    mus_midi_song(64);
    play(0.5);
    mus_midi_continue();
    play(0.2);
    is("Song Position 64, Continue: beats", mus_view.beats + (double)mus_view.beat, 16.0, 16.3);
    play(8.0);
    t = secs();
    mus_midi_song(16);                   /* (back to the second bar) */
    play(0.1);
    is("Song Position 16 while it plays: beats", mus_view.beats + (double)mus_view.beat, 4.0, 4.3);
    is("pad notes that this moves", count(P_PAD, t, secs()), 0, 0);
    is("the pad has stood for as long as before, bars", (double)mu_stood(0), 1, 4);
    fresh(0);
    mus_midi_start();
    play(1.0);
    is("Start and no clock at all: it plays by itself", mus_view.playing, 1, 1);
}

/* the first kick after a song has begun at t: it is there, and not late */
static int kick_lost(double t)
{
    uint32_t i = kick(t - 0.02);
    return i >= notes || book[i].t > t + 0.06;
}
/* senders that are harder to follow */
static void test_senders(void)
{
    static const struct { const char *what; double bunch, jitter; } WAY[] = {
        {"clocks up to 6 ms early or late", 0.0, 0.012}, {"in bunches, each 512 frames", 512.0 / 44100.0, 0.002},
        {"in bunches, each 1024 frames", 1024.0 / 44100.0, 0.002}, {"by radio, each 15 ms", 0.015, 0.004},
    };
    double lost = 0.0, place = 0.0, changes = 0.0, t;
    uint32_t anew = 0;
    char what[80];
    strcpy(where, "senders");
    dice = 11u;
    for (uint32_t k = 0; k < sizeof WAY / sizeof *WAY; k++) {
        double tempo = 0.0, moves = 0.0;
        for (uint32_t run = 0; run < 40u; run++) {   /* (102 bpm is played as it is, 105 at half time: always) */
            double bpm = 60.0 + 3.0 * run, least = FOREVER, most = -FOREVER;
            fresh(run % ENVS);
            play(0.5 + chance());
            send_from(bpm, WAY[k].jitter);
            sender.bunch = WAY[k].bunch;
            mus_midi_start();
            play(2.0);
            for (uint32_t i = 0; i < 3500u; i++) {
                uint32_t n = mu_ck.n;
                play(0.0055);
                anew += mu_ck.n < n;
                high(&tempo, 100.0 * fabs((double)mus_view.tempo * half(bpm) / bpm - 1.0));
                low(&least, late());
                high(&most, late());
            }
            high(&moves, most - least);
        }
        sprintf(what, "%s: tempo off, %%, most", WAY[k].what);
        is(what, tempo, 0, 1.3);
        is("  its place moves about by, ms, most", moves, 0, 8.0 + 1000.0 * WAY[k].bunch);
    }
    is("160 steady senders taken for one that changes its tempo", anew, 0, 2);

    /* its clocks run on while its song stands, and Start or Continue is not in time with them */
    for (uint32_t run = 0; run < 240u; run++) {
        double bpm = 50.0 + run / 2u;
        if (fabs(bpm - 103.0) < 1.5)     /* (there either tempo is right) */
            continue;
        fresh(run % ENVS);
        send_from(bpm, 0.006);
        play(3.0 + chance());
        t = sender.next = secs() + chance() * 2.5 / bpm;
        sender.count = 0;
        if (run & 1u)
            mus_midi_continue();
        else
            mus_midi_start();
        play(0.3);
        lost += kick_lost(t);
        for (uint32_t i = 0; i < 700u; i++) {
            high(&place, fabs(late() + 3.0));
            play(0.0055);
        }
    }
    is("Start at any moment among running clocks: first kicks lost, of 240", lost, 0, 0);
    is("its place off from 0.3 s on, ms, most", place, 0, 6);
    lost = 0.0;
    for (uint32_t run = 0; run < 60u; run++) {
        fresh(run % ENVS);
        play(0.5 + chance());
        t = secs();
        if (run & 1u)
            send_from(50.0 + 2.0 * run, 0.006);
        mus_midi_continue();
        play(1.0);
        lost += kick_lost(run & 1u ? t : t + 0.3);
    }
    is("Continue as the very first thing, with clocks or none: kicks lost", lost, 0, 0);
    play(100.0);
    is("and it has begun to take turns after 100 s, loops", mu.turn, 1, 3);

    /* near the tempo above which it plays at half time it does not go to and fro */
    for (uint32_t run = 0; run < 32u; run++) {
        uint32_t worth;
        fresh(run % ENVS);
        play(chance());
        send_from(99.0 + 0.25 * run, 0.006);
        mus_midi_start();
        play(2.0);
        worth = mu_ck.worth;
        for (uint32_t i = 0; i < 600u; i++, worth = mu_ck.worth) {
            play(0.1);
            changes += mu_ck.worth != worth;
        }
    }
    is("99 to 107 bpm, a minute each: from full to half time and back", changes, 0, 0);
    changes = 0.0;
    for (uint32_t run = 0; run < 96u; run++) {       /* (nor when its tempo is turned to one near it) */
        uint32_t k = run % (sizeof WAY / sizeof *WAY), fast = run / 4u % 4u == 3u;
        fresh(run % ENVS);
        play(chance());
        send_from(fast ? 125.0 : 62.0 + run / 3u, WAY[k].jitter);
        sender.bunch = WAY[k].bunch;
        mus_midi_start();
        play(8.0 + chance());
        sender.bpm = fast ? 110.0 : 94.0 + 6.0 * chance();
        for (uint32_t i = 0; i < 800u; i++) {
            uint32_t worth = mu_ck.worth;
            play(0.0055);
            changes += mu_ck.worth != worth;
        }
    }
    is("turned to 94..100 bpm, or from 125 to 110: to half time or back", changes, 0, 0);
    fresh(0);
    send_from(92.0, 0.006);
    mus_midi_start();
    play(10.0);
    sender.bpm = 131.0;
    play(4.0);
    is("from 92 to 131: half of it", (double)mus_view.tempo, 65.0, 66.0);
    sender.bpm = 80.0;
    play(4.0);
    is("then to 80", (double)mus_view.tempo, 79.2, 80.8);
}

/* a song played in a cycle: its sender jumps back to its beginning again and again. That is not to be heard */
static void test_cycle(void)
{
    static const char *WAY[] = {"song position", "position, Continue", "Stop, position, Continue", "Stop, Start"};
    static const uint32_t BEATS[] = {4, 8, 16, 2, 3, 12};
    double t, again = 0.0, place = 0.0;
    char what[80];
    strcpy(where, "a cycle");
    dice = 13u;
    for (uint32_t way = 0; way < 4u; way++) {
        double kicks = 0.0, basses = 0.0, off[2] = {0}, least = FOREVER, most = 0.0;
        for (uint32_t run = 0; run < 18u; run++) {
            fresh(run % ENVS);
            turn(S_SWING, 0);
            send_from(62.0 + 2.0 * run, 0.004);
            sender.cycle = 24u * BEATS[run % 6u];
            sender.way = way;
            sender.early = run / 6u & 1u ? 0.012 : 0.0;
            mus_midi_start();
            play(150.0);
            for (uint32_t k = 0; k < jumps && jumped[k] < 149.0; k++) {
                uint32_t n = 0, b = 0;
                for (uint32_t i = after(DRUM, jumped[k] - 0.1); i < notes && book[i].t < jumped[k] + 0.1; i++)
                    if (book[i].part == DRUM && book[i].note == D_KICK) {
                        n++;
                        high(&off[BEATS[run % 6u] < 4u], 1000.0 * fabs(book[i].t - jumped[k] - 0.003));
                    }
                b = count(P_BASS, jumped[k] - 0.1, jumped[k] + 0.1);
                kicks += n != 1u;
                basses += b != 1u;
            }
            t = count(P_PAD, 5.0, 150.0);
            low(&least, t);
            high(&most, t);
        }
        sprintf(what, "%s: jumps without exactly one kick", WAY[way]);
        is(what, kicks, 0, 0);
        is("  without exactly one bass note", basses, 0, 0);
        is("  a kick there off its time, ms, most", off[0], 0, 6);
        is("  with cycles of 2 or 3 beats (it is known to come only then)", off[1], 0, 10);
        is("  pad notes in 145 s, least: the harmony goes on", least, 6, 40);
        is("  most: it is not struck anew", most, 6, 40);

        /* stopped by hand it stays stopped, and PLAY finds the song's place */
        fresh(way % ENVS);
        send_from(80.0, 0.004);
        sender.cycle = 192;
        sender.way = way;
        mus_midi_start();
        play(10.0);
        mus_play(0);
        for (uint32_t i = 0; i < 60u; i++) {
            play(0.5);
            again += mus_view.playing;
        }
        mus_play(1);
        play(0.5);
        high(&place, fabs(late() + 2.0));

        /* the player's notes come back at their places, also at the jump; and a key may be held over it */
        fresh(0);
        send_from(80.0, 0.004);
        sender.cycle = 192;
        sender.way = way;
        mus_midi_start();
        play(6.05);                      /* (the second cycle has just begun) */
        mus_key(60, 0.6f, 1);
        play(0.2);
        mus_key(60, 0.0f, 0);
        play(4.75);                      /* (a second before the third) */
        mus_key(67, 0.6f, 1);
        play(2.0);
        mus_key(67, 0.0f, 0);
        play(0.1);
        sprintf(what, "%s: a key held over it is kept with its length, s", WAY[way]);
        is(what, mu.kept[1].len / 16.0, 1.8, 2.1);
        t = mus_view.kept_hits;
        play(100.0);
        is("  notes left at the beginning and the end come back 7 times each", mus_view.kept_hits - t, 14, 14);
    }
    is("stopped by hand: it plays again by itself, of 240 looks", again, 0, 0);
    is("then PLAY: its place off, ms, most", place, 0, 6);

    /* Start: a song that runs goes on; one that stood begins from home */
    fresh(0);
    send_from(80.0, 0.004);
    mus_midi_start();
    play(70.0);
    mus_midi_start();
    sender.count = 0;
    play(0.1);
    is("Start in a song that runs: beats", mus_view.beats + (double)mus_view.beat, 0.05, 0.2);
    is("  pad notes that this moves", count(P_PAD, 70.0, secs()), 0, 0);
    mus_midi_stop();
    play(0.03);
    is("Stop: playing 30 ms later", mus_view.playing, 0, 0);
    play(1.0);
    mus_midi_start();
    sender.count = 0;
    play(0.5);
    is("Start: the chord is home", mu.chord, 0, 0);
    is("  pad notes", count(P_PAD, secs() - 0.5, secs()), 3, 5);
}

/* --------------------------------------------------------------------- the player's notes --- */
static void test_keys(void)
{
    double beat, bar, t, t0, got[12], vel[12];
    uint32_t i, n;
    strcpy(where, "keys");
    fresh(0);
    beat = 60.0 / 64.0;
    bar = 4.0 * beat;
    play(0.5);
    mus_key(60, 0.7f, 1);
    t = secs();
    play(0.5);
    is("stopped: a key sounds after, s", wait_for(P_KEYS, t), 0, 0.01);
    is("held until let go", book[after(P_KEYS, t)].len, 0, 0);
    mus_midi_key(67, 0.5f, 1);
    play(0.2);
    mus_key(60, 0.0f, 0);
    mus_midi_key(67, 0.0f, 0);
    play(0.02);
    is("let go: still sounding", sounding(ALL, secs()), 0, 0);
    is("sent: the panel's key, not the one from MIDI", sent[0x90] * 10 + sent[0x80], 11, 11);

    /* it comes round again */
    mus_play(1);
    t0 = secs();
    play(17.0 * bar);
    t0 += 17.0 * bar + 6.0 * beat / 4.0 + 0.030;     /* 30 ms after the seventh sixteenth of bar 18 */
    play(t0 - secs());
    mus_key(61, 0.9f, 1);
    t = secs();
    play(0.7);
    mus_key(61, 0.0f, 0);
    play(40.0 * bar);
    for (i = n = 0; i < notes; i++)
        if (book[i].part == P_KEPT && n < 12u) {
            got[n] = book[i].t - t;
            vel[n++] = 20.0 * log10((double)book[i].vel / 0.9);
            if (!fits(&book[i]))
                is("a kept note that does not fit", 1, 0, 0);
        }
    is("a note comes back, times", n, 6, 8);
    is("after, bars", got[0] / bar, 3.98, 4.0);
    is("drawn to the grid, of 30 ms late", 1000.0 * (4.0 * bar - got[0]), 16, 26);
    is("each time softer, dB: the first", vel[0], -3, -2);
    is("the last", (vel[n - 1u] - vel[0]) / (n - 1u), -2.7, -2.3);
    is("then it is gone: kept", mus_view.kept, 0, 0);

    /* KEEP */
    turn(S_KEEP, 1);
    t = secs();
    for (i = 0; i < 30u; i++) {
        mus_key((int32_t)(55u + i % 17u), 0.8f, 1);
        play(0.21);
        mus_key((int32_t)(55u + i % 17u), 0.0f, 0);
        play(0.1);
    }
    is("KEEP: 30 played, kept", mus_view.kept, 24, 24);
    play(60.0 * bar);
    is("60 bars later", mus_view.kept, 24, 24);
    for (i = after(P_KEPT, secs() - 4.0 * bar), n = 0, vel[0] = vel[1] = 0.0; i < notes; i++)
        if (book[i].part == P_KEPT) {
            low(&vel[0], 20.0 * log10((double)book[i].vel / 0.8));
            high(&vel[1], 20.0 * log10((double)book[i].vel / 0.8));
            n++;
        }
    is("in the last 4 bars, notes", n, 20, 24);
    is("all of them at, dB", vel[0], -4.5, -3.5);
    turn(S_KEEP, 0);
    play(36.0 * bar);
    is("KEEP off: they fade: kept", mus_view.kept, 0, 0);

    /* somebody plays, with notes that fit as well as with others: ten minutes each time, at any settings */
    n = 0;
    t = t0 = 0.0;                        /* seconds in which two notes rub; kept notes that do not fit */
    for (uint32_t run = 0; run < 15u; run++) {
        fresh(run % ENVS);
        dice = 99u + run;
        if (run >= ENVS)
            turn_any();
        turn(S_KEEP, run & 1u);
        turn(S_PULSE, run >> 1 & 1u);
        mus_play(1);
        while (secs() < 600.0) {
            int32_t k = 53 + (int32_t)(chance() * 27.0);
            k = chance() < 0.5 ? mus_snap(k) : k;
            mus_key(k, (float)(0.3 + 0.6 * chance()), 1);
            play(0.15 + 2.5 * chance() * chance());
            mus_key(k, 0.0f, 0);
            play(chance() < 0.2 ? 20.0 * chance() : 0.5 * chance());
        }
        for (i = 0; i < notes; i++)
            if (book[i].part == P_KEPT)
                t0 += !fits(&book[i]), n++;
        t += rubbing(secs());
    }
    is("15 times ten minutes of playing: kept notes that came", n, 6000, 30000);
    is("of them do not fit the harmony", t0, 0, 0);
    is("two notes rub, but the player's own, % of the time", t / 90.0, 0, 0.002);
    fresh(0);
    mus_play(1);

    /* PULSE */
    turn(S_PULSE, 1);
    t = secs();
    mus_key(65, 0.8f, 1);
    play(2.0 * bar);
    mus_key(65, 0.0f, 0);
    i = count(P_KEYS, t, FOREVER);
    is("PULSE: notes in 2 bars, one key held", i, 15, 20);
    is("they are kept too", mus_view.kept, 15, 20);
    play(2.0 * bar);
    is("let go: no more of them", count(P_KEYS, t, FOREVER) - i, 0, 0);
    mus_play(0);
    play(3.3);
    t = secs();
    mus_key(65, 0.8f, 1);
    play(4.0 * beat);
    is("stopped: the first at once, s", wait_for(P_KEYS, t), 0, 0.01);
    is("notes in 4 beats", count(P_KEYS, t, FOREVER), 7, 10);
    is("the second an eighth later, beats", (book[after(P_KEYS, t + 0.1)].t - t) / beat, 0.49, 0.53);
    is("softer", (double)book[after(P_KEYS, t + 0.1)].vel / 0.8, 0.4, 0.8);
    mus_key(65, 0.0f, 0);
    play(1.0);
    is("let go: sounding", sounding(ALL, secs()), 0, 0);

    /* any number of keys: a pedal holds more than there is room for; and more than there is room for in one block */
    fresh(0);
    play(0.5);
    for (int32_t k = 0; k < 24; k++) {
        mus_midi_key(40 + 2 * k, 0.6f, 1);
        play(0.05);
    }
    is("24 keys held: each has sounded", count(P_KEYS, 0.0, FOREVER), 24, 24);
    is("sounding, the oldest have made room", sounding(P_KEYS, secs()), 16, 16);
    for (int32_t k = 0; k < 24; k++)
        mus_midi_key(40 + 2 * k, 0.0f, 0);
    play(0.02);
    is("let go: sounding", sounding(ALL, secs()), 0, 0);
    for (int32_t k = 0; k < 40; k++)
        mus_key(40 + k, 0.6f, 1);
    for (int32_t k = 0; k < 40; k++)
        mus_key(40 + k, 0.0f, 0);
    play(0.1);
    is("40 keys down and up within a block: sounding", sounding(ALL, secs()), 0, 0);

    /* repeats while it is stopped, for as long as you like */
    fresh(0);
    turn(S_PULSE, 1);
    mus_key(60, 0.8f, 1);
    play(6.0 * 3600.0);
    t = secs() - 100.0 * bar;
    n = count(P_KEYS, t, FOREVER);
    is("PULSE stopped, six hours on: notes a bar", n / 100.0, 8.9, 9.1);
    i = after(P_KEYS, t);
    is("the same place 90 bars later, ms off", 1000.0 * (book[i + 810u].t - book[i].t - 90.0 * bar), -7, 7);
    mus_key(60, 0.0f, 0);

    /* a sender whose song jumps about, with a handful held: what waits does not heap up */
    fresh(0);
    turn(S_PULSE, 1);
    mus_play(1);
    for (int32_t k = 0; k < 16; k++)
        mus_midi_key(45 + 2 * k, 0.6f, 1);
    send_from(290.0, 0.0);
    mus_midi_start();
    for (n = i = 0; i < 4000u; i++) {
        mus_midi_song((uint32_t)(chance() * 32.0) * 2u);
        play(0.005);
        n = mu.nq > n ? mu.nq : n;
    }
    is("16 keys repeating, a song that jumps: notes waiting, most", n, 16, 30);

    /* SNAP's notes */
    n = 0;
    for (uint32_t root = 0; root < 12u; root++) {
        turn(S_ROOT, (int32_t)root);
        play(0.1);
        for (int32_t k = 0; k < 128; k++) {
            int32_t to = mus_snap(k);
            n += !(mus_view.field >> (uint32_t)to % 12u & 1u) || abs(to - k) > (k < 2 || k > 125 ? 3 : 2);
        }
    }
    is("mus_snap: notes that do not fit, or are far", n, 0, 0);
}

/* ------------------------------------------------------------------------ MIDI out --- */
static void test_midi(void)
{
    uint32_t n = 0;
    strcpy(where, "MIDI out");
    fresh(1);
    mus_play(1);
    play(5.0);
    is("notes sent", sent[0x90], 20, 999);
    /* a layer that is off is not sent */
    turn(S_BEAT, 0);
    midi_drums = 0;
    play(20.0);
    is("BEAT off: drum notes sent", midi_drums, 0, 0);
    turn(S_BEAT, 1);
    play(20.0);
    is("BEAT on again", midi_drums, 20, 999);
    turn(S_PAD, 0);
    play(0.1);
    for (uint32_t k = 0; k < 128u; k++)
        n += midi_on[2][k];
    is("PAD off: its notes left on", n, 0, 0);
    turn(S_PAD, 1);
    play(3.0);
    turn(S_MIDI_NOTES, 0);
    play(0.02);
    is("MIDI off: notes left on", midi_sounding(), 0, 0);
    turn(S_MIDI_NOTES, 1);
    play(5.0);
    is("on again", midi_sounding(), 3, 30);
    mus_play(0);
    play(0.2);
    is("STOP: notes left on", midi_sounding(), 0, 0);
    /* a wire too slow for the clock and all the notes: what goes on goes off again */
    midi_bad = 0;
    for (uint32_t run = 0; run < 6u; run++) {
        fresh(run % ENVS);
        wire_room = 8u << run % 3u;
        wire_slow = 70;                  /* (20 messages a second) */
        turn(S_MIDI_CLOCK, 1);
        turn(S_NOTES, 80);
        mus_play(1);
        play(60.0);
        n = sent[0x80];
        mus_play(0);
        play(5.0);
        is("a slow wire: notes gone off, in a minute", n, 20, 999);
        is("  STOP: notes left on", midi_sounding(), 0, 0);
    }
    is("  messages that are wrong", midi_bad, 0, 0);
    /* nobody listens */
    fresh(1);
    listens = 0;
    sent[0x90] = 0;
    mus_play(1);
    play(30.0);
    is("nobody listens: sent", sent[0x90], 0, 0);
    is("owed", mu.owed, 0, 0);
}

/* somebody at everything at once, and another machine's clock coming and going: what must hold whatever happens */
static void test_shake(void)
{
    uint32_t left = 0, owed = 0, queue = 0, on = 0, pads = 0, doubled = 0;
    double stays = 0.0;
    strcpy(where, "all at once");
    midi_bad = 0;
    for (uint32_t run = 0; run < 12u; run++) {
        double wrong = 0.0, t;               /* since when a note of the pad does not fit */
        fresh(run % ENVS);
        dice = 5u + run;
        for (uint32_t go = 0; go < 3000u; go++) {
            double r = chance() * 100.0;
            int32_t k = 48 + (int32_t)(chance() * 30.0);
            if (r < 5) turn(S_MIDI_NOTES, chance() < 0.7);
            else if (r < 15) turn(S_BEAT + (uint32_t)(chance() * 6.0), chance() < 0.6);
            else if (r < 20) turn(S_ENV, (int32_t)(chance() * 3.0));
            else if (r < 25) turn(S_ROOT, (int32_t)(chance() * 12.0));
            else if (r < 32) turn(S_NOTES, (int32_t)(chance() * 101.0));
            else if (r < 35) turn(S_DRIFT, (int32_t)(chance() * 101.0));
            else if (r < 38) turn(S_TEMPO, 40 + (int32_t)(chance() * 61.0));
            else if (r < 41) turn(S_PULSE, chance() < 0.5);
            else if (r < 43) turn(S_KEEP, chance() < 0.5);
            else if (r < 45) turn(S_MIDI_CLOCK, chance() < 0.5);
            else if (r < 50) mus_play(chance() < 0.8);
            else if (r < 52) mus_new(go);
            else if (r < 53) mus_home();
            else if (r < 55 && sender.on) sender.on = 0;
            else if (r < 55) send_from(30.0 + 200.0 * chance(), 0.006);
            else if (r < 57) mus_midi_start();
            else if (r < 58) mus_midi_continue();
            else if (r < 59) mus_midi_stop();
            else if (r < 60) mus_midi_song((uint32_t)(chance() * chance() * 16000.0));
            else if (r < 78) mus_key(k, 0.6f, 1);
            else if (r < 95) mus_key(k, 0.0f, 0);
            else mus_midi_key(k, 0.6f, chance() < 0.5);
            for (t = secs() + 0.5 * chance(); secs() < t;) {
                uint32_t off = 0, moves = 0;
                play(0.005);
                for (uint32_t i = 0; i < mu.nq; i++)
                    moves += mu.q[i].part == P_PAD;
                for (uint32_t v = 0; v < mu.npad; v++)
                    off += !(mus_view.field >> mu.pad[v] % 12u & 1u);
                if (!off || moves || !mus_view.playing)
                    wrong = secs();
                high(&stays, secs() - wrong);
                queue = mu.nq > queue ? mu.nq : queue;
                on = mu.non > on ? mu.non : on;
            }
        }
        sender.on = 0;
        mus_midi_stop();
        mus_play(0);
        for (int32_t k = 48; k < 78; k++) {
            mus_key(k, 0.0f, 0);
            play(0.006);
        }
        turn(S_MIDI_NOTES, 1);
        play(4.0);
        left += sounding(ALL, secs()) + midi_sounding();
        owed += mu.owed + mu.non + mu.nq;
        mus_play(1);
        play(8.0);
        pads += sounding(P_PAD, secs()) >= 3 && sounding(P_PAD, secs()) <= 5;
        doubled += twice;
    }
    is("MIDI messages that are wrong", midi_bad, 0, 0);
    is("notes held twice", doubled, 0, 0);
    is("a note of the pad that does not fit stays, s, most", stays, 0, 1.6);
    is("notes waiting, most: there is room for 60", queue, 10, 50);
    is("notes sounding, most: there is room for 56", on, 10, 50);
    is("STOP, keys up: notes left", left, 0, 0);
    is("and waiting or owed", owed, 0, 0);
    is("PLAY: runs of 12 in which the pad is there", pads, 12, 12);

    /* so quickly that the pad never gets where it goes: two of its voices could want to change places */
    doubled = 0;
    for (uint32_t run = 0; run < 60u; run++) {
        fresh(run % ENVS);
        dice = 3u + run * 17u;
        mus_play(1);
        play(1.0);
        for (uint32_t i = 0; i < 1000u; i++) {
            if (chance() < 0.5)
                turn(S_ROOT, (int32_t)(chance() * 12.0));
            else
                turn(S_NOTES, set_get(S_NOTES) == 5 ? 95 : 5);
            play(0.1 * chance());
        }
        doubled += twice;
    }
    is("ROOT and NOTES turned 60000 times in a hurry: held twice", doubled, 0, 0);
}

/* -------------------------------------------------------------------- saved and back --- */
static uint32_t score(double s)          /* the next s seconds in a number */
{
    uint32_t h = 2166136261u, i = notes;
    for (play(s); i < notes; i++)
        h = (h ^ (uint32_t)(book[i].t * 1000.0) ^ (book[i].part * 256u + book[i].note) << 20) * 16777619u;
    return h;
}
static uint32_t restored(const uint8_t *from, uint32_t n, uint32_t *kept)
{
    fresh(1);
    mus_restore(from, n);
    turn(S_KEEP, 1);
    play(0.1);
    if (kept)
        *kept = mus_view.kept;
    mus_play(1);
    return score(60.0);
}
static void test_saving(void)
{
    uint8_t to[512], broken[512];
    uint32_t n, kept, as_new, saved, wrong = 0;
    strcpy(where, "saving");
    as_new = restored(0, 0, 0);
    fresh(1);
    turn(S_KEEP, 1);
    mus_new(4711);
    mus_play(1);
    for (int32_t k = 0; k < 30; k++) {
        mus_key(50 + k % 13, 0.7f, 1);
        play(0.3);
        mus_key(50 + k % 13, 0.0f, 0);
        play(0.1);
    }
    n = mus_store(to, sizeof to);
    is("bytes", n, 20, 512);
    is("too little room: bytes", mus_store(broken, n - 1u), 0, 0);
    saved = restored(to, n, &kept);
    is("back: notes kept", kept, 24, 24);
    is("another music than as new", saved != as_new, 1, 1);
    is("the same again", restored(to, n, 0) == saved, 1, 1);
    is("what it would save now is the same", (fresh(1), mus_restore(to, n), turn(S_KEEP, 1), play(0.1),
       mus_store(broken, sizeof broken) == n && !memcmp(to, broken, n)), 1, 1);
    for (uint32_t m = 0; m < n; m++)     /* cut short anywhere: refused as a whole */
        wrong += (fresh(1), mus_restore(to, m), play(0.05), mus_view.kept) || mu_ask.seed[1] != mu_first_seed(1);
    is("cut short: taken all the same", wrong, 0, 0);
    wrong = 0;
    for (uint32_t i = 0; i < 6u; i++) {  /* or anything in it wrong */
        static const uint8_t AT[6] = {0, 1, 14, 15, 18, 19}, BY[6] = {9, 200, 25, 200, 99, 0};
        memcpy(broken, to, n);
        broken[AT[i]] = BY[i];
        wrong += (fresh(1), mus_restore(broken, n), play(0.05), mus_view.kept) || mu_ask.seed[1] != mu_first_seed(1);
    }
    is("anything wrong in it: taken all the same", wrong, 0, 0);
    memcpy(broken, to, n), memcpy(broken + n, to + n - 6u, 6), broken[14] = 25;
    fresh(1), mus_restore(broken, n + 6u), play(0.05);
    is("a note more than it can keep: notes kept", mus_view.kept, 0, 0);
    fresh(1), mus_restore(to, n), play(0.1);         /* (KEEP is off: they are there, and melt away) */
    is("KEEP off: notes kept", mus_view.kept, 24, 24);
    is("    and saved: bytes", mus_store(to, sizeof to), 15, 15);
    fresh(1);
    is("as new: mus_seed", mus_seed(1), 0, 0);
    mus_new(4711);
    is("NEW with 4711", mus_seed(1), 4711, 4711);
    is("the others keep theirs", mus_seed(0) + mus_seed(2), 0, 0);
    n = mus_store(to, sizeof to);
    fresh(1);
    mus_restore(to, n);
    is("saved and back", mus_seed(1), 4711, 4711);
    mus_home();
    is("HOME", mus_seed(1), 0, 0);
}

static void print_log(int argc, char **argv)
{
    uint32_t chord = 99;
    fresh((uint32_t)atoi(argv[2]));
    for (int i = 5; i < argc; i++)
        turn((uint32_t)atoi(argv[i]), strchr(argv[i], '=') ? atoi(strchr(argv[i], '=') + 1) : 0);
    if (argc > 4 && atoi(argv[4]))
        mus_new((uint32_t)strtoul(argv[4], 0, 0));
    dump = getenv("MIDI") != 0;
    play(1.0);                           /* (PLAY is pressed after a second) */
    mus_play(1);
    for (uint32_t i = 0; secs() < atof(argv[3]);) {
        play(0.001);
        if (mus_view.chord != chord)
            printf("chord %.4f %u, what fits: %03x\n", secs(), chord = mus_view.chord, mus_view.field);
        for (; i < notes; i++)
            printf("%s %.4f %u %u %.3f %.3f\n", book[i].part == DRUM ? "drum" : "note", book[i].t, book[i].part,
                   book[i].note, (double)book[i].vel, (double)book[i].len);
    }
}
int main(int argc, char **argv)
{
    setvbuf(stdout, 0, _IOLBF, 0);
    if (argc > 3 && !strcmp(argv[1], "log")) {
        print_log(argc, argv);
        return 0;
    }
    test_grid();
    test_tempo();
    test_follow();
    test_senders();
    test_cycle();
    test_tides();
    test_reactions();
    test_any_moment();
    test_twist();
    test_keys();
    test_midi();
    test_shake();
    test_saving();
    test_evenings();
    printf(bad ? "FAILED: %u\n" : "all passed\n", bad);
    return bad != 0;
}
