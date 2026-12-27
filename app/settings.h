/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* Every setting vellomir has, in one table: docs/SETTINGS.md is the same list in words. A setting's number (its place
 * here, counted from 1) and its MIDI controller never change and are never used again; new ones go at the end; 80 at
 * most (what a host app shows). The environments have numbers, and no names. */
#pragma once
#include <stdint.h>

enum { ENVS = 3 };                       /* the environments */
/* the layers, in the order of their buttons (FX SEL ENV LFO EDIT GLO) */
enum { L_BEAT, L_BASS, L_PAD, L_LOOPS, L_VOICE, L_DUST, NLAYERS };

enum {
    S_ENV,                                                                             /* 1 */
    S_TEMPO, S_DRIFT, S_NOTES, S_TONE, S_SPACE, S_WEAR, S_ROOT,                     /* 2..8 */
    S_BEAT, S_BASS, S_PAD, S_LOOPS, S_VOICE, S_DUST,                                   /* 9..14 */
    S_BEAT_LEVEL, S_BASS_LEVEL, S_PAD_LEVEL, S_LOOPS_LEVEL, S_VOICE_LEVEL, S_DUST_LEVEL,  /* 15..20 */
    S_SWING, S_KEYS_LEVEL, S_OCTAVE, S_PULSE, S_KEEP, S_SNAP, S_MIDI_NOTES, S_MIDI_CLOCK, S_BLE,   /* 21..29 */
    NSET
};
_Static_assert(NSET <= 80, "80 settings at most");

typedef struct {
    int8_t lo, hi, def;                  /* def: where it starts, unless ENV_DEF says another */
    uint8_t cc;                          /* its MIDI controller, 0 none: 0..127 over lo..hi */
    uint8_t own;                         /* 1: each environment keeps its own, as the player left it there */
    const char *name;                    /* for a screen reader and a computer: on the screen in a test version only */
} setting_t;

/* (the comments on the right are docs/SETTINGS.md's words: tools/settings_doc.py) */
static const setting_t SET[NSET] = {
    [S_ENV] = {0, ENVS - 1, 0, 20, 0, "PLACE"},             /* which place plays */
    [S_TEMPO] = {40, 100, 66, 21, 1, "TEMPO"},              /* beats a minute */
    [S_DRIFT] = {0, 100, 40, 22, 1, "DRIFT"},               /* how far it strays by itself before it comes back */
    [S_NOTES] = {0, 100, 45, 16, 1, "NOTES"},               /* how many notes there are, in every layer */
    [S_TONE] = {0, 100, 45, 17, 1, "TONE"},                 /* from dark to light */
    [S_SPACE] = {0, 100, 50, 18, 1, "SPACE"},               /* from close to far away: the room and the echo */
    [S_WEAR] = {0, 100, 35, 19, 1, "WEAR"},                 /* from a new record to an old one */
    [S_ROOT] = {0, 11, 2, 23, 0, "ROOT"},                   /* the key it is in */
    [S_BEAT] = {0, 1, 1, 102, 1, "BEAT"},                   /* the drums */
    [S_BASS] = {0, 1, 1, 103, 1, "BASS"},                   /* the bass */
    [S_PAD] = {0, 1, 1, 104, 1, "PAD"},                     /* the held chords */
    [S_LOOPS] = {0, 1, 1, 105, 1, "LOOPS"},                 /* the loops, each of another length */
    [S_VOICE] = {0, 1, 1, 106, 1, "VOICE"},                 /* the far voice */
    [S_DUST] = {0, 1, 1, 107, 1, "DUST"},                   /* the record's surface, and what is outside */
    [S_BEAT_LEVEL] = {0, 100, 70, 108, 1, "BEAT LEVEL"},    /* how loud the drums are: 70 is as the place has them */
    [S_BASS_LEVEL] = {0, 100, 70, 109, 1, "BASS LEVEL"},    /* the same for the bass */
    [S_PAD_LEVEL] = {0, 100, 70, 110, 1, "PAD LEVEL"},      /* for the held chords */
    [S_LOOPS_LEVEL] = {0, 100, 70, 111, 1, "LOOPS LEVEL"},  /* for the loops */
    [S_VOICE_LEVEL] = {0, 100, 70, 112, 1, "VOICE LEVEL"},  /* for the far voice */
    [S_DUST_LEVEL] = {0, 100, 70, 113, 1, "DUST LEVEL"},    /* for the dust */
    [S_SWING] = {0, 100, 40, 24, 1, "SWING"},               /* pairs of notes from even to long and short */
    [S_KEYS_LEVEL] = {0, 100, 70, 114, 0, "KEYS LEVEL"},    /* how loud the keys are */
    [S_OCTAVE] = {-2, 2, 0, 115, 0, "OCTAVE"},              /* the panel's keys, down or up */
    [S_PULSE] = {0, 1, 0, 116, 0, "PULSE"},                 /* held keys repeat in time */
    [S_KEEP] = {0, 1, 0, 117, 0, "KEEP"},                   /* the notes you play come round for good, not fading */
    [S_SNAP] = {0, 1, 1, 118, 0, "SNAP"},                   /* the panel's keys play the nearest note that fits */
    [S_MIDI_NOTES] = {0, 1, 1, 25, 0, "MIDI NOTES"},        /* what plays goes out as MIDI notes */
    [S_MIDI_CLOCK] = {0, 1, 0, 26, 0, "MIDI CLOCK"},        /* its own clock goes out, and it follows no other */
    [S_BLE] = {0, 1, 1, 0, 0, "BLUETOOTH"},                 /* Bluetooth MIDI, on an FM-1, once it is built in */
};

/* what each environment starts from, where it is not the table's (S_ENV, 0, ends a row) */
typedef struct { uint8_t s; int8_t v; } env_def_t;
static const env_def_t ENV_DEF[ENVS][8] = {
    {{S_TEMPO, 64}, {S_NOTES, 40}, {S_TONE, 50}, {S_SPACE, 60}, {S_WEAR, 35}, {S_SWING, 40}},
    {{S_TEMPO, 74}, {S_NOTES, 50}, {S_TONE, 55}, {S_SPACE, 50}, {S_WEAR, 25}, {S_SWING, 30}},
    {{S_TEMPO, 68}, {S_NOTES, 45}, {S_TONE, 50}, {S_SPACE, 65}, {S_WEAR, 50}, {S_SWING, 60}},
};

/* the settings as the player has them. Only a control, a controller or a file changes them: never the music */
static int8_t set_v[ENVS][NSET];         /* row 0 for the ones the instrument has once */

static inline int8_t *set_at(uint32_t s) { return &set_v[SET[s].own ? set_v[0][S_ENV] : 0][s]; }
static inline int32_t set_get(uint32_t s) { return *set_at(s); }
static inline float set_frac(uint32_t s)      /* 0..1 over its range */
{
    return (float)(set_get(s) - SET[s].lo) / (float)(SET[s].hi - SET[s].lo);
}
