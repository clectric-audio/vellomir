/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* A stand-in for the music: a few notes and a beat, so the rest can be built and tried. */
static float mt_pos;                     /* sixteenths */
static uint32_t mt_step;
static struct { volatile uint32_t w, r; volatile uint32_t q[32]; } mt_keys;   /* the panel's keys, main loop to interrupt */
static void mus_init(uint32_t seed) { (void)seed; mus_view.tempo = 66.0f; mus_view.field = 0xAADu; }
static void mus_play(int on) { mus_view.playing = (uint8_t)on; snd.run = on ? 1.0f : 0.0f; if (on) mt_pos = 0.0f, mt_step = 0; }
static uint32_t mt_seed[ENVS];
static void mus_new(uint32_t seed) { mt_seed[set_get(S_ENV)] = seed; }
static void mus_home(void) { mt_seed[set_get(S_ENV)] = 0; }
static uint32_t mus_seed(uint32_t env) { return mt_seed[env]; }
static void mus_key(int32_t note, float vel, int on)
{
    if (mt_keys.w - mt_keys.r < 32u)
        mt_keys.q[mt_keys.w % 32u] = (uint32_t)note | (uint32_t)(vel * 127.0f) << 8 | (uint32_t)(on != 0) << 16, mt_keys.w++;
}
static int32_t mus_snap(int32_t note) { while (!(mus_view.field >> (note % 12) & 1u)) note--; return note; }
static uint32_t mus_store(uint8_t *to, uint32_t room) { (void)to, (void)room; return 0; }
static void mus_restore(const uint8_t *from, uint32_t n) { (void)from, (void)n; }
static void mus_midi_key(int32_t note, float vel, int on) { if (on) snd_on(0, P_KEYS, note, vel, 0.0f); else snd_off(0, P_KEYS, note); }
static void mus_midi_clock(void) {}
static void mus_midi_start(void) { mus_play(1); }
static void mus_midi_continue(void) { mus_play(1); }
static void mus_midi_stop(void) { mus_play(0); }
static void mus_midi_song(uint32_t sixteenths) { (void)sixteenths; }
static void mus_block(uint32_t n)
{
    static const uint8_t LEN[4] = {7, 11, 13, 17}, NOTE[4] = {62, 65, 69, 72};
    for (uint32_t i = 0; i < NLAYERS; i++)
        snd.tide[i] = 1.0f;
    while (mt_keys.r != mt_keys.w) {
        uint32_t q = mt_keys.q[mt_keys.r % 32u];
        mt_keys.r++;
        mus_midi_key((int32_t)(q & 127u), (float)(q >> 8 & 127u) / 127.0f, (int)(q >> 16));
    }
    mus_view.tempo = (float)set_get(S_TEMPO);
    snd.beat = 60.0f / mus_view.tempo;
    mus_view.root = (uint8_t)set_get(S_ROOT);
    if (!mus_view.playing)
        return;
    mt_pos += (float)n / FS * mus_view.tempo / 15.0f;
    mus_view.beat = mt_pos * 0.25f - fm_floorf(mt_pos * 0.25f);
    for (uint32_t i = 0; i < 4; i++) {
        float p = mt_pos * 0.25f / (float)LEN[i];
        mus_view.loop[i].on = 1, mus_view.loop[i].len = LEN[i], mus_view.loop[i].phase = p - fm_floorf(p);
    }
    for (; (float)mt_step <= mt_pos; mt_step++) {
        uint32_t s = mt_step % 16u;
        if (s % 4u == 0)
            mus_view.beats++;
        if (s == 0 || s == 7 || s == 10)
            snd_drum(0, D_KICK, 0.7f), mus_view.drum_vel[D_KICK] = 0.7f, mus_view.drum_hits[D_KICK]++;
        if (s == 0)
            snd_on(0, P_BASS, 38, 0.8f, 1.5f), mus_view.bass_note = 38, mus_view.bass_hits++;
        for (uint32_t i = 0; i < 4; i++)
            if (mt_step % (4u * LEN[i]) == 0) {
                snd_on(0, P_LOOPS, NOTE[i], 0.5f, 0.8f);
                mus_view.loop[i].note = NOTE[i], mus_view.loop[i].vel = 0.5f, mus_view.loop[i].hits++;
            }
    }
}
