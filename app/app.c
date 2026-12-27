/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal
 * Copyright (C) 2026 clectric.audio */
/* vellomir: the keys, the knobs, the buttons and their lights, MIDI in, saving, and what a screen reader hears. The
 * music, the sound and the screen are in files of their own (vellomir.h). It started from fm1-base's template. Part of
 * the unity build (device/unity.c, host/plat_host.c), after the platform: gfx.c and announce.c are in scope.
 *
 * The rule for all of it (docs/DESIGN.md): what the player does is heard at once and stays as they set it; left alone,
 * nothing here calls for attention. Never a word, a letter or a number on the screen (cal.c: but in a test version). */
#include "fastmath.h"
#include "vellomir.h"
#include "beat.c"
#include "sound.c"
#include "music.c"
#include "keys.c"
#include "scene.c"
_Static_assert(APP_BLOCK <= 2u * HN, "sound.c makes 2 * HN frames at most in one go");

/* --------------------------------------------------------------- settings --- */
/* Each environment has a home: how it starts, until SAVE makes it how it is now. HOME goes back there. What the player
 * leaves is kept by itself, home or not, and is there again at the next start, also when the power just went. It is
 * saved KEEP_AFTER_MS after the last change (keys that change nothing do not put it off), as soon as the music stops,
 * and after KEEP_BY_MS when the changes never end */
#ifdef PLAT_RFM1                         /* (a host saves a project when it likes, and no flash wears) */
enum { WITH_BLE = 0, KEEP_AFTER_MS = 500, KEEP_BY_MS = 5000 };
#else
enum { WITH_BLE = FM1B_BLE, KEEP_AFTER_MS = 30000, KEEP_BY_MS = 120000 };
#endif
static int8_t home_v[ENVS][NSET];
static uint32_t home_seed[ENVS];         /* the music's too: 0 its first */
enum { BY_HAND, BY_PULSE, BYS };         /* the player changes something; PULSE repeats a key, and KEEP keeps that too */
static uint8_t unsaved;                  /* what differs from the flash: a bit for each of the two */
static uint32_t t_unsaved, t_changed[BYS];   /* since when, and when each last changed: neither puts off the other */
static void to_save(uint32_t by)
{
    t_changed[by] = plat_ms();
    if (!unsaved)
        t_unsaved = t_changed[by];
    unsaved |= (uint8_t)(1u << by);
}
static int save_due(void)
{
    uint32_t ms = plat_ms(), due = unsaved && ms - t_unsaved >= KEEP_BY_MS;
    for (uint32_t by = 0; by < BYS; by++)
        due |= (unsaved >> by & 1u) && ms - t_changed[by] >= KEEP_AFTER_MS;
    return (int)due;
}

static int8_t env_start(uint32_t env, uint32_t s)      /* what setting s starts from in this environment */
{
    for (uint32_t i = 0; i < 8u && ENV_DEF[env][i].s; i++)
        if (ENV_DEF[env][i].s == s)
            return ENV_DEF[env][i].v;
    return SET[s].def;
}
static void starts(int8_t to[ENVS][NSET])     /* every environment as it comes */
{
    for (uint32_t e = 0; e < ENVS; e++)
        for (uint32_t s = 0; s < NSET; s++)
            to[e][s] = env_start(e, s);
}
static int away(void)                    /* 1: this environment is not as its home is: SAVE is lit */
{
    uint32_t e = (uint32_t)set_get(S_ENV);
    for (uint32_t s = 0; s < NSET; s++)
        if (SET[s].own && set_v[e][s] != home_v[e][s])
            return 1;
    return mus_seed(e) != home_seed[e];
}

/* the saved object: this head, envs x sets settings, the same of the homes, the homes' seeds, then the music's own bytes
 * (mus_store). A later version has more settings (at the end) and more environments, and reads an older one's; what is
 * missing starts as new */
#define SAVE_MAGIC 0x324D4C56u           /* "VLM2" */
#define SAVE_MUS 512u
typedef struct {
    uint32_t magic;
    uint8_t sets, envs, rsv[2];
    uint8_t b[2u * ENVS * NSET + 4u * ENVS + SAVE_MUS];
} save_t;
#define SAVE_HEAD 8u
static save_t sav PLAT_POOL;

static int save(void)                    /* 0 = saved */
{
    uint8_t *p = sav.b;
    int bad;
    sav.magic = SAVE_MAGIC;
    sav.sets = NSET;
    sav.envs = ENVS;
    sav.rsv[0] = sav.rsv[1] = 0;
    memcpy(p, set_v, sizeof set_v);
    p += sizeof set_v;
    memcpy(p, home_v, sizeof home_v);
    p += sizeof home_v;
    memcpy(p, home_seed, sizeof home_seed);
    p += sizeof home_seed;
    p += mus_store(p, SAVE_MUS);
    bad = plat_store_save(OBJ_SETTINGS, &sav, SAVE_HEAD + (uint32_t)(p - sav.b));
    if (!bad)
        unsaved = 0;
    return bad;
}
static void rows(int8_t to[ENVS][NSET], const uint8_t *from)     /* a saved table: what is in range is taken */
{
    for (uint32_t e = 0; e < sav.envs && e < ENVS; e++)
        for (uint32_t s = 0; s < sav.sets && s < NSET; s++) {
            int8_t x = (int8_t)from[e * sav.sets + s];
            if (x >= SET[s].lo && x <= SET[s].hi)
                to[e][s] = x;
        }
}
static void load(void)                   /* what was saved, or the defaults when there is nothing or it is wrong */
{
    int got = plat_store_load(OBJ_SETTINGS, &sav, sizeof sav);
    uint32_t n = got < (int)SAVE_HEAD ? 0u : (uint32_t)got - SAVE_HEAD, v, head;
    int8_t all[ENVS][NSET];              /* (set_v gets them at once: the music reads it all the time) */
    starts(all);
    starts(home_v);
    memset(home_seed, 0, sizeof home_seed);
    unsaved = 0;
    v = n && sav.magic == SAVE_MAGIC ? (uint32_t)sav.sets * sav.envs : 0u;
    head = 2u * v + 4u * sav.envs;
    if (!v || head > n) {
        memcpy(set_v, all, sizeof set_v);
        mus_restore(0, 0);
        return;
    }
    rows(all, sav.b);
    memcpy(set_v, all, sizeof set_v);
    rows(home_v, sav.b + v);
    memcpy(home_seed, sav.b + 2u * v, 4u * (sav.envs < ENVS ? sav.envs : ENVS));
    mus_restore(sav.b + head, n - head);
}

/* --------------------------------------------------------------------- UI --- */
/* MIDI in is read in the audio interrupt (midi_in, below). What it and the main loop leave for each other: */
#define MI_SETS 128u
static volatile uint16_t mi_set[MI_SETS];    /* what programs and controllers ask for, in the order they came: the
                                              * setting, its value << 8. The interrupt puts, the main loop gets */
static volatile uint32_t mi_put, mi_got;
static volatile uint32_t mi_down[4], mi_kept[4];     /* the interrupt's: notes held; let go, but held by the pedal */
static volatile uint32_t mi_rest;            /* the main loop's: how often they were all to be let go */
static uint32_t mi_holds(uint32_t n) { return (mi_down[n >> 5] | mi_kept[n >> 5]) >> (n & 31u) & 1u; }

static const char *const NOTE_NAME[12] = {"C", "C SHARP", "D", "E FLAT", "E", "F", "F SHARP", "G", "A FLAT", "A",
                                          "B FLAT", "B"};
static struct {
    uint32_t keys, btn;                  /* held at the last input */
    volatile uint8_t note[NKEYS];        /* the note each held key plays, 0 none (midi_note looks at it too) */
    uint8_t prs[NKEYS];                  /* its pressure */
    uint32_t used;                       /* the held buttons that have done something with a knob, a key or by being held:
                                          * letting go of them does nothing */
    uint32_t t_down[NB], t_turn[NE];     /* when each button went down, each knob was last turned */
    uint32_t t_knobs;                    /* when the knobs were last looked at */
    uint8_t looking;                     /* Bluetooth MIDI devices: the scan's list is up (lib/btdev), */
    uint32_t t_look;                     /* last used then */
    uint32_t t_on;                       /* the start */
    uint32_t t_near;                     /* when the player last did something */
    uint32_t volume;                     /* MASTER as last seen */
    uint32_t kept_new[BYS];              /* mus_view's as last seen, */
    uint8_t playing;                     /* and that too */
    uint32_t loops[LOOPS_MAX], kept;     /* their hits as last seen, for the keys' lights */
    uint32_t t_glim[NKEYS];              /* when a key began to glimmer, 0 while it doesn't */
} ui;

static void text_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}
static void int_text(int32_t v, char *b)     /* signed, no padding */
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}

/* a short message, to a screen reader only (announce.c, fm1-reader): the screen shows no words */
void app_say(const char *a, const char *b)
{
    char t[48];
    uint32_t n = 0;
    if (!ann_on())
        return;
    for (; a && *a && n < 23u; n++)
        t[n] = *a++;
    if (b && *b) {
        t[n++] = ' ';
        while (*b && n < 47u)
            t[n++] = *b++;
    }
    t[n] = 0;
    ann_say(t, 0, ANN_NOW);
}

static void value_text(uint32_t s, int32_t v, char *t)       /* value v of setting s in words */
{
    t[0] = 0;
    if (s == S_ROOT)
        text_cat(t, NOTE_NAME[v]);
    else if (SET[s].lo == 0 && SET[s].hi == 1)
        text_cat(t, v ? "ON" : "OFF");
    else
        int_text(s == S_ENV ? v + 1 : v, t);
}
static void set_text(uint32_t s, char *t) { value_text(s, set_get(s), t); }      /* the one it has */

/* a screen reader that has just started listening (or asks) hears where things stand */
static void speak(void)
{
    static const uint8_t SAY[] = {S_TEMPO, S_DRIFT, S_NOTES, S_TONE, S_SPACE, S_WEAR};
    char t[120], v[12];
    if (ann_on() && ann_where()) {
        t[0] = 0;
        text_cat(t, APP_NAME);
        text_cat(t, mus_view.playing ? ". PLAYING. PLACE " : ". STOPPED. PLACE ");
        set_text(S_ENV, v);
        text_cat(t, v);
        for (uint32_t i = 0; i < sizeof SAY; i++) {
            text_cat(t, ". ");
            text_cat(t, SET[SAY[i]].name);
            text_cat(t, " ");
            set_text(SAY[i], v);
            text_cat(t, v);
        }
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(plat_ms());
}

static void touched(void) { ui.t_near = plat_ms(); }    /* the player is at it */

/* how near the player is: 1 for some seconds after they did something, then slowly to 0 */
#define NEAR_MS 6000u
#define LEAVE_MS 24000u
static float nearness(void)
{
    uint32_t t = plat_ms() - ui.t_near;
    if (t >= NEAR_MS + LEAVE_MS) {
        if (t >> 30)
            ui.t_near += 1u << 29;           /* (weeks: the clock must not come round to it) */
        return 0.0f;
    }
    return t <= NEAR_MS ? 1.0f : 1.0f - (float)(t - NEAR_MS) / (float)LEAVE_MS;
}

/* the settings to the sound (the music reads them itself) */
static void apply(void)
{
    snd.env = (uint32_t)set_get(S_ENV);
    snd.tone = set_frac(S_TONE);
    snd.space = set_frac(S_SPACE);
    snd.wear = set_frac(S_WEAR);
    for (uint32_t i = 0; i < NLAYERS; i++)
        snd.level[i] = set_get(S_BEAT + i) ? set_frac(S_BEAT_LEVEL + i) : 0.0f;
    snd.keys = set_frac(S_KEYS_LEVEL);
    snd.near = nearness();
}

static void ble_switch(int on)
{
    plat_ble_enable(on);
    ui.looking = 0;
}

/* a setting changed by the player's hand, by a controller or by a computer: heard at once, shown as a shape, said */
static void change(uint32_t s, int32_t v)
{
    char t[12];
    v = clamp(v, SET[s].lo, SET[s].hi);
    touched();
    if (v != set_get(s)) {
        *set_at(s) = (int8_t)v;
        to_save(BY_HAND);
        if (s == S_BLE)
            ble_switch(v);
        else if (s == S_ENV)                 /* (HOME went down in another place: it is not for this one) */
            ui.used |= ui.btn & 1u << B_HOME;
        apply();
    }
    set_text(s, t);                          /* (at its end too: the knob was turned, and that is as far as it goes) */
    app_say(SET[s].name, t);
    scn_show(s, set_frac(s));
}
/* from outside the same value may come many times: it is shown again, but not said */
static void change_to(uint32_t s, int32_t v)
{
    if (clamp(v, SET[s].lo, SET[s].hi) != set_get(s)) {
        change(s, v);
        return;
    }
    touched();
    scn_show(s, set_frac(s));
}

static uint32_t seed_now(void)               /* another one each time, never 0 */
{
    static uint32_t n;
    uint32_t x = plat_ms() * 2654435761u + ++n * 40503u + ui.keys;
    x ^= x >> 15;
    x *= 0x2C1B3C6Du;
    return (x ^ x >> 12) | 1u;
}

/* HOME: this environment as it was last saved, or as it starts (first: as it starts, even so), in one press, wherever it
 * has been taken; and what the player left in the air goes. The root stays, and what is not the environment's own */
static void home(int first)
{
    uint32_t e = (uint32_t)set_get(S_ENV), seed = first ? 0u : home_seed[e];
    int moved = mus_seed(e) != seed || (set_get(S_KEEP) && mus_view.kept);
    for (uint32_t s = 0; s < NSET; s++)
        if (SET[s].own) {
            int8_t v = first ? env_start(e, s) : home_v[e][s];
            moved |= set_v[e][s] != v;
            set_v[e][s] = v;
        }
    if (moved)
        to_save(BY_HAND);
    touched();
    apply();
    mus_home();
    if (seed)
        mus_new(seed);
    mi_rest++;                               /* (a note from MIDI whose end never came, too: a cable pulled) */
    scn_show(SHOW_HOME, 1.0f);
    app_say("HOME", first ? "AS IT CAME" : "");
}
/* SAVE: this is its home now */
static void settle(void)
{
    uint32_t e = (uint32_t)set_get(S_ENV), seed = home_seed[e];
    int8_t was[NSET];
    int ok;
    memcpy(was, home_v[e], NSET);
    memcpy(home_v[e], set_v[e], NSET);
    home_seed[e] = mus_seed(e);
    ok = save() == 0;
    if (!ok) {                               /* its home is where it was, and SAVE stays lit */
        memcpy(home_v[e], was, NSET);
        home_seed[e] = seed;
    }
    scn_show(ok ? SHOW_SAVED : SHOW_SAVE_FAILED, 1.0f);
    app_say(ok ? "SAVED" : "SAVE", ok ? "" : "FAILED");
}

int vellomir_ble_off(void) { return !set_get(S_BLE); }

/* HOME and REC: a Bluetooth MIDI device (FM1B_BLE_CENTRAL, lib/btdev): look for devices, then connect to the one
 * ALGORITHM picks, then let it go */
#define LOOK_MS 30000u                   /* left alone this long, it stops looking */
static void ble_device_say(void)
{
    char name[21];
    if (btdev_found(btdev_pick(), name, 0))
        app_say("DEVICE", name);
    else
        app_say("BLE", "SCANNING");
}
static void ble_device_button(void)
{
    int ev;
    if (!WITH_BLE || !FM1B_BLE_CENTRAL || !set_get(S_BLE)) {
        app_say("BLUETOOTH", "OFF");
        return;
    }
    scn_show(SHOW_LOOKING, 1.0f);
    ui.t_look = plat_ms();
    if (!btdev_busy() && !ui.looking) {
        ui.looking = 1;
        app_say("BLE", "SCANNING");
        return;
    }
    ev = btdev_save();
    ui.looking = 0;
    app_say(ev == BTDEV_CONNECTING ? btdev_word(ev) : "BLE", ev == BTDEV_CONNECTING ? btdev_name() : btdev_word(ev));
}

static void key_up(uint32_t k)
{
    uint32_t note = ui.note[k], i;
    if (!note)
        return;
    ui.note[k] = 0;
    ui.prs[k] = 0;
    for (i = 0; i < NKEYS && ui.note[i] != note; i++)
        ;
    if (i < NKEYS) {                         /* SNAP can give two keys one note: the last of them lets it go */
        ui.prs[i] = 255;                     /* (none a key has: the other one's pressure is sent again) */
        return;
    }
    snd_press((int32_t)note, 0.0f);          /* (with PULSE it may be silent just now: its pressure would stay) */
    if (mi_holds(note))                      /* it is held from MIDI too */
        return;
    mus_key((int32_t)note, 0.0f, 0);
}
static void key_down(uint32_t k)
{
    int32_t note = 53 + (int32_t)k + 12 * set_get(S_OCTAVE);      /* key 0 is F3 (MIDI 53) */
    uint32_t v = key_vel(k);
    touched();
    if (ui.btn >> B_HOME & 1u) {             /* HOME held: the root */
        ui.used |= 1u << B_HOME;
        change(S_ROOT, (5 + (int32_t)k) % 12);
        return;
    }
    if (set_get(S_SNAP))
        note = mus_snap(note);
    key_up(k);
    ui.note[k] = (uint8_t)note;
    mus_key(note, (float)v / 127.0f, 1);
}

/* The layers, HOME, ARP and REC act when they are let go, if nothing was done with them meanwhile: held, they give the
 * knobs or the keys another job. HOME held for long, and used for nothing: as it came */
#define HELD_MS 1500u
#define HOME_REC (1u << B_HOME | 1u << B_REC)
static void button_down(uint32_t k)
{
    touched();
    ui.used &= ~(1u << k);
    ui.t_down[k] = plat_ms();
    if (cal_button(k)) {                     /* (HOME with OCT- or OCT+, in a test version) */
        ui.used |= 1u << B_HOME;
    } else if (k <= B_GLO) {
        scn_show(S_BEAT + k, (float)set_get(S_BEAT + k));
    } else if (k == B_SAVE) {
        settle();
    } else if (k == B_SEQ) {
        mus_new(seed_now());
        to_save(BY_HAND);
        scn_show(SHOW_NEW, 1.0f);
        app_say("NEW", "");
    } else if (k == B_PLAY) {
        int on = !mus_view.playing;
        mus_play(on);
        scn_show(SHOW_PLAY, on ? 1.0f : 0.0f);
        app_say(on ? "PLAY" : "STOP", "");
    } else if (HOME_REC >> k & 1u && (ui.btn & HOME_REC) == HOME_REC) {      /* the two together, whichever was first */
        ui.used |= HOME_REC;
        ble_device_button();
    } else if (k == B_OCTDN || k == B_OCTUP) {
        change(S_OCTAVE, set_get(S_OCTAVE) + (k == B_OCTUP ? 1 : -1));
    }
}
static void button_held(void)            /* REC held for long: Bluetooth off or on */
{
    if (WITH_BLE && (ui.btn & ~ui.used) >> B_REC & 1u && plat_ms() - ui.t_down[B_REC] >= HELD_MS) {
        ui.used |= 1u << B_REC;
        change(S_BLE, !set_get(S_BLE));
    }
}
static void button_up(uint32_t k)
{
    touched();
    if (ui.used >> k & 1u)
        return;
    if (k <= B_GLO)
        change(S_BEAT + k, !set_get(S_BEAT + k));
    else if (k == B_HOME)
        home(plat_ms() - ui.t_down[k] >= HELD_MS);
    else if (k == B_ARP)
        change(S_PULSE, !set_get(S_PULSE));
    else if (k == B_REC)
        change(S_KEEP, !set_get(S_KEEP));
}

/* the button held that gives K1..K4 another job: HOME, or the first of the layers, or ARP. NB: none */
static uint32_t knob_button(void)
{
    if (ui.btn >> B_HOME & 1u)
        return B_HOME;
    for (uint32_t b = 0; b <= B_GLO; b++)
        if (ui.btn >> b & 1u)
            return b;
    return ui.btn >> B_ARP & 1u ? B_ARP : NB;
}
static void knob(uint32_t k, int32_t e)
{
    static const uint8_t SETTING[NE] = {S_TEMPO, S_DRIFT, S_ENV, S_NOTES, S_TONE, S_SPACE, S_WEAR};
    uint32_t s = SETTING[k], b, t = plat_ms(), n = (uint32_t)(e < 0 ? -e : e), ms = (t - ui.t_turn[k]) / n;
    int32_t step = ms < 10u ? 5 : ms < 20u ? 4 : ms < 40u ? 3 : 2;     /* a faster turn (ms a step) goes further */
    ui.t_turn[k] = t;
    touched();
    if (k == EN_ALGO && WITH_BLE && FM1B_BLE_CENTRAL && ui.looking) {
        ui.t_look = t;
        scn_show(SHOW_LOOKING, 1.0f);
        btdev_choose(btdev_pick() + e);
        ble_device_say();
        return;
    }
    if (k >= EN_K1 && k <= EN_K4 && (b = knob_button()) < NB) {
        s = b == B_HOME ? S_KEYS_LEVEL : b == B_ARP ? S_SWING : S_BEAT_LEVEL + b;
        ui.used |= ui.btn;                   /* (all that are held: none does anything more when it is let go) */
        if (b <= B_GLO && !set_get(S_BEAT + b))
            change(S_BEAT + b, 1);
    }
    if (s == S_ENV) {                        /* the places are a list, not an amount: after the last comes the first */
        if (t - ui.t_knobs < 3u * n)         /* (faster than a hand: one notch of a mouse wheel in RemoteFM1, which */
            e = e < 0 ? -1 : 1;              /* makes several clicks of it. It is one place) */
        change(s, (set_get(s) + e % ENVS + ENVS) % ENVS);
    } else {
        change(s, set_get(s) + (s == S_TEMPO ? e : e * step));
    }
}

/* ------------------------------------------------------------- the lights --- */
/* While the player is at it: the layers and switches that are on are lit, the notes that fit glow under the keys. Left
 * alone, all of it goes down to a glow, and only a key glimmers now and then where a loop's note comes round */
#define GLIMMER_MS 700u
static void glimmer(int32_t note)
{
    int32_t k = note - 53 - 12 * set_get(S_OCTAVE);
    while (k < 0)
        k += 12;
    while (k >= NKEYS)
        k -= 12;
    ui.t_glim[k] = plat_ms() | 1u;
}
static uint32_t green(uint32_t b)            /* PLAY's light is always its green one (its red one is for recording) */
{
    return b >> B_PLAY & 1u ? (b & ~(1u << B_PLAY)) | LED_PLAY_GREEN : b;
}
static void lights(void)
{
    uint32_t on = 0, fit = 0, home_key = 0, glim = 0, held = 0, ms = plat_ms(), k;
    int close = nearness() > 0.35f, glow = 1;
    for (k = 0; k < NLAYERS; k++)
        on |= (uint32_t)(set_get(S_BEAT + k) != 0) << k;
    on |= (uint32_t)(set_get(S_PULSE) != 0) << B_ARP | (uint32_t)(set_get(S_KEEP) != 0) << B_REC;
    on |= (uint32_t)(set_get(S_OCTAVE) < 0) << B_OCTDN | (uint32_t)(set_get(S_OCTAVE) > 0) << B_OCTUP;
    on |= (uint32_t)away() << B_SAVE | (uint32_t)(mus_view.playing != 0) << B_PLAY;
    for (k = 0; k < NKEYS; k++) {
        uint32_t pc = (5u + k) % 12u;
        fit |= (mus_view.field >> pc & 1u) << k;
        home_key |= (uint32_t)(pc == mus_view.root) << k;
        if (ui.t_glim[k] && ms + 1u - ui.t_glim[k] > GLIMMER_MS)
            ui.t_glim[k] = 0;
        glim |= (uint32_t)(ui.t_glim[k] != 0) << k;
        held |= (uint32_t)(ui.note[k] != 0) << k;
    }
    for (k = 0; k < LOOPS_MAX; k++)
        if (mus_view.loop[k].hits != ui.loops[k]) {
            ui.loops[k] = mus_view.loop[k].hits;
            if (snd.level[L_LOOPS] > 0.0f)   /* (off, they go round unheard) */
                glimmer(mus_view.loop[k].note);
        }
    if (mus_view.kept_hits != ui.kept) {
        ui.kept = mus_view.kept_hits;
        if (snd.keys > 0.0f)
            glimmer(mus_view.kept_note);
    }
    if (!mus_view.playing && !close) {       /* stopped and left: PLAY breathes, and that is all */
        uint32_t t = ms % 4000u;
        glow = t < 1300u ? 1 : t < 2600u ? 2 : t < 3300u ? 1 : 0;
        plat_lights(0, held, LED_PLAY_GREEN, 0, glow);
        plat_lights_mid(0, 0);
        return;
    }
    if (close) {
        plat_lights(green(on | ui.btn), held, green(~on & ((1u << NB) - 1u)), fit | glim, 2);
        plat_lights_mid(0, home_key | glim);
    } else {
        plat_lights(0, held, green(on), glim, 1);
        plat_lights_mid(0, 0);
    }
}

/* ------------------------------------------------------------------ input --- */
static void input(void)
{
    uint32_t keys, btn = plat_buttons(), k, v;
    int32_t e;
    int stopped;
    for (k = 0; k < NB; k++)
        if ((btn & ~ui.btn) >> k & 1u) {
            ui.btn |= 1u << k;
            button_down(k);
        }
    button_held();
    touch_poll();                            /* the sensed keys' presses, velocities and pressure */
    keys = touch_keys();
    for (k = 0; k < NKEYS; k++) {
        uint32_t bit = 1u << k;
        if ((keys & bit) && !(ui.keys & bit)) {
            key_down(k);
        } else if (!(keys & bit) && (ui.keys & bit)) {
            key_up(k);
        } else if (ui.note[k] && touch_pressure(k) != ui.prs[k]) {      /* pressure: poly aftertouch */
            touched();
            ui.prs[k] = touch_pressure(k);
            snd_press(ui.note[k], (float)ui.prs[k] / 127.0f);
            /* (the notes themselves: music.c sends them. Over a slow link the pressure leaves room for their ends) */
            if (set_get(S_MIDI_NOTES) && plat_midi_out_room(TO_USB | TO_BLE) > 32u)
                plat_midi_send(0xA00Au | (uint32_t)ui.note[k] << 16 | (uint32_t)ui.prs[k] << 24, TO_USB | TO_BLE);
        }
    }
    ui.keys = keys;
    for (k = 0; k < NE; k++)
        if ((e = plat_enc((int)k)) != 0)
            knob(k, e);
    ui.t_knobs = plat_ms();
    for (k = 0; k < NB; k++)                 /* last: what was done with a button in its last moment counts */
        if ((ui.btn & ~btn) >> k & 1u) {
            button_up(k);
            ui.btn &= ~(1u << k);
        }
    for (uint32_t to = mi_put, at; (at = mi_got) != to;) {   /* the settings from MIDI */
        mi_got = at + 1u;                    /* (first: from here on the interrupt leaves this one alone) */
        v = mi_set[at % MI_SETS];
        change_to(v & 0xFFu, (int8_t)(v >> 8));
    }
    v = mus_view.playing;                    /* (first: what was kept until it stopped is counted then) */
    stopped = ui.playing && !v;              /* by hand or from MIDI */
    ui.playing = (uint8_t)v;
    for (k = 0; k < BYS; k++)                /* with KEEP on what is played comes round for good: it is saved too */
        if (ui.kept_new[k] != mus_view.kept_new[k]) {
            ui.kept_new[k] = mus_view.kept_new[k];
            if (set_get(S_KEEP))
                to_save(k);
        }
    v = plat_master();
    if (plat_ms() - ui.t_on < 500u) {        /* (just switched on, its reading still moves to where it stands) */
        ui.volume = v;
    } else if ((v > ui.volume ? v - ui.volume : ui.volume - v) > 48u) {
        ui.volume = v;
        touched();
        scn_show(SHOW_VOLUME, (float)v / 4096.0f);
    }
    apply();
    lights();
    if (unsaved && (stopped || save_due()) && save()) {      /* (stopped: it may be switched off next) */
        t_changed[BY_HAND] = t_changed[BY_PULSE] = v = plat_ms();
        t_unsaved = v - (KEEP_BY_MS - KEEP_AFTER_MS);        /* it could not be written: once more after KEEP_AFTER_MS,
                                                              * whatever changes until then */
    }
}
void app_input_only(void) { input(); }

/* ---------------------------------------------------------------- MIDI in --- */
/* Audio interrupt. Notes on any channel but the ones the music sends on while it does (2 to 6 and 10: a computer that
 * sends back what it gets would play them twice), the settings' controllers on any channel, a program is an environment,
 * clock and transport */
static uint32_t mi_pedal, mi_sends, mi_rested;       /* the pedal; MIDI NOTES and mi_rest as last seen */
static int on_panel(uint32_t n)              /* a key of the panel holds this note */
{
    for (uint32_t k = 0; n && k < NKEYS; k++)
        if (ui.note[k] == n)
            return 1;
    return 0;
}
static void midi_note(uint32_t n, uint32_t v)
{
    uint32_t w = n >> 5, bit = 1u << (n & 31u);
    if (on_panel(n)) {                       /* it is that key's until it is let go: a computer that sends back what it
                                              * gets would strike it twice, and cut it short */
        mi_down[w] &= ~bit;
        mi_kept[w] &= ~bit;
        return;
    }
    if (v) {
        if (mi_holds(n))
            mus_midi_key((int32_t)n, 0.0f, 0);
        mi_down[w] |= bit;
        mi_kept[w] &= ~bit;
        mus_midi_key((int32_t)n, (float)v / 127.0f, 1);
    } else if (mi_down[w] & bit) {
        mi_down[w] &= ~bit;
        if (mi_pedal)
            mi_kept[w] |= bit;
        else
            mus_midi_key((int32_t)n, 0.0f, 0);
    }
}
static void midi_let_go(int all)             /* the notes the pedal held, or all of them */
{
    for (uint32_t n = 0; n < 128u; n++) {
        uint32_t w = n >> 5, bit = 1u << (n & 31u);
        if ((mi_kept[w] | (all ? mi_down[w] : 0u)) & bit && !on_panel(n))
            mus_midi_key((int32_t)n, 0.0f, 0);
    }
    for (uint32_t w = 0; w < 4u; w++) {
        mi_kept[w] = 0;
        if (all)
            mi_down[w] = 0;
    }
}
static void midi_set(uint32_t s, int32_t v)
{
    uint32_t i = mi_put, w = s | (uint32_t)(uint8_t)v << 8;
    while (i != mi_got) {                    /* does it wait there already? Then only its value is new */
        uint32_t q = mi_set[--i % MI_SETS] & 0xFFu;
        if (q == s) {
            mi_set[i % MI_SETS] = (uint16_t)w;
            return;
        }
        if (q == S_ENV || s == S_ENV)        /* (what came before a program is another place's) */
            break;
    }
    if (mi_put - mi_got < MI_SETS - 1u) {
        mi_set[mi_put % MI_SETS] = (uint16_t)w;
        mi_put++;
    }
}
static void midi_in(void)
{
    uint32_t pkt, sends = (uint32_t)set_get(S_MIDI_NOTES), leads = (uint32_t)set_get(S_MIDI_CLOCK);
    int port;
    if (mi_rested != mi_rest)                /* HOME: the pedal is up too (its end may never have come either) */
        mi_pedal = 0;
    if (mi_rested != mi_rest || (sends && !mi_sends))        /* (or: some channels are not listened to from here on, and
                                                              * a note may be held there) */
        midi_let_go(1);
    mi_rested = mi_rest;
    mi_sends = sends;
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xFFu, ch = (st & 15u) + 1u, d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu;
        int ours = sends && ((ch >= 2u && ch <= 6u) || ch == 10u);
        if (leads && st >= 0xF0u)            /* its own clock goes out: it follows none (a computer may send it back) */
            continue;
        switch (st >= 0xF0u ? st : st & 0xF0u) {
        case 0xF8u: mus_midi_clock(); break;
        case 0xFAu: mus_midi_start(); break;
        case 0xFBu: mus_midi_continue(); break;
        case 0xFCu: mus_midi_stop(); break;
        case 0xF2u: mus_midi_song(d1 | d2 << 7); break;
        case 0x90u:
        case 0x80u:
            if (!ours)
                midi_note(d1, (st & 0xF0u) == 0x90u ? d2 : 0u);
            break;
        case 0xA0u:
            if (!ours && mi_holds(d1))       /* (not what a computer sends back late, of a key let go) */
                snd_press((int32_t)d1, (float)d2 / 127.0f);
            break;
        case 0xD0u:
            if (!ours)
                snd_press(-1, (float)d1 / 127.0f);
            break;
        case 0xC0u:
            if (d1 < ENVS)
                midi_set(S_ENV, (int32_t)d1);
            break;
        case 0xB0u:
            if (d1 == 1u) {                  /* the modulation wheel: as the keys' pressure */
                snd_press(-1, (float)d2 / 127.0f);
            } else if (d1 == 64u) {
                mi_pedal = d2 >= 64u;
                if (!mi_pedal)
                    midi_let_go(0);
            } else if (d1 == 121u) {         /* all controllers as at the start: the pedal up, nothing pressed */
                mi_pedal = 0;
                midi_let_go(0);
                snd_press(-1, 0.0f);
            } else if (d1 == 120u || d1 >= 123u) {           /* all sound, all notes off (124 to 127 say so too) */
                midi_let_go(1);
            } else {
                for (uint32_t s = 0; s < NSET; s++)
                    if (SET[s].cc == d1 && d1)
                        midi_set(s, SET[s].lo + ((int32_t)d2 * (SET[s].hi - SET[s].lo) + 63) / 127);
            }
            break;
        default: break;
        }
    }
}

/* --------------------------------------------------------------- contract --- */
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    midi_in();
    mus_block(n);
    snd_render(lr, n, (float)master_q12 / 4096.0f);
}

void app_panic(void)
{
    mus_play(0);
    snd_panic();
}
/* A computer begins an update: asked at every pass until the answer is 0. The FM-1 starts anew after it, so what is not
 * saved yet is saved, and the music stops first: that lets go of its notes on the instruments that play along */
int app_update_begin(void)
{
    if (mus_view.playing) {
        mus_play(0);
        return 1;
    }
    if (unsaved)
        save();
    return 0;
}

void app_splash(void) { scn_splash(); }

void app_init(void)
{
    starts(set_v);                           /* (the music begins with a tempo: a MIDI clock may be there at once) */
    snd_init();
    mus_init(0x51F15EEDu);
    load();
    ui.t_near = plat_ms() - (1u << 29);      /* nobody yet */
    apply();
}

void app_ui_init(void)
{
    touch_on(1);                             /* velocity and pressure: the keys' readings on */
    ui.btn = ui.used = plat_buttons();       /* (one that is down already is not a press) */
    ui.t_on = plat_ms();
    cal_off();
    scn_init();
}

void app_frame(void)
{
    input();
    speak();
    if (WITH_BLE && FM1B_BLE_CENTRAL) {      /* looking: a device found is named at once (REC connects to it) */
        static int found;
        int n, ev;
        if (ui.looking && plat_ms() - ui.t_look >= LOOK_MS) {
            ui.looking = 0;                  /* (left alone: ALGORITHM is DRIFT again) */
            app_say("BLE", "SCAN ENDED");
        }
        n = ui.looking ? btdev_count() : 0;
        btdev_page(ui.looking && set_get(S_BLE));
        if (n > found && btdev_pick() < n)
            ble_device_say();
        found = n;
        while ((ev = btdev_event()) != BTDEV_NONE)   /* a device connected, given up or lost */
            if (ev == BTDEV_CONNECTED || ev == BTDEV_NO_ANSWER || ev == BTDEV_LOST) {
                app_say("DEVICE", btdev_word(ev));
                if (ev == BTDEV_CONNECTED)
                    scn_show(SHOW_LINKED, 1.0f);
            }
    }
    snd_work();
    scn_frame();
}

/* The platform's own screens (start-up trouble, update, restore, calibration) are written in text. With APP_SYS_TEXT
 * (app.h) the app draws their text, and here each line of it is a plain bar as long as the line, so they show no words
 * either. face: device/sys_text.c's SYS_S 0, SYS_B 1, SYS_BIG 2 */
static int32_t app_sys_h(int face) { return face == 2 ? 32 : 16; }
static int32_t app_sys_w(int face, const char *s)
{
    int32_t w = 0;
    while (*s++)
        w += face == 2 ? 12 : 6;
    return w > 200 ? 200 : w;
}
static void app_sys_text(int32_t x, int32_t y, int face, const char *s, uint16_t c)
{
    int32_t h = app_sys_h(face);
    cv_rect(x, y + h / 4, app_sys_w(face, s), h / 2, c);
}

/* ------------------------------------------------------------ companion --- */
/* the computer's side (fm1.toml companion = true: fm1-base/docs/COMPANION.md): what is saved is a file a page can
 * download and send back (app.h APP_FILE_OBJS); the platform checks a file whole before it saves it */
int app_file_busy(void) { return 0; }
void app_file_changed(uint32_t obj)      /* the computer replaced it: use it */
{
    int ble = set_get(S_BLE);
    if (obj != OBJ_SETTINGS)
        return;
    load();
    if (set_get(S_BLE) != ble)
        ble_switch(!ble);
    apply();
}
/* and every setting is a parameter with the setting's number */
const char *app_param_group(uint32_t g)
{
    static const char *const GROUP[2] = {"EACH PLACE", "ALWAYS"};
    return g < 2u ? GROUP[g] : 0;
}
int app_param(uint32_t i, plat_param_t *p)
{
    static const char *const SWITCH[2] = {"OFF", "ON"}, *const PLACE[ENVS] = {"1", "2", "3"};
    int sw;
    if (i >= NSET)
        return -1;
    sw = SET[i].lo == 0 && SET[i].hi == 1;
    p->id = (uint16_t)(i + 1u);
    p->type = sw || i == S_ROOT || i == S_ENV ? PLAT_PT_ENUM : PLAT_PT_NUMBER;
    p->labels = sw ? SWITCH : i == S_ROOT ? NOTE_NAME : i == S_ENV ? PLACE : 0;
    p->group = !SET[i].own;
    p->flags = 0;
    p->min = SET[i].lo;
    p->max = SET[i].hi;
    p->def = env_start((uint32_t)set_get(S_ENV), i);
    p->name = SET[i].name;
    p->unit = i == S_TEMPO ? "BPM" : 0;
    return 0;
}
int32_t app_param_get(uint32_t i) { return i < NSET ? set_get(i) : 0; }
int32_t app_param_set(uint32_t i, int32_t v)
{
    if (i < NSET)
        change_to(i, v);
    return app_param_get(i);
}

/* ------------------------------------------------- RemoteFM1's panel --- */
/* The names of the controls on the FM-1 that RemoteFM1 draws round the screen (never on the screen): the knobs SELECT
 * ALGO PRESETS K1..K4 MASTER, the buttons in plat.h's order, then the 16 white and 11 black keys. While a button is held
 * that gives a knob or the keys another job, their names say so. Ten characters at most, five draw best */
#ifdef PLAT_RFM1
static const char *const PANEL[8 + NB] = {"TEMPO", "DRIFT", "PLACE", "NOTES", "TONE", "SPACE", "WEAR", "LEVEL",
                                          "BEAT", "BASS", "PAD", "LOOPS", "VOICE", "DUST", "HOME", "SAVE", "PULSE",
                                          "NEW", "PLAY", "KEEP", "OCT-", "OCT+"};
[[clang::export_name("rfm1_labels_epoch")]] int32_t rfm1_labels_epoch(void)
{
    uint32_t b = knob_button();
    return b == B_HOME ? 2 : b <= B_GLO ? 3 : b == B_ARP ? 4 : 1;
}
[[clang::export_name("rfm1_label")]] const char *rfm1_label(int32_t which)
{
    static const char *const ROOT[12] = {"C", "C#", "D", "EB", "E", "F", "F#", "G", "AB", "A", "BB", "B"};
    static const uint8_t KEY[27] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26, 1, 3, 5, 8, 10, 13, 15, 17,
                                    20, 22, 25};     /* w0..w15, b0..b10: keys up from F3 */
    int32_t e = rfm1_labels_epoch();
    if (which >= 3 && which <= 6 && e > 1)           /* K1..K4 */
        return e == 2 ? "KEYS" : e == 3 ? "LEVEL" : "SWING";
    if (which >= 8 + NB && which < 8 + NB + 27)
        return e == 2 ? ROOT[(5 + KEY[which - 8 - NB]) % 12] : 0;
    return which >= 0 && which < 8 + NB ? PANEL[which] : 0;
}
#endif

#include "cal.c"                         /* (it looks at all of the above) */

/* ----------------------------------------------------------------- tests --- */
#ifdef PLAT_HOST
void app_host_reboot(void)               /* the simulator starts again: what an FM-1's RAM would have forgotten */
{
    memset(&ui, 0, sizeof ui);
    memset(set_v, 0, sizeof set_v);
    memset(home_v, 0, sizeof home_v);
    memset(home_seed, 0, sizeof home_seed);
    for (uint32_t i = 0; i < 4u; i++)
        mi_down[i] = mi_kept[i] = 0;
    unsaved = 0;
    mi_put = mi_got = mi_rest = mi_pedal = mi_sends = mi_rested = 0;
}
int app_expect(const char *what, int *got)
{
    if (!strncmp(what, "set.", 4)) {         /* set.N: setting N, from 1 (settings.h) */
        uint32_t s = (uint32_t)atoi(what + 4) - 1u;
        if (s >= NSET)
            return 0;
        *got = set_get(s);
    } else if (!strcmp(what, "playing"))
        *got = mus_view.playing;
    else if (!strcmp(what, "follows"))
        *got = mus_view.follows;
    else if (!strcmp(what, "beats"))
        *got = (int)mus_view.beats;
    else if (!strcmp(what, "tempo10"))       /* ten times the tempo */
        *got = (int)(mus_view.tempo * 10.0f + 0.5f);
    else if (!strcmp(what, "near100"))
        *got = (int)(nearness() * 100.0f + 0.5f);
    else if (!strcmp(what, "kept"))          /* the player's notes that come round */
        *got = mus_view.kept;
    else if (!strcmp(what, "kept_hits"))
        *got = (int)mus_view.kept_hits;
    else if (!strcmp(what, "away"))          /* this environment is not as its home is */
        *got = away();
    else if (!strcmp(what, "unsaved"))
        *got = unsaved != 0;
    else if (!strcmp(what, "update"))        /* a computer begins an update: what the app answers */
        *got = app_update_begin();
    else if (!strcmp(what, "play_red"))      /* PLAY's red light, lit or glowing */
        *got = (int)((lights_b | lights_db) >> B_PLAY & 1u);
    else if (!strcmp(what, "held"))          /* the player's notes that are down */
        *got = (int)mu.nheld;
    else if (!strncmp(what, "press.", 6))    /* how hard the sound has note N pressed, 0..127 */
        *got = sd_press[atoi(what + 6) & 127];
    else if (!strcmp(what, "looking"))       /* for Bluetooth MIDI devices */
        *got = ui.looking;
    else if (!strcmp(what, "prs"))           /* the pressure of the key held */
        for (uint32_t k = *got = 0; k < NKEYS; k++)
            *got += ui.prs[k];
    else
        return 0;
    return 1;
}
#endif

#undef FS                                /* (device/main_fm1.c, next in the unity build, has one of its own) */
