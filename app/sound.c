/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* A stand-in for the sound: plain sines, so the rest can be built and tried. */
#define ST_V 12
static struct { int32_t note, part; float ph, lv, to, vel; int32_t left; uint32_t at; } st_v[ST_V];
static float st_run, st_drum, st_dph, st_gain;
static void snd_init(void) { beat_init(); }
static void snd_work(void) {}
static void snd_drum(uint32_t at, uint32_t drum, float vel) { beat_hit(at / 2u, drum, vel); if (drum == D_KICK) st_drum = vel; }
static void snd_on(uint32_t at, uint32_t part, int32_t note, float vel, float len)
{
    uint32_t i, b = 0;
    for (i = 0; i < ST_V; i++)
        if (st_v[i].lv + st_v[i].to < st_v[b].lv + st_v[b].to)
            b = i;
    st_v[b].note = note, st_v[b].part = (int32_t)part, st_v[b].to = vel, st_v[b].at = at;
    st_v[b].left = len > 0.0f ? (int32_t)(len * FS) : 0x7FFFFFFF;
}
static void snd_off(uint32_t at, uint32_t part, int32_t note)
{
    (void)at;
    for (uint32_t i = 0; i < ST_V; i++)
        if (st_v[i].note == note && st_v[i].part == (int32_t)part)
            st_v[i].to = 0.0f;
}
static void snd_press(int32_t note, float p) { (void)note, (void)p; }
static void snd_rest(void) { for (uint32_t i = 0; i < ST_V; i++) st_v[i].to = 0.0f; }
static void snd_panic(void) { beat_quiet(); for (uint32_t i = 0; i < ST_V; i++) st_v[i].to = st_v[i].lv = 0.0f; }
static void snd_render(int32_t *lr, uint32_t n, float gain)
{
    static const uint8_t LAYER[NPARTS] = {L_BASS, L_PAD, L_LOOPS, L_VOICE, 0, 0};
    float inc[ST_V], lev[ST_V], pk = 0.0f, l[HN] = {0}, r[HN] = {0}, far[HN] = {0};
    beat_render(l, r, far, n / 2u);
    air_render(l, r, n / 2u);
    for (uint32_t i = 0; i < ST_V; i++) {
        inc[i] = 440.0f * fm_exp2f((float)(st_v[i].note - 69) / 12.0f) / FS;
        lev[i] = st_v[i].part >= P_KEYS ? snd.keys : snd.level[LAYER[st_v[i].part]] * snd.tide[LAYER[st_v[i].part]] * st_run;
        if ((st_v[i].left -= (int32_t)n) <= 0)
            st_v[i].to = 0.0f;
    }
    st_run += (snd.run - st_run) * 0.004f;
    for (uint32_t k = 0; k < n; k++) {
        float s = 0.0f;
        for (uint32_t i = 0; i < ST_V; i++) {
            st_v[i].lv += (st_v[i].to - st_v[i].lv) * 0.0006f;
            if (st_v[i].lv < 0.0001f)
                continue;
            st_v[i].ph += inc[i];
            if (st_v[i].ph >= 1.0f)
                st_v[i].ph -= 1.0f;
            s += fm_sin_turns(st_v[i].ph) * st_v[i].lv * lev[i] * 0.12f;
        }
        st_drum *= 0.9997f, st_dph += (45.0f + 60.0f * st_drum) / FS;
        if (st_dph >= 1.0f)
            st_dph -= 1.0f;
        s += fm_sin_turns(st_dph) * st_drum * snd.level[L_BEAT] * st_run * 0.3f;
        st_gain += (gain - st_gain) * 0.004f;
        s *= st_gain;
        pk = fm_maxf(pk, fm_fabsf(s));
        lr[2 * k] = lr[2 * k + 1] = (int32_t)(s * 8300000.0f);
    }
    snd_view.out = fm_maxf(pk, snd_view.out * 0.98f);
}
