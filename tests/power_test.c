/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* The power goes, at any moment, and in the middle of a save: what the player left has to be there again.
 *
 * All of app/app.c runs here as on an FM-1, over the FM-1's own store (fm1-base's device/storage.c) and a model of its
 * flash, and somebody turns, presses and plays at random. Each start is a process of its own, so that nothing but the
 * flash is left of the one before. The sound and the picture are not made: nothing of them is saved.
 * tests/run_tests.sh builds it.
 *
 * Each line: ok or FAIL, what was measured, what it was, what it may be. It ends with 1 if anything failed. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

/* ---------------------------------------------------------------- the app --- */
#define FM1B_BLE 0                       /* (as in app/fm1.toml) */
#define FM1B_BLE_CENTRAL 0
#include "plat.h"
#undef PLAT_POOL
#define PLAT_POOL
#include "app.h"
#include "touch.h"
#include "btdev.h"
/* what it draws with, and says to a screen reader: nothing comes of it here */
#define RGB(r, g, b) ((uint16_t)(((r) >> 3) << 11 | ((g) >> 2) << 5 | (b) >> 3))
#define ANN_NOW 1u
static uint16_t swap16(uint32_t c) { return (uint16_t)(c >> 8 | c << 8); }
static void lcd_sync(void) {}
static void lcd_blit(uint32_t x, uint32_t y, uint32_t cols, uint32_t rows, const uint16_t *px)
{
    (void)x, (void)y, (void)cols, (void)rows, (void)px;
}
static void cv_rect(int32_t x, int32_t y, int32_t cols, int32_t rows, uint16_t c)
{
    (void)x, (void)y, (void)cols, (void)rows, (void)c;
}
static int ann_on(void) { return 0; }
static int ann_where(void) { return 0; }
static void ann_say(const char *a, const char *b, uint32_t how) { (void)a, (void)b, (void)how; }
static void ann_tick(uint32_t ms) { (void)ms; }
#include "app.c"
#include "../fm1-base/device/storage.c"

/* ----------------------------------------------------- what outlives a start --- */
/* what a player can leave, from where the app has it (and not from what it saves) */
typedef struct {
    int8_t set[ENVS][NSET], home[ENVS][NSET];
    uint32_t seed[ENVS], home_seed[ENVS], kept;
    struct { uint8_t note, vel, len, no; uint16_t tick; } note[MU_KEPT];     /* the ones that KEEP holds */
} left_t;
enum { PAST = 8192 };
static struct {
    uint8_t flash[2][ST_SECTOR];         /* the settings' two copies */
    double now, on, cut;                 /* milliseconds: the time, when this start was, when the power goes */
    uint32_t clock;                      /* what the FM-1's own clock began this start with */
    uint32_t steps, cut_step;            /* the flash's since this start; the one in which the power goes, 0 none, */
    double cut_at;                       /* and how far it gets, 0..1 */
    double broken, mended;               /* in between nothing can be written */
    left_t past[PAST];                   /* all that was left, one after another, and when it came to be so */
    double came[PAST];
    uint32_t n, dice;
    double t_saved, t_self, since;       /* when it was last saved, when it last began to by itself; from when to count */
    /* counted, over all of them */
    struct {
        uint32_t starts, torn, last, older, never, late, plays, home, saves, soon, fails, said;
        double oldest, longest, hours;
    } c;
} *w;
static uint32_t dice(uint32_t n)         /* 0..n-1 */
{
    w->dice ^= w->dice << 13, w->dice ^= w->dice >> 17, w->dice ^= w->dice << 5;
    return (uint32_t)((uint64_t)w->dice * n >> 32);
}
static double some(double from, double to) { return from + (to - from) * dice(1u << 24) / (1u << 24); }

static left_t left(void)
{
    left_t l;
    memset(&l, 0, sizeof l);
    memcpy(l.set, set_v, sizeof l.set);
    memcpy(l.home, home_v, sizeof l.home);
    memcpy(l.home_seed, home_seed, sizeof l.home_seed);
    for (uint32_t e = 0; e < ENVS; e++)
        l.seed[e] = mus_seed(e);
    l.kept = set_get(S_KEEP) && mu.home == mu_ask.home ? mu.nkept : 0u;      /* (without KEEP they fade, and HOME lets
                                                                              * them go) */
    for (uint32_t i = 0; i < l.kept; i++) {
        l.note[i].note = mu.kept[i].note, l.note[i].vel = mu.kept[i].vel;
        l.note[i].len = mu.kept[i].len, l.note[i].tick = mu.kept[i].tick;
    }
    return l;
}
static void look(void)                   /* it is remembered whenever it has changed */
{
    left_t l = left();
    if (w->n && !memcmp(&l, &w->past[(w->n - 1u) % PAST], sizeof l))
        return;
    w->past[w->n % PAST] = l;
    w->came[w->n++ % PAST] = w->now;
}

/* ------------------------------------------------------------------ the clock --- */
static double t_block;                   /* when the next block of sound is due */
static void off(void)                    /* the power goes */
{
    fflush(stdout);
    w->c.hours += (w->now - w->on) / 3600e3;
    _exit(0);
}
static double go(double ms)              /* time passes, for the music too; -> how much of it before the power goes */
{
    double from = w->now, to = from + ms;
    for (; t_block <= to && t_block <= w->cut; t_block += APP_BLOCK / 44.1) {
        w->now = t_block;
        midi_in();
        mus_block(APP_BLOCK);
    }
    w->now = to < w->cut ? to : w->cut;
    return to < w->cut ? 1.0 : (w->now - from) / ms;
}
uint32_t plat_ms(void) { return w->clock + (uint32_t)(w->now - w->on); }

/* ------------------------------------------------------------------ the flash --- */
/* What is cut off half way is neither what it was nor what it was to be: an erase takes all of the sector to 0 first
 * and then to 1, a write takes bits to 0, and no two cells are equally quick */
#define SAVE_MS 110.0                    /* a save is done by then: 40 to 90 ms to erase while the sound goes on
                                          * (plat.h), 3 for each 256 bytes at most */
static int asked;                        /* it has just been asked for: SAVE, or the music has stopped */
static void (*meanwhile)(void);          /* this happens in the middle of the next save */
static double step(double ms)            /* one step of it; -> how far it got when the power goes, else 2 */
{
    double got;
    if (++w->steps == w->cut_step) {
        w->now += ms * w->cut_at;
        return w->cut_at;
    }
    got = go(ms);
    return w->now < w->cut ? 2.0 : got;
}
static uint8_t *cells(uint32_t at, uint32_t n)
{
    return at >= 0xFC000u && at + n <= 0xFC000u + sizeof w->flash ? (uint8_t *)w->flash + (at - 0xFC000u) : 0;
}
static int st_read(uint32_t at, void *to, uint32_t n)
{
    if (!cells(at, n))
        return -1;
    memcpy(to, cells(at, n), n);
    return 0;
}
static int works(void) { return w->now < w->broken || w->now >= w->mended; }
static int st_erase(uint32_t at)
{
    uint8_t *p = cells(at, ST_SECTOR);
    double got;
    if (!p || at % ST_SECTOR)
        return -1;
    look();                                  /* (this is what is being saved) */
    if (meanwhile)
        meanwhile(), meanwhile = 0;
    if (!asked) {
        w->c.soon += w->now - w->t_self < 30e3 - 1.0;    /* (the FM-1's clock has whole milliseconds) */
        w->t_self = w->now;
    }
    if (!works() && dice(2)) {               /* (or it is the write that fails) */
        w->c.fails++;
        return -3;
    }
    if ((got = step(some(40.0, 90.0))) <= 1.0) {
        uint32_t even = dice(2);             /* (each cell in its own time, or the first ones first) */
        for (uint32_t i = 0; i < 8u * ST_SECTOR; i++) {
            double x = got * 3.0 - 2.0 * (even ? some(0.0, 1.0) : (double)i / (8.0 * ST_SECTOR));
            if (x > 0.0)
                p[i / 8u] = (uint8_t)((p[i / 8u] & ~(1u << i % 8u)) | (uint32_t)(x > 0.5) << i % 8u);
        }
        w->c.torn++;
        off();
    }
    memset(p, 0xFF, ST_SECTOR);
    return 0;
}
static int st_prog(uint32_t at, const void *from, uint32_t n)
{
    uint8_t *p = cells(at, n);
    double got;
    if (!p || at % 256u + n > 256u)
        return -1;
    if (!works()) {
        w->c.fails++;
        return -3;
    }
    got = step(some(0.4, 3.0));
    for (uint32_t i = 0; i < 8u * n; i++)
        if (!(((const uint8_t *)from)[i / 8u] >> i % 8u & 1u) && (got > 1.0 || some(0.0, 1.0) < got))
            p[i / 8u] &= (uint8_t)~(1u << i % 8u);
    if (got <= 1.0) {
        w->c.torn++;
        off();
    }
    return 0;
}
int plat_store_load(uint32_t obj, void *to, uint32_t max) { return st_load(obj, to, max); }
int plat_store_save(uint32_t obj, const void *from, uint32_t n)
{
    double t = w->now;
    int bad = st_save(obj, from, n);
    if (!bad)
        w->c.saves++, w->t_saved = w->now;
    w->c.longest = fmax(w->c.longest, w->now - t);
    return bad;
}

/* ------------------------------------------------------- the panel and the cables --- */
static uint32_t btn, keys, lit, master = 2000, wire[64], wire_in, wire_out;
static int32_t enc[NE];
static uint8_t vel[NKEYS], prs[NKEYS];
uint32_t plat_buttons(void) { return btn; }
uint32_t plat_keys(void) { return keys; }
int32_t plat_enc(int k) { int32_t e = enc[k]; enc[k] = 0; return e; }
uint32_t plat_master(void) { return master; }
void plat_lights(uint32_t b, uint32_t k, uint32_t dim_b, uint32_t dim_k, int glow)
{
    lit = b, (void)k, (void)dim_b, (void)dim_k, (void)glow;
}
void plat_lights_mid(uint32_t b, uint32_t k) { (void)b, (void)k; }
int plat_midi_in(uint32_t *p, int *port)
{
    if (wire_out == wire_in)
        return 0;
    *p = wire[wire_out++ % 64u], *port = PORT_USB;
    return 1;
}
void plat_midi_send(uint32_t p, uint32_t to) { (void)p, (void)to; }
uint32_t plat_midi_out_room(uint32_t to) { (void)to; return 60; }
void plat_ble_enable(int yes) { (void)yes; }
void touch_on(int yes) { (void)yes; }
void touch_poll(void) {}
uint32_t touch_keys(void) { return keys; }
uint8_t touch_vel(uint32_t k) { return vel[k]; }
uint8_t touch_vel_contact(uint32_t k) { return vel[k]; }
uint8_t touch_pressure(uint32_t k) { return prs[k]; }
int touch_sensed(uint32_t k) { (void)k; return 1; }
void btdev_page(int up) { (void)up; }
int btdev_event(void) { return BTDEV_NONE; }
const char *btdev_word(int ev) { (void)ev; return ""; }
int btdev_count(void) { return 0; }
int btdev_found(int i, char *name, int *rssi) { (void)i, (void)name, (void)rssi; return 0; }
int btdev_pick(void) { return 0; }
void btdev_choose(int i) { (void)i; }
int btdev_busy(void) { return 0; }
const char *btdev_name(void) { return ""; }
int btdev_save(void) { return BTDEV_NO_DEVICE; }

/* -------------------------------------------------------------- it is switched on --- */
static void tell(const char *what, const left_t *is, const left_t *was)      /* the first few that went wrong */
{
    if (w->c.said++ >= 5u)
        return;
    printf("      start %u: %s\n", (unsigned)w->c.starts, what);
    for (uint32_t e = 0; e < ENVS; e++) {
        for (uint32_t s = 0; s < NSET; s++) {
            if (is->set[e][s] != was->set[e][s])
                printf("        place %u: %s is %d, not %d\n", (unsigned)e + 1u, SET[s].name, is->set[e][s],
                       was->set[e][s]);
            if (is->home[e][s] != was->home[e][s])
                printf("        home %u: %s is %d, not %d\n", (unsigned)e + 1u, SET[s].name, is->home[e][s],
                       was->home[e][s]);
        }
        if (is->seed[e] != was->seed[e] || is->home_seed[e] != was->home_seed[e])
            printf("        place %u: it or its home has another music\n", (unsigned)e + 1u);
    }
    if (is->kept != was->kept || memcmp(is->note, was->note, sizeof is->note))
        printf("        KEEP: %u notes, not %u, or not the same\n", (unsigned)is->kept, (unsigned)was->kept);
}
static void on(void)
{
    const left_t *was = &w->past[(w->n - 1u) % PAST];
    double gone = w->now, since = 0.0, changed;
    left_t is;
    uint32_t k = w->n;
    w->c.starts++;
    w->on = w->now += some(100.0, 5000.0);
    w->clock = dice(4) ? dice(~0u) : 0u - dice(300000);      /* (it may come round to 0 while somebody plays) */
    w->t_self = -1e9;
    w->steps = 0;
    t_block = w->now;
    app_init();
    app_ui_init();
    go(0.0);                                 /* (a block of sound: the music takes its notes) */
    w->c.plays += mus_view.playing != 0;     /* (it waits for PLAY) */
    is = left();
    if (w->n) {
        while (k && w->n - k < PAST && memcmp(&is, &w->past[(k - 1u) % PAST], sizeof is))
            k--;
        if (!k || w->n - k >= PAST) {
            w->c.never++;
            tell("it never was like this. Before the power went:", &is, was);
        } else if (k == w->n) {
            w->c.last++;
        } else if (gone < w->broken || gone >= w->mended) {
            since = gone >= w->mended ? w->mended : 0.0;     /* (nothing could be saved before) */
            changed = fmax(since, w->came[(w->n - 1u) % PAST]);
            since = gone - fmax(since, w->came[k % PAST]);   /* how long it had not been like this any more */
            w->c.older++;
            w->c.oldest = fmax(w->c.oldest, since / 1000.0);
            if (gone - changed > 30e3 + SAVE_MS) {
                w->c.late++;
                tell("the last change was more than half a minute ago:", &is, was);
            }
        }
    }
    look();
}
static void start(void (*play)(void))    /* a start, until the power goes */
{
    pid_t child;
    int how;
    fflush(stdout);
    if ((child = fork()) == 0) {
        on();
        play();
        off();
    }
    if (child < 0 || waitpid(child, &how, 0) != child || !WIFEXITED(how) || WEXITSTATUS(how)) {
        printf("FAIL  start %u did not end as it should\n", (unsigned)w->c.starts);
        exit(1);
    }
}
static void fresh(uint32_t seed)         /* an FM-1 that has never saved anything */
{
    memset(w->flash, 0xFF, sizeof w->flash);
    w->now = w->broken = w->mended = 0.0;
    w->cut = 1e18, w->cut_step = 0;
    w->n = 0;
    w->dice = seed * 2654435761u | 1u;
}

/* ------------------------------------------------------------------- the hands --- */
static void pass(double ms)              /* once round the app's main loop */
{
    static int played;
    asked |= played && !mus_view.playing;
    played = mus_view.playing;
    app_input_only();
    look();
    asked = 0;
    go(ms);
    if (w->now >= w->cut)
        off();
}
static void rest(double ms)
{
    for (double to = w->now + ms; w->now < to;)
        pass(fmin(to - w->now + 0.01, 10.0));
}
static void down(uint32_t b) { asked = b == B_SAVE, btn |= 1u << b; pass(5.0); }
static void up(uint32_t b) { btn &= ~(1u << b); pass(5.0); }
static void tap(uint32_t b) { down(b); rest(some(20.0, 200.0)); up(b); }
static void turn(uint32_t k, int32_t n)
{
    for (double gap = some(3.0, 120.0); n; n -= n < 0 ? -1 : 1, rest(gap))
        enc[k] += n < 0 ? -1 : 1;
}
static void strike(uint32_t k) { vel[k] = (uint8_t)(1u + dice(127)), keys |= 1u << k; pass(3.0); }
static void let_go(uint32_t k) { keys &= ~(1u << k); pass(3.0); }
static void send(uint32_t st, uint32_t a, uint32_t b) { wire[wire_in++ % 64u] = st >> 4 | st << 8 | a << 16 | b << 24; }

/* what was not a place's home when the power went can still become it: SAVE is lit then, and does it */
static void to_home(void)
{
    uint32_t e = (uint32_t)set_get(S_ENV), moved = mus_seed(e) != home_seed[e], fails = w->c.fails, wrong;
    left_t was = left(), is;
    for (uint32_t s = 0; s < NSET; s++)
        moved |= SET[s].own && was.set[e][s] != was.home[e][s];
    rest(600.0);
    master = (master + 2048u) % 4096u;       /* (a touch: the lights are up) */
    rest(20.0);
    wrong = (lit >> B_SAVE & 1u) != moved;
    if (!works())
        return;
    tap(B_SAVE);
    if (w->c.fails != fails)                 /* (from just now on nothing can be written: SAVE stays lit) */
        return;
    wrong |= lit >> B_SAVE & 1u;
    turn(EN_K2, was.set[e][S_TONE] > 50 ? -2 : 2);
    tap(B_SEQ);
    wrong |= !(lit >> B_SAVE & 1u);
    tap(B_HOME);
    is = left();
    for (uint32_t s = 0; s < NSET; s++)
        wrong |= SET[s].own && is.set[e][s] != was.set[e][s];
    w->c.home += wrong || is.seed[e] != was.seed[e];
}
static void something(void)
{
    static const uint8_t HELD[8] = {B_FX, B_SEL, B_ENV, B_LFO, B_EDIT, B_GLO, B_ARP, B_HOME};
    uint32_t k = dice(NKEYS), b = HELD[dice(8)], n = 1u + dice(8);
    int32_t clicks = 1 + (int32_t)dice(12);
    clicks = dice(2) ? clicks : -clicks;
    switch (dice(24)) {
    case 0: case 1: case 2: case 3: turn(dice(NE), clicks); break;
    case 4: turn(EN_PRESET, clicks); break;
    case 5: case 6:                          /* a button held gives the knobs another job, */
        down(b);
        rest(some(0.0, 300.0));
        turn(EN_K1 + dice(4), clicks);
        up(b);
        break;
    case 7:                                  /* HOME held the keys too, or it is held for long */
        down(B_HOME);
        if (dice(2))
            strike(k), rest(some(10.0, 400.0)), let_go(k);
        else
            rest(1700.0);
        up(B_HOME);
        break;
    case 8: tap(B_FX + dice(6)); break;
    case 9: tap(B_SEQ); break;
    case 10: tap(B_REC); break;
    case 11: tap(B_ARP); break;
    case 12: tap(B_PLAY); break;
    case 13: tap(B_SAVE); break;
    case 14: tap(B_HOME); break;
    case 15: tap(dice(2) ? B_OCTUP : B_OCTDN); break;
    case 16: case 17: case 18: case 19:      /* some notes, short or long, and now and then a key stays down */
        for (; n; n--, k = dice(NKEYS)) {
            strike(k);
            rest(some(30.0, dice(8) ? 700.0 : 9000.0));
            if (dice(20))
                let_go(k);
            rest(some(0.0, 900.0));
        }
        break;
    case 20:                                 /* leaning on the ones that are down, then all of them up */
        for (k = 0; k < NKEYS; k++)
            prs[k] = (uint8_t)dice(128);
        rest(some(10.0, 2000.0));
        if (dice(2))
            keys = 0;
        break;
    case 21:                                 /* from MIDI: a setting, a place, a note */
        send(0xB0u, SET[dice(NSET)].cc, dice(128));
        rest(some(1.0, 500.0));
        if (!dice(3))
            send(0xC0u, dice(ENVS), 0);
        send(0x90u, 36u + k, 1u + dice(127));
        rest(some(20.0, 1500.0));
        send(0x80u, 36u + k, 0);
        break;
    case 22: app_param_set(dice(NSET), (int32_t)dice(120) - 5); break;       /* from a computer's page: a setting, */
    default:                                 /* or all of it as it was last saved, read before and sent back */
        if (!dice(4)) {
            static uint8_t file[PLAT_STORE_MAX];
            int got = st_load(OBJ_SETTINGS, file, sizeof file);
            asked = 1;
            if (got > 0 && !plat_store_save(OBJ_SETTINGS, file, (uint32_t)got))
                app_file_changed(OBJ_SETTINGS);
        }
    }
}
static void changing_nothing(double ms)  /* keys, unless KEEP is on, and MASTER */
{
    if (set_get(S_KEEP))
        keys = 0;
    for (double to = w->now + ms; w->now < to; rest(some(0.0, 4e3))) {
        uint32_t k = dice(NKEYS);
        if (!set_get(S_KEEP))
            strike(k), rest(some(30.0, 900.0)), let_go(k);
        if (!dice(4))
            master = dice(4097);
    }
}
static void anything(void)               /* until the power goes */
{
    uint32_t how = dice(3);                  /* half a minute or more after a change, or at some time, or in a save */
    if (w->now >= w->mended && !dice(8))     /* (for a while nothing can be written) */
        w->broken = w->now + some(0.0, 100e3), w->mended = w->broken + some(0.0, 100e3);
    if (how == 1)
        w->cut = w->now + 1e3 + some(0.0, 400e3);
    if (how == 2)
        w->cut_step = 1u + dice(16), w->cut_at = some(0.0, 1.0);
    if (!dice(3))
        to_home();
    if (dice(3))
        tap(B_PLAY);
    for (uint32_t n = how ? ~0u : 1u + dice(10); n--;) {     /* (mostly it goes on, but there are moments of rest) */
        uint32_t x = dice(100);
        something();
        rest(x < 75u ? some(0.0, 3e3) : x < 90u ? some(3e3, 20e3) : x < 98u ? some(20e3, 60e3) : some(60e3, 400e3));
    }
    changing_nothing(some(30.1e3, 60e3));
}

/* ------------------------------------------------------------------------ the runs --- */
static int failed;
static void check(const char *what, double v, double lo, double hi)
{
    int ok = v >= lo && v <= hi;
    printf("%s  %-76s %8.2f  (%g .. %g)\n", ok ? "ok  " : "FAIL", what, v, lo, hi);
    failed |= !ok;
}
static double changed(void) { return w->came[(w->n - 1u) % PAST]; }          /* the last time that anything did */

/* one save, and the power goes in each of its steps, at once or later in it, whichever copy it writes */
static uint32_t at_step;
static double how_far;
static void change_it(void) { turn(EN_K2, 1); rest(500.0); }
static void save_it(void) { change_it(); tap(B_SAVE); }
static void cut_it(void)
{
    change_it();
    w->cut_step = w->steps + at_step, w->cut_at = how_far;
    tap(B_SAVE);
}
static void one_save(void)
{
    uint32_t tried = 0, before = 0, after = 0, wrong = 0, steps = 1;
    for (uint32_t copy = 0; copy < 2u; copy++)
        for (at_step = 1; at_step <= steps; at_step++)
            for (uint32_t k = 0; k <= 12u; k++, tried++) {
                memset(&w->c, 0, sizeof w->c);
                fresh(tried + 1u);
                for (uint32_t i = 0; i <= copy; i++)
                    start(save_it);
                steps = w->steps, how_far = k / 12.0;
                start(cut_it);
                w->cut_step = 0, w->c.last = w->c.older = w->c.saves = 0;
                start(save_it);              /* (on() looks at what is there. The next save has to work) */
                before += w->c.older, after += w->c.last;
                w->c.last = 0;
                start(change_it);
                wrong += w->c.torn != 1u || w->c.never || w->c.late || w->c.saves != 1u || w->c.last != 1u;
            }
    check("a save, cut off in each of its steps after any part of it: tried", tried, 26.0 * steps, 26.0 * steps);
    check("  as it was before this save", before, tried - 2.0, tried - 2.0);
    check("  as it is now (cut off just when it was done)", after, 2, 2);
    check("  something else, or the next save does not work", wrong, 0, 0);
}

/* when it is saved */
static void one_more(void) { turn(EN_K2, w->n & 1u ? 1 : -1); w->since = changed(); }
static void keys_only(void)              /* a change, then nothing but keys */
{
    tap(B_PLAY);
    one_more();
    for (double to = w->now + 300e3; w->now < to; rest(1500.0))
        strike(5), rest(300.0), let_go(5);
}
static void no_end(void)                 /* a knob that does not rest until it is saved */
{
    double first;
    one_more();
    first = w->since;
    for (double to = w->now + 300e3; !w->c.saves && w->now < to; rest(2000.0))
        one_more();
    w->since = first;
    rest(300e3);
}
static void stop_it(void)                /* the music is stopped */
{
    tap(B_PLAY);
    one_more();
    rest(1000.0);
    w->since = w->now;
    tap(B_PLAY);
    rest(300e3);
}
static void stop_it_from_midi(void)      /* a computer stops it */
{
    tap(B_PLAY);
    one_more();
    rest(1000.0);
    w->since = w->now;
    send(0xFCu, 0, 0);
    rest(300e3);
}
static void cannot(void)                 /* for three quarters of a minute nothing can be written */
{
    w->broken = w->now, w->mended = w->now + 45e3;
    one_more();
    rest(300e3);
}
static void cannot_once(void)            /* it fails once, and from then on a knob does not rest */
{
    double first;
    w->broken = w->now, w->mended = w->now + 31e3;
    one_more();
    first = w->since;
    rest(32e3);
    for (double to = w->now + 300e3; !w->c.saves && w->now < to; rest(3000.0))
        one_more();
    w->since = first;
}
static void cannot_now(uint32_t b)       /* STOP or SAVE, just when nothing can be written, and then nobody is there */
{
    tap(B_PLAY);
    one_more();
    rest(1000.0);
    w->broken = w->now, w->mended = w->now + 5e3;
    tap(b);
    rest(300e3);
}
static void cannot_stop(void) { cannot_now(B_PLAY); }
static void cannot_save(void) { cannot_now(B_SAVE); }
static void home_again(void)             /* NEW, and once that is saved HOME: nothing but the music is another one */
{
    tap(B_SEQ), rest(40e3);
    tap(B_HOME);
    w->since = changed();
    rest(300e3);
}
static void home_kept(void)              /* KEEP, a note, and once that is saved HOME: nothing but the note goes */
{
    tap(B_PLAY), tap(B_REC);
    strike(9), rest(500.0), let_go(9), rest(40e3);
    tap(B_HOME), rest(20.0);
    w->since = changed();
    rest(300e3);
}
static void kept_on(void)                /* some notes with KEEP, then an hour of nothing but the music */
{
    tap(B_PLAY), tap(B_REC);
    for (uint32_t k = 0; k < 9u; k++)
        strike(k), rest(1500.0), let_go(k), rest(20.0);
    w->since = changed();
    rest(3600e3);
}
static void stays_down(void)             /* a key goes down and stays there */
{
    tap(B_PLAY), tap(B_REC), rest(5e3);
    strike(9), rest(20.0);
    w->since = changed();
    rest(300e3);
}
static void end_note(void) { send(0x80u, 62, 0); }
static void held_on(void)                /* a key is held when the music is stopped: its note is longer than was saved */
{
    tap(B_PLAY), tap(B_REC);
    strike(9), rest(1000.0);
    tap(B_PLAY), rest(1000.0);
    let_go(9), rest(20.0);
    w->since = changed();
    rest(300e3);
}
static void note_ends(void)              /* SAVE, and while it is written a note ends: it is longer than was saved */
{
    tap(B_PLAY), tap(B_REC);
    send(0x90u, 62, 100), rest(1000.0);
    meanwhile = end_note;
    tap(B_SAVE), rest(20.0);
    w->since = changed();
    rest(300e3);
}
static void pulsed(void)                 /* a key that PULSE repeats for ten minutes: each time another note is kept */
{
    tap(B_PLAY), tap(B_REC), tap(B_ARP);
    strike(9), rest(600e3), let_go(9), rest(20.0);
    w->since = changed();
    rest(300e3);
}
static void pulsed_and_more(void)        /* and meanwhile a knob is turned */
{
    double knob;
    tap(B_PLAY), tap(B_REC), tap(B_ARP);
    strike(9), rest(10e3);
    one_more();
    knob = w->since;
    for (double to = w->now + 300e3; !w->c.saves && w->now < to;)
        rest(10.0);
    w->since = knob;
}
static void nobody(void) { rest(3600e3); }
static void when(void)
{
    static const struct { void (*play)(void); const char *what; double lo, hi, times; } CASE[] = {
        {keys_only, "a change, then only keys: saved how long after it, seconds", 30, 30.2, 1},
        {no_end, "changes without an end: saved how long after the first, seconds", 120, 120.2, 1},
        {stop_it, "a change, then STOP: saved how long after STOP, seconds", 0, 0.2, 1},
        {stop_it_from_midi, "a change, then a computer's Stop: saved how long after that, seconds", 0, 0.2, 1},
        {cannot, "it cannot be written for 45 s: saved how long after the change, seconds", 60, 60.3, 1},
        {cannot_once, "it fails once, then changes without an end: saved how long after the first, s", 60, 60.3, 1},
        {cannot_stop, "a change, and a STOP that cannot be written: saved how long after it, s", 31, 31.6, 1},
        {cannot_save, "a change, and a SAVE that cannot be written: saved how long after it, s", 30, 30.2, 1},
        {home_again, "NEW, and HOME when that is saved: saved how long after HOME, seconds", 30, 30.2, 2},
        {home_kept, "KEEP, a note, and HOME when that is saved: saved how long after HOME, s", 30, 30.2, 2},
        {kept_on, "KEEP: saved how long after the last note, seconds", 30, 30.2, 1},
        {stays_down, "KEEP, and a key that stays down: saved how long after it went down, seconds", 30, 30.2, 1},
        {held_on, "KEEP, and a key held over STOP: saved how long after it, seconds", 30, 30.2, 2},
        {note_ends, "KEEP, SAVE, and a note ends while it is written: saved how long after it, s", 30, 30.2, 2},
        {pulsed, "KEEP, and PULSE repeats a key for ten minutes: saved how long after the last, s", 30, 30.2, 6},
        {pulsed_and_more, "KEEP, PULSE repeats a key, and a knob turns: saved how long after the knob, s", 30, 30.2, 1},
    };
    for (uint32_t i = 0; i < sizeof CASE / sizeof *CASE; i++) {
        memset(&w->c, 0, sizeof w->c);
        fresh(i + 1u);
        start(CASE[i].play);
        check(CASE[i].what, (w->t_saved - w->since) / 1000.0, CASE[i].lo, CASE[i].hi);
        check("  how often, though it is left on for long after that", w->c.saves, CASE[i].times, CASE[i].times);
    }
    w->c.saves = 0;
    start(nobody);
    check("switched on and left alone for an hour: saved how often", w->c.saves, 0, 0);
}

/* half a minute after a change the power goes: each setting alone, */
static uint32_t which;
static void only_this(void)
{
    app_param_set(which, set_get(which) == SET[which].hi ? SET[which].lo : SET[which].hi);
    rest(30.2e3);
}
/* and HOME, with SAVE or STOP in the next moment, before the music has let go of the notes that KEEP held */
static void home_and(void)
{
    tap(B_PLAY), tap(B_REC);
    strike(9), rest(500.0), let_go(9), rest(31e3);
    down(B_HOME);
    btn = 0, pass(how_far);
    btn = 1u << (which & 1u ? B_SAVE : B_PLAY), pass(how_far);
    rest(200.0);
}
static void look_only(void) {}           /* (on() does) */
static uint32_t there(void (*play)(void), uint32_t times)    /* how often everything is there again */
{
    uint32_t n = 0;
    for (which = 0; which < times; which++) {
        memset(&w->c, 0, sizeof w->c);
        fresh(which + 1u);
        how_far = some(0.1, 6.0);
        start(play);
        start(look_only);
        n += w->n > 1u && w->c.last == 1u;
    }
    return n;
}

int main(void)
{
    enum { WORLDS = 20, STARTS = 50, TIMES = WORLDS * STARTS };
    w = mmap(0, sizeof *w, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (w == MAP_FAILED) {
        perror("mmap");
        return 1;
    }
    one_save();
    when();
    check("one setting is changed, half a minute later the power goes: it is there again", there(only_this, NSET), NSET,
          NSET);
    check("KEEP, HOME, and SAVE or STOP in the next moment: the notes are gone for good", there(home_and, 60), 60, 60);
    memset(&w->c, 0, sizeof w->c);
    for (uint32_t k = 1; k <= WORLDS; k++) {
        fresh(k);
        for (uint32_t i = 0; i < STARTS; i++) {
            w->cut = 1e18, w->cut_step = 0;
            start(anything);
        }
    }
    check("somebody plays at random, hours", w->c.hours, 10, 1e9);
    check("  the power goes, times", w->c.starts, TIMES, TIMES);
    check("    in the middle of a save", w->c.torn, TIMES / 5, TIMES);
    check("  everything is there again, to the last change", w->c.last, TIMES / 4, TIMES);
    check("  everything as it was a little before that", w->c.older, TIMES / 5, TIMES);
    check("    how long before the power went that was over, seconds at most", w->c.oldest, 30, 120.3);
    check("    though the last change was more than half a minute ago", w->c.late, 0, 0);
    check("  something is there that never was", w->c.never, 0, 0);
    check("  the music does not wait for PLAY", w->c.plays, 0, 0);
    check("  SAVE is not lit for what is not home yet, or does not make it home", w->c.home, 0, 0);
    check("  saves", w->c.saves, TIMES, 1e9);
    check("    by itself, less than half a minute after the last", w->c.soon, 0, 0);
    check("    the longest, milliseconds", w->c.longest, 8, SAVE_MS);
    check("    how often it could not be written", w->c.fails, TIMES / 50, 1e9);
    return failed;
}
