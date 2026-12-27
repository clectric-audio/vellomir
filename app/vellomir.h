/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* What vellomir's parts say to each other. One unity build; app.c includes them in this order:
 *   settings.h  every setting: its number, range and MIDI controller
 *   beat.c      the drums and the air: beat_*, air_*           audio interrupt, called by sound.c
 *   sound.c     the instruments, the effects, the mix: snd_*   audio interrupt; snd_work, snd_init in the main loop
 *   music.c     the clock and the composer: mus_*              audio interrupt; the calls marked "main loop" too
 *   keys.c      how hard a key has been struck: key_vel        main loop
 *   scene.c     the screen: scn_*                              main loop
 *   app.c       keys, knobs, buttons, lights, MIDI in, saving, a screen reader
 *   cal.c       words and numbers on the screen, in a test version only: cal_*     main loop
 * The audio interrupt may cut into the main loop anywhere, never the other way round: what both use is one aligned
 * word, written by one side. No libm (include/fastmath.h), no malloc, no double, no text on the screen (but cal.c's). */
#pragma once
#include <stdint.h>
#include "settings.h"

#define FS 44100.0f
#define HS 22050.0f                      /* the instruments, the beat and the effects run at half rate */
#define HN 128u                          /* half-rate frames in one go, at most: a multiple of 16 */

/* ------------------------------------------------------------------ sound --- */
enum { D_KICK, D_SNARE, D_RIM, D_HAT, D_OPEN, D_SHAKE, NDRUMS };
/* the pitched parts; L_BEAT and L_DUST have no notes */
enum { P_BASS, P_PAD, P_LOOPS, P_VOICE, P_KEYS, P_KEPT, NPARTS };   /* P_KEPT: a key's note coming round again, farther off */

/* how the sound is to be now; the sound glides there */
typedef struct {
    /* app.c writes these, from the settings: what the player set */
    volatile uint32_t env;               /* 0..ENVS-1; a change melts from one to the other */
    volatile float tone, space, wear;    /* 0..1: heard within a tenth of a second */
    volatile float level[NLAYERS];       /* 0..1, 0 when the layer is off, 0.7 as the environment has it: there in half a
                                          * second, gone in one */
    volatile float keys;                 /* 0..1: what the player's keys play */
    volatile float near;                 /* 1 while the player is at it .. 0 left alone: it steps back a little */
    /* music.c writes these: what it does by itself, small and slow */
    volatile float run;                  /* 1 while the music runs, else 0: the layers come in and go out over seconds */
    volatile float tide[NLAYERS];        /* a factor on each layer, about 0.5 .. 1.4 */
    volatile float tide_tone;            /* added to tone, about -0.1 .. 0.1 */
    volatile float beat;                 /* seconds a beat lasts now */
} snd_ctl_t;
static snd_ctl_t snd;

/* how loud each layer is now, for the picture: 0..1, falling smoothly (written once a block) */
typedef struct {
    volatile float layer[NLAYERS], keys, out;
} snd_view_t;
static snd_view_t snd_view;

static void snd_init(void);              /* boot, main loop: tables, the first environment's sounds */
static void snd_work(void);              /* main loop, every frame: sounds made ahead, a slice at a time (never over 2 ms) */
/* at: the frame of the block about to be rendered it starts on; vel 0..1; len: seconds, 0 held until snd_off */
static void snd_drum(uint32_t at, uint32_t drum, float vel);
static void snd_on(uint32_t at, uint32_t part, int32_t note, float vel, float len);
static void snd_off(uint32_t at, uint32_t part, int32_t note);
static void snd_press(int32_t note, float p);       /* a held note of the player's pressed harder, 0..1 (-1: all); from either side */
static void snd_rest(void);              /* every held note let go (it rings out) */
static void snd_panic(void);             /* silence now: before the flash is rewritten */
static void snd_render(int32_t *lr, uint32_t n, float gain);   /* n stereo frames, 24-bit; gain 0..1 is MASTER's */

/* the noises: beat.c, at half rate, for sound.c, which has their levels, the room and the echo. 1.0 is full scale */
static void beat_init(void);
static void beat_hit(uint32_t at, uint32_t drum, float vel);         /* at: the half-rate frame of the next beat_render */
static void beat_render(float *l, float *r, float *far, uint32_t n);   /* adds the beat; far: what the room gets of it */
static void beat_quiet(void);            /* silence now */
static void air_render(float *l, float *r, uint32_t n);              /* the layer DUST: hiss, dust, what is outside */

/* ------------------------------------------------------------------ music --- */
#define LOOPS_MAX 8
typedef struct {
    volatile uint8_t playing;            /* 1: the music runs */
    volatile uint8_t follows;            /* 1: it follows a MIDI clock */
    volatile float tempo;                /* beats a minute now */
    volatile float beat;                 /* 0..1 through the beat */
    volatile uint32_t beats;             /* beats since it started */
    volatile uint8_t root, chord;        /* the root (0..11), which chord of the environment's cycle */
    volatile uint32_t field;             /* the notes that fit now: bit 0 = C .. bit 11 = B */
    struct {
        volatile uint8_t on, note;       /* it is in use; its last note */
        volatile float phase, len;       /* 0..1 round the loop; how many beats it is long */
        volatile float vel;              /* its last note's */
        volatile uint32_t hits;          /* notes since the start: a change is a new one */
    } loop[LOOPS_MAX];
    volatile uint32_t drum_hits[NDRUMS];
    volatile float drum_vel[NDRUMS];
    volatile uint32_t bass_hits, pad_moves, voice_hits;   /* pad_moves: a note of the pad changed */
    volatile uint8_t bass_note, voice_note;
    volatile uint8_t pad_note[5], pad_notes;
    volatile uint32_t kept_hits;         /* a note of the player's came round again */
    volatile uint8_t kept_note, kept;    /* which; how many it holds */
    volatile float kept_vel;
    volatile uint32_t kept_new[2];       /* how often they changed: a key was struck or let go; PULSE struck it again */
} mus_view_t;
static mus_view_t mus_view;

static void mus_init(uint32_t seed);     /* boot, main loop */
static void mus_block(uint32_t n);       /* audio interrupt, before each snd_render: the n frames about to be rendered */
/* main loop: */
static void mus_play(int on);            /* start, stop: it comes in and goes out softly */
static void mus_new(uint32_t seed);      /* new loops, beat and bass in the same place: they melt in over a few seconds */
static void mus_home(void);              /* this environment's first ones again, and the notes kept melt away */
static uint32_t mus_seed(uint32_t env);  /* the seed it has now: 0 its first */
static void mus_key(int32_t note, float vel, int on);   /* a panel key (vel 0..1): sounds at once, goes out on MIDI channel
                                          * 1, then comes round again */
static int32_t mus_snap(int32_t note);   /* the nearest note that fits */
static uint32_t mus_store(uint8_t *to, uint32_t room);  /* what to save (the seeds, the notes kept): bytes, 512 at most */
static void mus_restore(const uint8_t *from, uint32_t n);   /* n 0, or not its own: as fresh */
/* audio interrupt: */
static void mus_midi_key(int32_t note, float vel, int on);  /* a note from MIDI: as a panel key, but never sent out */
static void mus_midi_clock(void);        /* F8 */
static void mus_midi_start(void);        /* FA */
static void mus_midi_continue(void);     /* FB */
static void mus_midi_stop(void);         /* FC */
static void mus_midi_song(uint32_t sixteenths);             /* F2 */

/* ----------------------------------------------------------------- screen --- */
/* what a control did, for scn_show: the settings' numbers (settings.h), then these */
enum { SHOW_PLAY = 100, SHOW_NEW, SHOW_HOME, SHOW_SAVED, SHOW_SAVE_FAILED, SHOW_VOLUME, SHOW_LOOKING, SHOW_LINKED };
static void scn_splash(void);            /* the first screen at boot, before anything else runs: the logo */
static void scn_init(void);              /* after the boot: the logo is still up, it melts into the scene */
static void scn_frame(void);             /* main loop, about 60 times a second (a host: 30) */
static void scn_show(uint32_t what, float value);   /* a control was used: its shape, value 0..1, then it melts away */

/* --------------------------------------------------- the calibration mode --- */
/* words and numbers over the picture, in a test version only. In a release these do nothing, and cost nothing */
static int cal_button(uint32_t k);       /* a button has gone down: 1 when it is for the mode, and does nothing else */
static uint32_t cal_words(void);         /* a picture is about to be sent -> the rows of tiles that have other words now;
                                          * bit 31: nothing but words is to be seen */
static void cal_over(uint16_t *px, uint32_t x0, uint32_t y0, uint32_t w);   /* eight rows of pixels on their way to the
                                          * screen, w wide, from x0, y0 on: the words over them */
static void cal_off(void);               /* it starts without them */
