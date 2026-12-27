/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* The screen: light on black in one orange hue, and never a word, a letter or a number. It hangs in a room like a
 * picture, and shows what the music is doing to whoever looks closely. Main loop only.
 *
 * About 30 times a second a picture is made in three steps:
 *   melt   the light that is there spreads a little and fades
 *   draw   the environment adds its light (sc_env1, sc_env2, sc_env3); a control in use adds its shape
 *   send   what changed goes to the screen, 16 x 16 pixels at a time, with the haze (soft wide light) under it
 * What is no longer drawn melts away: so a shape dissolves, one environment turns into another, and the logo goes after
 * the boot. Only when another control is used its shape goes at once, and its light melts away as haze. */
#include "logo.h"

#define SC_W 240
#define SC_TILES 15                      /* the screen in tiles of 16 x 16 pixels */
#define SC_HZ 17                         /* the haze: 17 x 17 points, 16 pixels apart, the first at -8 */
#define SC_COLOURS 400                   /* 0..255 is the light, and room for the haze on top */
#define SC_LIGHT 240.0f                  /* the most light a shape gives */
#define SC_HAZY 104.0f                   /* the most haze in an environment */
#define SC_CLOUD 152.0f                  /* and where a shape has just gone: with SC_LIGHT still within SC_COLOURS */
#define SC_LOGO_MS 2200u                 /* the logo stays so long; then it melts */

/* ------------------------------------------------------- what is going on --- */
/* the music as the picture has it: everything glides, whatever jumps in the music */
static struct {
    uint32_t ms, call, n;                /* when the last picture was made; the last call; pictures made */
    uint32_t drawn;                      /* a picture is made and not yet sent */
    uint32_t logo;                       /* the logo is up: since when */
    uint32_t grain;                      /* how much of it there is: none on the logo's plain faces */
    int full;                            /* the light has just faded: draw everything. In the pictures between only what
                                          * moves is drawn, over what is there */
    uint32_t faded;                      /* when it last did */
    int wiped;                           /* a shape has just gone at once: its light has yet to become haze */
    float dt;                            /* seconds since the last picture */
    float bright;                        /* how bright the last picture was, all of it: about per cent */
    float gain, haze, zoom;              /* of all that is drawn now: its light, the haze's, its size from the middle */
    float run, near, tone, dim, fresh;   /* 0..1: playing; the player at it; S_TONE; stepping back for a control; new */
    float shown, lit;                    /* seconds left to show another environment fully lit; 0..1: how far it is */
    float burst, gather;                 /* NEW and HOME: what is left of them, 1..0 */
    float apart;                         /* 0..1: how far NEW has thrown things apart now */
    uint32_t env;                        /* the environment drawn */
    float layer[NLAYERS];                /* how loud each is */
    uint32_t kicks;
    float kick, beat;                    /* the last kick, dying away; two beats, 0..1 (running on when stopped) */
    struct {
        uint32_t hits;
        float len;                       /* how long it is */
        float on, at;                    /* its line is there, 0..1; its place among them, the shortest loop first */
        float light;                     /* its body or light on the line is there, 0..1 */
        float ph;                        /* its way round, 0..1 */
        float hit, lit;                  /* its last note, dying away; the same, but coming softly too */
    } loop[LOOPS_MAX];
    float loops;                         /* how many lines there are, gliding */
    struct {
        float at, hit, lit, age, far;    /* a note of the player's: where among the keys, 0..1; how far off */
        uint32_t key;
    } guest[6];
    uint32_t guests, held, kept, struck; /* struck: when the last of them came */
    float keys;                          /* how loud they were in the last picture */
} sc;

static inline float sc_mix(float a, float b, float t) { return a + (b - a) * t; }
static inline float sc_ease(float x) { x = fm_clampf(x, 0.0f, 1.0f); return x * x * (3.0f - 2.0f * x); }
static float sc_when(float x)            /* where sc_ease is x */
{
    float t = 0.5f;
    for (float step = 0.25f; step > 0.001f; step *= 0.5f)
        t += sc_ease(t) < x ? step : -step;
    return t;
}
static inline float sc_cos(float x) { return fm_sin_turns(x + 0.25f); }
static float sc_rnd(uint32_t i)          /* 0..1: chance, but always the same for i */
{
    i = (i ^ 61u ^ i >> 16) * 9u;
    i = (i ^ i >> 4) * 0x27D4EB2Du;
    return (float)((i ^ i >> 15) & 0xFFFFu) / 65536.0f;
}
static float sc_between(uint32_t i, float u) { return sc_mix(sc_rnd(i), sc_rnd(i + 1u), sc_ease(u)) * 2.0f - 1.0f; }
static float sc_noise(uint32_t seed, float x)        /* -1..1, a smooth line by chance: another way at each whole x */
{
    float f = fm_floorf(x);
    return sc_between(seed * 977u + (uint32_t)(int32_t)f, x - f);
}
static float sc_turn(uint32_t ms) { return (float)(sc.ms % ms) / (float)ms; }        /* 0..1, once round in so long */
static float sc_wander(uint32_t seed, uint32_t ms) { return sc_between(seed * 977u + sc.ms / ms, sc_turn(ms)); }
static float sc_wave(uint32_t ms) { return fm_sin_turns(sc_turn(ms)); }
static float sc_toward(float x, float to, float sec)     /* x on its way: about there after sec seconds */
{
    return x + (to - x) * fm_minf(1.0f, 2.5f * sc.dt / sec);
}

/* ------------------------------------------------------------- the light --- */
typedef uint64_t eight_t;                /* eight pixels at a time */
#define SC_ROW8 (SC_W / 8)
#define EACH8(b) ((eight_t)(b) * 0x0101010101010101ull)
static eight_t sc_glow[SC_W * SC_ROW8] PLAT_POOL;    /* the light, a byte a pixel */
static union {
    uint16_t px[SC_W * 8];               /* on its way to the screen */
    uint8_t at[4][4 * SC_W];             /* the logo: 4 x 4 samples for each pixel of a row */
    eight_t two[4][SC_W / 2];            /* the same, two pixels at a time */
} sc_out PLAT_POOL;
static uint16_t sc_colour[SC_COLOURS] PLAT_POOL;
static uint8_t sc_grain[32 * 32] PLAT_POOL;
static float sc_hz[SC_HZ * SC_HZ] PLAT_POOL, sc_hz_to[SC_HZ * SC_HZ] PLAT_POOL;      /* the haze, and where it goes */
static eight_t sc_sent[SC_TILES * SC_TILES] PLAT_POOL;       /* the tiles as last sent: sc_sums, and the haze there */
static float sc_hz_sent[SC_TILES * SC_TILES] PLAT_POOL;
static uint16_t sc_bell[129], sc_puff[65];           /* 0..256: a line across, 256 in its middle; a glow, inwards */
static inline uint8_t *sc_row(int32_t y) { return (uint8_t *)sc_glow + y * SC_W; }

static void sc_light_init(void)
{
    /* the one hue: black, very dark, in shade, plain, lit, and the palest */
    static const uint8_t HUE[6][4] = {{0, 0, 0, 0}, {55, 71, 30, 13}, {110, 142, 61, 27}, {175, 236, 120, 64},
                                      {232, 255, 201, 166}, {255, 255, 232, 214}};
    typedef float __attribute__((may_alias)) lent_t;
    lent_t *dark = (lent_t *)sc_glow;    /* (nothing is in there yet) */
    uint32_t i, j, k = 0, blue = 0;
    for (i = 0; i < SC_COLOURS; i++) {
        uint32_t c[3], at = i < 3u ? 0u : i < 258u ? i - 3u : 255u;          /* (the grain adds 3, more or less) */
        while (at > HUE[k + 1u][0])
            k++;
        for (j = 0; j < 3u; j++)
            c[j] = HUE[k][j + 1u] + (uint32_t)(HUE[k + 1u][j + 1u] - HUE[k][j + 1u]) * (at - HUE[k][0]) /
                                    (uint32_t)(HUE[k + 1u][0] - HUE[k][0]);
        blue = blue % 255u + c[2] * 31u;     /* (its steps are too far apart: some colours in between have one more) */
        sc_colour[i] = swap16(RGB(c[0], c[1], blue / 255u << 3));
    }
    for (i = 0; i <= 64u; i++) {
        sc_bell[i] = sc_bell[128u - i] = (uint16_t)(256.0f * sc_ease((float)i / 64.0f));
        sc_puff[i] = (uint16_t)(i * i * i >> 10);
    }
    /* the grain hides the steps between the colours, as a film's does: 32 x 32 thresholds, each put where it is
     * farthest from the ones before it (a little chance keeps them out of rows) */
    for (i = 0; i < 1024u; i++)
        dark[i] = 0.7f * sc_rnd(i);
    for (i = 0; i < 1024u; i++) {
        for (j = 1, k = 0; j < 1024u; j++)
            if (dark[j] < dark[k])
                k = j;
        sc_grain[k] = (uint8_t)(i >> 2);
        dark[k] = 1e9f;
        for (int32_t y = -5; y <= 5; y++)
            for (int32_t x = -5; x <= 5; x++) {
                j = (((k >> 5) + (uint32_t)y) & 31u) << 5 | ((k + (uint32_t)x) & 31u);
                dark[j] += fm_exp2f(-0.35f * (float)(x * x + y * y));
            }
    }
    memset(sc_glow, 0, sizeof sc_glow);
    memset(sc_hz, 0, sizeof sc_hz);
}

/* the light spreads a little to the pixels around it and falls by 1/2^s, by 1 at least. What is drawn again each time
 * stands still, with a glow round it */
#define AVG8(a, b) (((a) & (b)) + (((a) ^ (b)) >> 1 & EACH8(0x7F)))
static void sc_melt(uint32_t s)
{
    static eight_t up[SC_ROW8];
    const eight_t less = EACH8(0xFFu >> s), more = EACH8((1u << s) - 1u);
    memset(up, 0, sizeof up);
    for (uint32_t y = 0; y < SC_W; y++) {
        eight_t *v = sc_glow + y * SC_ROW8, left = 0, at = v[0];
        for (uint32_t x = 0; x < SC_ROW8; x++) {
            eight_t right = x < SC_ROW8 - 1 ? v[x + 1] : 0, down = y < SC_W - 1 ? v[x + SC_ROW8] : 0, u = up[x], a;
            up[x] = at;
            if (at | left >> 56 | right << 56 | u | down) {
                a = AVG8(at << 8 | left >> 56, at >> 8 | right << 56);
                u = AVG8(u, down);
                a = AVG8(a, u);
                a = AVG8(at, a);
                v[x] = a - ((a + more) >> s & less);
            }
            left = at;
            at = right;
        }
    }
}
static void sc_fall(uint32_t s)          /* the same, but it does not spread */
{
    const eight_t less = EACH8(0xFFu >> s), more = EACH8((1u << s) - 1u);
    for (uint32_t i = 0; i < SC_W * SC_ROW8; i++)
        if (sc_glow[i])
            sc_glow[i] -= (sc_glow[i] + more) >> s & less;
}

/* soft wide light round x, y: laid out anew for each picture, and the haze glides there */
static void sc_haze(float x, float y, float rx, float ry, float lv)
{
    float gx[SC_HZ];
    uint32_t i, j;
    x = 120.0f + (x - 120.0f) * sc.zoom, y = 120.0f + (y - 120.0f) * sc.zoom;
    rx *= sc.zoom, ry *= sc.zoom;
    for (i = 0; i < SC_HZ; i++) {
        float d = ((float)i * 16.0f - 8.0f - x) / rx;
        gx[i] = lv * sc.haze * fm_exp2f(-d * d);
    }
    for (j = 0; j < SC_HZ; j++) {
        float d = ((float)j * 16.0f - 8.0f - y) / ry, g = fm_exp2f(-d * d);
        for (i = 0; i < SC_HZ; i++)
            sc_hz_to[j * SC_HZ + i] += gx[i] * g;
    }
}

/* the tiles x0..x1-1 of row ty go to the screen: light, haze (a smooth surface through its points) and grain */
static void sc_send_tiles(uint32_t ty, uint32_t x0, uint32_t x1)
{
    const uint32_t grain = sc.grain, more = grain ? 16u : 3u << 16;  /* (16: rounding never takes it below 0) */
    for (uint32_t r = 0; r < 16u; r++) {
        const uint8_t *g = sc_row((int32_t)(ty * 16u + r)) + x0 * 16u;
        const float *h = sc_hz + ty * SC_HZ + x0;
        const float t = ((float)r + 0.5f) / 16.0f;
        const float w0 = 0.5f * (1.0f - t) * (1.0f - t), w2 = 0.5f * t * t, w1 = 1.0f - w0 - w2;
        int32_t p0 = (int32_t)((h[0] * w0 + h[SC_HZ] * w1 + h[2 * SC_HZ] * w2) * 256.0f), p1, p2;
        uint16_t *o = sc_out.px + (r & 7u) * (x1 - x0) * 16u;
        if (!(r & 7u))
            lcd_sync();
        h++;
        p1 = (int32_t)((h[0] * w0 + h[SC_HZ] * w1 + h[2 * SC_HZ] * w2) * 256.0f);
        for (uint32_t x = x0; x < x1; x++) {
            const uint8_t *gr = sc_grain + ((ty * 16u + r) & 31u) * 32u + (x & 1u) * 16u;
            uint32_t b = ((uint32_t)(p0 + p1) << 7) + more, d, dd;
            h++;
            p2 = (int32_t)((h[0] * w0 + h[SC_HZ] * w1 + h[2 * SC_HZ] * w2) * 256.0f);
            dd = (uint32_t)(p0 - 2 * p1 + p2);
            d = (uint32_t)((p1 - p0) * 16 + (p0 - 2 * p1 + p2) / 2);
            for (uint32_t i = 0; i < 16u; i += 4u, g += 4, o += 4) {
                o[0] = sc_colour[g[0] + ((b + gr[i] * grain) >> 16)], b += d, d += dd;
                o[1] = sc_colour[g[1] + ((b + gr[i + 1u] * grain) >> 16)], b += d, d += dd;
                o[2] = sc_colour[g[2] + ((b + gr[i + 2u] * grain) >> 16)], b += d, d += dd;
                o[3] = sc_colour[g[3] + ((b + gr[i + 3u] * grain) >> 16)], b += d, d += dd;
            }
            p0 = p1;
            p1 = p2;
        }
        if ((r & 7u) == 7u) {
            cal_over(sc_out.px, x0 * 16u, ty * 16u + (r & 8u), (x1 - x0) * 16u);
            lcd_blit(x0 * 16u, ty * 16u + (r & 8u), (x1 - x0) * 16u, 8, sc_out.px);
        }
    }
}

/* a tile in four numbers: its light, and how it lies: up or down, left or right in the upper half and in the lower.
 * What changes in it or moves, by a part of a pixel too, changes them */
/* (in 32 bits: on the FM-1 a 64-bit product next to a load can spoil it, bsp/docs/CPU.md) */
static inline uint32_t sc_sum4(eight_t v)            /* the four 16-bit numbers together: v * 0x0001000100010001 >> 48 */
{
    const uint32_t lo = (uint32_t)v, hi = (uint32_t)(v >> 32), a = lo + (lo << 16);
    return (hi + (hi << 16) + (lo >> 16) + a + (a < lo)) >> 16;
}
static eight_t sc_sums(const eight_t *v)
{
    const eight_t each = 0x00FF00FF00FF00FFull;
    eight_t all = 0, down = 0;
    uint32_t side[2], n, m;
    for (uint32_t half = 0; half < 2u; half++) {
        eight_t l = 0, r = 0, odd = 0;   /* two columns each, left and right of the middle; every second column */
        for (uint32_t k = 0; k < 8u; k++, v += SC_ROW8) {
            const eight_t l1 = v[0] >> 8 & each, r1 = v[1] >> 8 & each;
            l += (v[0] & each) + l1;
            r += (v[1] & each) + r1;
            odd += l1 + r1;
            down += l + r;
        }
        all += l + r;
        /* the columns weighed, 1 to 4 outwards: the right ones less the left ones, and one less where the lower
         * columns' weights together are fewer */
        const uint32_t l0 = (uint32_t)l & 0xFFFFu, l1 = (uint32_t)l >> 16, l2 = (uint32_t)(l >> 32) & 0xFFFFu,
                       l3 = (uint32_t)(l >> 32) >> 16, r0 = (uint32_t)r & 0xFFFFu, r1 = (uint32_t)r >> 16,
                       r2 = (uint32_t)(r >> 32) & 0xFFFFu, r3 = (uint32_t)(r >> 32) >> 16;
        const uint32_t a = 2u * r0 + 3u * r1 + 4u * r2, b = 3u * l0 + 2u * l1 + l2,
                       c = (3u * r0 + 4u * r1) << 16 | 4u * r0, d = (2u * l0 + l1) << 16 | l0;
        side[half] = r0 + 2u * r1 + 3u * r2 + 4u * r3 - (4u * l0 + 3u * l1 + 2u * l2 + l3) - (a < b || (a == b && c < d)) +
                     (sc_sum4(odd) >> 1) - (sc_sum4(l + r) >> 2);
    }
    n = sc_sum4(all);
    m = sc_sum4(down >> 1 & 0x7FFF7FFF7FFF7FFFull);
    return (eight_t)(side[1] << 16 | (side[0] & 0xFFFFu)) << 32 | (n | ((m - 2u * n - (n >> 2)) & 0xFFFFu) << 16);
}
/* the haze over a tile, all of it together; h: its own point, in the middle */
static float sc_hazy(const float *h)
{
    return (h[-SC_HZ - 1] + h[-SC_HZ + 1] + h[SC_HZ - 1] + h[SC_HZ + 1] +
            4.0f * (h[-SC_HZ] + h[-1] + h[1] + h[SC_HZ] + 4.0f * h[0])) / 36.0f;
}
/* where the last picture had more light than there is now it becomes haze: the lines of a shape are gone at once, its
 * light is not. So controls can follow each other quickly, with one shape at a time and without a flash */
static void sc_cloud(void)
{
    for (uint32_t i = 0; i < SC_TILES * SC_TILES; i++) {
        const uint32_t ty = i / SC_TILES, tx = i % SC_TILES;
        const eight_t now = sc_sums(sc_glow + ty * 16u * SC_ROW8 + tx * 2u);
        const int32_t less = (int32_t)(sc_sent[i] & 0xFFFFu) - (int32_t)(now & 0xFFFFu);
        for (uint32_t k = 0; k < 9u && less > 0; k++) {      /* (a soft one: over the tiles around it too) */
            float *h = &sc_hz[(ty + k / 3u) * SC_HZ + tx + k % 3u];
            *h = fm_minf(*h + (float)less / (k == 4u ? 1024.0f : k & 1u ? 2048.0f : 4096.0f), SC_CLOUD);
        }
    }
}
/* the tiles that changed. One that changed so little that nobody sees it waits for its turn, each eighth picture; and
 * all go again every nine seconds, whatever may have happened to the screen */
static void sc_send(void)
{
    const uint32_t again = cal_words();      /* (a test version's: the rows of tiles that have other words now. Bit 31:
                                              * the words cover the picture, so none of it goes but a tile's turn) */
    float bright = 0.0f;
    if (sc.wiped)
        sc_cloud();
    sc.wiped = 0;
    for (uint32_t ty = 0; ty < SC_TILES; ty++) {
        uint32_t from = 0, n = 0;
        for (uint32_t tx = 0; tx <= SC_TILES; tx++) {
            int go = 0;
            if (tx < SC_TILES) {
                const uint32_t i = ty * SC_TILES + tx, turn = (i * 5u + sc.n) & 255u;
                const float h = sc_hazy(&sc_hz[(ty + 1u) * SC_HZ + tx + 1u]), hd = fm_fabsf(h - sc_hz_sent[i]);
                const eight_t s = sc_sums(sc_glow + ty * 16u * SC_ROW8 + tx * 2u), was = sc_sent[i];
                bright += h + (float)(uint32_t)(s & 0xFFFFu) / 256.0f;
                if (s != was || hd > 0.2f || !turn) {
                    int32_t d = 0;
                    for (uint32_t k = 0; k < 64u; k += 16u) {
                        int32_t e = (int16_t)((s >> k) - (was >> k));
                        d += e < 0 ? -e : e;
                    }
                    go = d > 300 || hd > 0.8f || !(turn & 7u);
                }
                if (go)
                    sc_sent[i] = s, sc_hz_sent[i] = h;
                go = (go && (!turn || !(again >> 31))) || (again >> ty & 1u);
            }
            if (go && !n++)
                from = tx;
            if (!go && n)
                sc_send_tiles(ty, from, tx), n = 0;
        }
    }
    sc.bright = bright * 0.3f / (SC_TILES * SC_TILES);
}
static void sc_send_all(void)            /* every tile, whatever is on the screen now */
{
    for (uint32_t i = 0; i < SC_TILES * SC_TILES; i++)
        sc_hz_sent[i] = -9.0f;
    sc_send();
}

/* ------------------------------------------------------------ the shapes --- */
/* They only add light: a pixel becomes the brighter of what it was and the shape's. Places in pixels from the upper
 * left; w: from the middle of a line to where it ends each side; lv: light */

/* a line's cut: in row i (across: in column i), its middle at c */
static inline void sc_cut(int across, int32_t i, float c, float w, float lv)
{
    int32_t j = (int32_t)(c - w + 0.5f), j1 = (int32_t)(c + w + 0.5f), l = (int32_t)fm_minf(lv, SC_LIGHT), f, df;
    const int32_t step = across ? SC_W : 1;
    const float k = 65536.0f / w;
    uint8_t *px;
    if (j < 0)
        j = 0;
    if (j1 > SC_W)
        j1 = SC_W;
    f = (int32_t)(((float)j + 0.5f - c + w) * k);
    df = (int32_t)k;
    px = across ? sc_row(j) + i : sc_row(i) + j;
    for (; j < j1; j++, px += step, f += df) {
        int32_t v = l * sc_bell[f >> 10] >> 8;
        if (v > *px)
            *px = (uint8_t)v;
    }
}

/* a line goes through points, each with its own width and light; between two with w < 0 it passes behind the ball */
typedef struct { float x, y, w, lv; } sc_pt_t;
#define SC_PEN 97u
static sc_pt_t sc_pen[SC_PEN] PLAT_POOL;
static struct { float x, y, rr; } sc_ball;           /* the ball as drawn: its middle, its radius squared */
static inline int sc_flat(const sc_pt_t *p)          /* the piece from p on lies flat: cut in columns, else in rows */
{
    return fm_fabsf(p[1].x - p[0].x) > fm_fabsf(p[1].y - p[0].y);
}
static void sc_stroke(uint32_t n)        /* through the first n points of sc_pen */
{
    int flat = sc_flat(sc_pen), was = flat, next;
    for (uint32_t k = 1; k < n; k++, was = flat, flat = next) {
        const sc_pt_t *p = &sc_pen[k - 1u], *q = &sc_pen[k];
        float dx = (q->x - p->x) * sc.zoom, dy = (q->y - p->y) * sc.zoom, a, a1, c, len, slope, by, w, dw, l, dl;
        const int behind = p->w < 0.0f && q->w < 0.0f;
        int32_t i, i1, on, on1;
        next = k + 1u < n ? sc_flat(q) : flat;
        if (p->lv < 0.5f && q->lv < 0.5f)
            continue;
        on = was != flat ? (int32_t)(0.8f * fm_fabsf(p->w)) : 0;     /* where the cut turns, a wide line needs more: */
        on1 = next != flat ? (int32_t)(0.8f * fm_fabsf(q->w)) : 0;   /* or it has a notch there */
        if ((flat ? dx : dy) < 0.0f) {
            const sc_pt_t *t = p;
            p = q, q = t, dx = -dx, dy = -dy, i = on, on = on1, on1 = i;
        }
        len = flat ? dx : dy;
        a = 120.0f + ((flat ? p->x : p->y) - 120.0f) * sc.zoom;
        a1 = 120.0f + ((flat ? q->x : q->y) - 120.0f) * sc.zoom;
        c = 120.0f + ((flat ? p->y : p->x) - 120.0f) * sc.zoom;
        i = clamp((int32_t)(a + 0.5f) - on, 0, SC_W);
        i1 = clamp((int32_t)(a1 + 0.5f) + on1, 0, SC_W);
        if (i >= i1 || len < 0.01f)
            continue;
        slope = (flat ? dy : dx) / len;
        by = fm_sqrtf(1.0f + slope * slope);
        w = fm_fabsf(p->w) * by, dw = (fm_fabsf(q->w) * by - w) / len;
        l = p->lv * sc.gain, dl = (q->lv * sc.gain - l) / len;
        a = (float)i + 0.5f - a;
        for (c += slope * a, w += dw * a, l += dl * a; i < i1; i++, c += slope, w += dw, l += dl) {
            if (behind) {
                const float u = (float)i + 0.5f - (flat ? sc_ball.x : sc_ball.y);
                const float v = c - (flat ? sc_ball.y : sc_ball.x);
                if (u * u + v * v < sc_ball.rr)
                    continue;
            }
            sc_cut(flat, i, c, w, l);
        }
    }
}
static void sc_line(float x0, float y0, float x1, float y1, float w, float lv)
{
    sc_pen[0] = (sc_pt_t){x0, y0, w, lv};
    sc_pen[1] = (sc_pt_t){x1, y1, w, lv};
    sc_stroke(2);
}

/* an ellipse's line or a part of it: from the angle at (in turns, 0 to the right, clockwise) over len turns. Its light
 * is l0 there and falls to l1 over the first `tail` of it, first fast */
typedef struct {
    float x, y, a, b, tilt;              /* the middle, half its width and height, turned by (turns) */
    float rough;                         /* 0..1: its line uneven and thin in places */
    int far;                             /* 1: its upper half is far away and passes behind the ball */
    uint32_t seed;
} sc_oval_t;
static void sc_arc(const sc_oval_t *o, float at, float len, float w, float l0, float l1, float tail)
{
    const float size = fm_fabsf(len) * (o->a + o->b);        /* in pieces of about 9 pixels; a rough one of 4 */
    const uint32_t n = (uint32_t)clamp(6 + (int32_t)(size * (o->rough > 0.0f ? 0.7f : 0.36f)), 6, SC_PEN - 1u);
    const float ct = sc_cos(o->tilt), st = fm_sin_turns(o->tilt);
    const float d = len / (float)n, dc = sc_cos(d), ds = fm_sin_turns(d);
    float c = sc_cos(at), s = fm_sin_turns(at), t;
    for (uint32_t k = 0; k <= n; k++) {
        const float u = fm_maxf(1.0f - (float)k / ((float)n * tail), 0.0f);
        float r = 1.0f, lv = l1 + (l0 - l1) * u * u;
        if (o->rough > 0.0f) {
            const uint32_t seed = o->seed * 97u;             /* 15 waves on the way round, by chance */
            uint32_t i;
            t = at + d * (float)k;
            t = (t - fm_floorf(t)) * 15.0f;
            i = (uint32_t)t;
            t = 2.0f * sc_mix(sc_rnd(seed + i), sc_rnd(seed + (i + 1u) % 15u), sc_ease(t - (float)i)) - 1.0f;
            r += o->rough * 0.022f * t;
            lv *= 1.0f - o->rough * fm_maxf(0.0f, t);
        }
        sc_pen[k].x = o->x + r * (o->a * c * ct - o->b * s * st);
        sc_pen[k].y = o->y + r * (o->a * c * st + o->b * s * ct);
        sc_pen[k].w = o->far && s < 0.0f ? -w : w;
        sc_pen[k].lv = lv;
        t = c * dc - s * ds, s = s * dc + c * ds, c = t;
    }
    sc_stroke(n + 1u);
}
static void sc_ring(float x, float y, float r, float w, float lv)
{
    sc_oval_t o = {x, y, r, r, 0, 0, 0, 0};
    sc_arc(&o, 0, 1, w, lv, lv, 1);
}

/* a round spot; hard: how steep its edge is (1: a glow, soft all over). With r < 0 it passes behind the ball */
static void sc_spot(float x, float y, float r, float hard, float lv)
{
    const uint16_t *edge = hard > 1.0f ? sc_bell : sc_puff;
    const int behind = r < 0.0f;
    int32_t l = (int32_t)fm_minf(lv * sc.gain, SC_LIGHT), i, i1, ddq;
    float k;
    r = fm_fabsf(r);
    x = 120.0f + (x - 120.0f) * sc.zoom, y = 120.0f + (y - 120.0f) * sc.zoom;
    if (l < 1 || r < 0.1f || x + r < 0.0f || y + r < 0.0f || x - r > 240.0f || y - r > 240.0f)
        return;
    k = 65536.0f * hard / (r * r);
    ddq = (int32_t)(-2.0f * k);
    i1 = clamp((int32_t)(y + r + 0.5f), 0, SC_W);
    for (i = clamp((int32_t)(y - r + 0.5f), 0, SC_W); i < i1; i++) {
        float dy = (float)i + 0.5f - y, hh = r * r - dy * dy, h = fm_sqrtf(hh), dx;
        int32_t j = clamp((int32_t)(x - h + 0.5f), 0, SC_W), j1 = clamp((int32_t)(x + h + 0.5f), 0, SC_W), q, dq;
        uint8_t *px = sc_row(i) + j;
        uint32_t from = 0, over = 0;     /* the ball is over it: from there, so many pixels */
        if (behind) {
            dx = (float)i + 0.5f - sc_ball.y, dx = fm_sqrtf(sc_ball.rr - dx * dx);
            from = (uint32_t)(sc_ball.x - dx + 0.5f), over = (uint32_t)(sc_ball.x + dx + 0.5f) - from;
        }
        dx = (float)j + 0.5f - x;
        q = (int32_t)((hh - dx * dx) * k);
        dq = (int32_t)(-(2.0f * dx + 1.0f) * k);
        for (; j < j1; j++, px++, q += dq, dq += ddq) {
            int32_t e = q >> 10, v = l * edge[e < 0 ? 0 : e > 64 ? 64 : e] >> 8;
            if (v > *px && (uint32_t)j - from >= over)
                *px = (uint8_t)v;
        }
    }
}
static void sc_disc(float x, float y, float r, float lv)     /* with a clean edge */
{
    float ro = r * sc.zoom + 0.8f, ri = fm_maxf(r * sc.zoom - 0.8f, 0.0f);
    sc_spot(x, y, ro, ro * ro / (ro * ro - ri * ri), lv);
}

/* a ball lit from the upper left: lv its bright side, dark the other one. What goes behind it asks sc_ball */
static void sc_put_ball(float x, float y, float r, float lv, float dark)
{
    static uint8_t shade[65];
    float ro, ri;
    int32_t dl;
    r = fm_maxf(r * sc.zoom, 2.0f);
    x = 120.0f + (x - 120.0f) * sc.zoom, y = 120.0f + (y - 120.0f) * sc.zoom;
    ro = r + 1.0f, ri = r - 1.0f;
    sc_ball.x = x, sc_ball.y = y, sc_ball.rr = r * r;
    dl = (int32_t)(0.64f / r * 32.0f * 65536.0f);
    for (int32_t i = 0; i <= 64; i++) {
        float t = sc_ease((float)i / 52.0f - 0.18f);
        shade[i] = (uint8_t)fm_minf(sc.gain * sc_mix(dark, lv, t * t), SC_LIGHT);
    }
    for (int32_t i = clamp((int32_t)(y - ro), 0, SC_W); i < clamp((int32_t)(y + ro) + 1, 0, SC_W); i++) {
        float dy = (float)i + 0.5f - y, h = fm_sqrtf(ro * ro - dy * dy), hi = fm_sqrtf(ri * ri - dy * dy);
        int32_t j = (int32_t)(x - h + 0.5f), j1 = (int32_t)(x + h + 0.5f), in = (int32_t)(x - hi + 1.0f);
        int32_t in1 = (int32_t)(x + hi), s;
        uint8_t *px = sc_row(i);
        s = (int32_t)((32.0f - 32.0f * (0.64f * ((float)j + 0.5f - x) + 0.77f * dy) / r) * 65536.0f);
        for (; j < j1; j++, s -= dl) {
            int32_t v = shade[s < 0 ? 0 : s > 64 << 16 ? 64 : s >> 16];
            if (j < in || j >= in1) {        /* its rim */
                float dx = (float)j + 0.5f - x;
                v = (int32_t)((float)v * sc_ease((ro * ro - dx * dx - dy * dy) / (ro * ro - ri * ri)));
            }
            if (v > px[j])
                px[j] = (uint8_t)v;
        }
    }
}

/* --------------------------------------------------------- what the music does --- */
/* how much of the beat, the loops or the keys is heard: they are drawn from their notes, which do not know how loud
 * they are. All of it from the level they come with up */
static float sc_heard(float level) { return fm_minf(1.0f, level / 0.7f); }
/* a note of the player's, key 0..26. far: how far off it is. on: that key of the panel is down */
static void sc_guest(uint32_t key, float vel, float far, int on)
{
    uint32_t i = sc.guests++ % 6u;
    sc.guest[i].key = on ? key : 31u;
    sc.guest[i].at = (float)key / 26.0f;
    sc.guest[i].hit = sc_heard(snd.keys) * (0.4f + 0.6f * vel);
    sc.guest[i].lit = sc.guest[i].age = 0.0f;
    sc.guest[i].far = far;
    sc.struck = sc.ms;
}
static void sc_follow(void)
{
    uint32_t i, k, keys = touch_keys();
    const float beat = sc.beat + sc.dt * (float)set_get(S_TEMPO) / 120.0f;
    sc.run = sc_toward(sc.run, mus_view.playing ? 1.0f : 0.0f, 1.5f);
    sc.near = sc_toward(sc.near, snd.near, 1.5f);
    sc.tone = sc_toward(sc.tone, set_frac(S_TONE), 0.5f);
    sc.fresh = sc_toward(sc.fresh, 1.0f, 0.8f);
    sc.beat = mus_view.playing ? 0.5f * ((float)(mus_view.beats & 1u) + mus_view.beat) : beat - fm_floorf(beat);
    for (i = 0; i < NLAYERS; i++)
        sc.layer[i] = sc_toward(sc.layer[i], snd_view.layer[i], i == L_PAD ? 2.0f : 0.5f);
    sc.layer[L_DUST] = sc.run * (set_get(S_DUST) ? set_frac(S_DUST_LEVEL) : 0.0f);   /* (always there while it runs) */
    if (mus_view.drum_hits[D_KICK] != sc.kicks) {
        sc.kicks = mus_view.drum_hits[D_KICK];
        sc.kick = sc_heard(snd.level[L_BEAT]) * mus_view.drum_vel[D_KICK];
    }
    sc.kick = sc_toward(sc.kick, 0.0f, 0.9f);
    for (i = 0, k = 0; i < LOOPS_MAX; i++)
        k += mus_view.loop[i].on;
    sc.loops = sc_toward(sc.loops, (float)k, 2.5f);
    for (i = 0; i < LOOPS_MAX; i++) {
        const float len = mus_view.loop[i].len;
        const float go = mus_view.playing && len > 0.5f ? sc.dt * mus_view.tempo / (60.0f * len) : 0.0f;
        const int other = len != sc.loop[i].len;             /* another loop has its number: first its light goes out */
        float at = 0.0f, d = mus_view.loop[i].phase - sc.loop[i].ph - go;
        for (k = 0; k < LOOPS_MAX; k++)
            if (mus_view.loop[k].on && (mus_view.loop[k].len < len || (mus_view.loop[k].len == len && k < i)))
                at += 1.0f;
        d = (d - fm_floorf(d + 0.5f)) * fm_minf(1.0f, 8.0f * sc.dt);         /* (after a jump it hurries there) */
        sc.loop[i].ph += go + fm_clampf(d, -0.6f * sc.dt, 0.6f * sc.dt);
        sc.loop[i].ph -= fm_floorf(sc.loop[i].ph);
        if (!other)
            sc.loop[i].at = sc.loop[i].on < 0.03f ? at : sc_toward(sc.loop[i].at, at, 2.5f);
        else if (sc.loop[i].light < 0.03f)
            sc.loop[i].len = len, sc.loop[i].at = at, sc.loop[i].ph = mus_view.loop[i].phase;
        d = mus_view.loop[i].on ? sc_heard(snd.level[L_LOOPS]) : 0.0f;
        sc.loop[i].on = sc_toward(sc.loop[i].on, d, 1.2f);
        sc.loop[i].light = sc_toward(sc.loop[i].light, other || sc.fresh < 0.9f ? 0.0f : d, other ? 0.4f : 1.2f);
        if (mus_view.loop[i].hits != sc.loop[i].hits) {
            sc.loop[i].hits = mus_view.loop[i].hits;
            sc.loop[i].hit = fm_maxf(sc.loop[i].hit, d * (0.35f + 0.65f * mus_view.loop[i].vel));
        }
        sc.loop[i].hit = sc_toward(sc.loop[i].hit, 0.0f, 2.5f);
        sc.loop[i].lit = sc_toward(sc.loop[i].lit, sc.loop[i].hit, 0.15f);
    }
    for (k = 0; k < NKEYS; k++)
        if ((keys & ~sc.held) >> k & 1u)
            sc_guest(k, (float)key_vel(k) / 127.0f, 0.0f, 1);
    sc.held = keys;
    if (mus_view.kept_hits != sc.kept) {
        sc.kept = mus_view.kept_hits;
        sc_guest((uint32_t)(mus_view.kept_note + 120 - 54) % 24u + 1u, 0.5f * mus_view.kept_vel, 1.0f, 0);
    }
    /* one from MIDI: nobody says which, so its place is by chance */
    if (!keys && snd_view.keys > 1.15f * sc.keys + 0.02f && sc.ms - sc.struck > 200u)
        sc_guest((uint32_t)(27.0f * sc_rnd(sc.guests)), 0.3f + snd_view.keys, 0.0f, 0);
    sc.keys = snd_view.keys;
    for (i = 0; i < 6u; i++) {
        sc.guest[i].age += sc.dt;
        sc.guest[i].hit = sc_toward(sc.guest[i].hit, 0.0f, 2.5f);
        if (keys >> sc.guest[i].key & 1u || (sc.guest[i].key == 31u && i == (sc.guests - 1u) % 6u))
            sc.guest[i].hit = fm_maxf(sc.guest[i].hit, 0.8f * sc.keys);      /* a key held down: as long as it sounds */
        sc.guest[i].lit = fm_minf(sc.guest[i].hit, fm_maxf(0.35f * sc.guest[i].hit, sc.guest[i].lit + 4.2f * sc.dt));
    }
}

/* ------------------------------------------------------------- environment 1 --- */
/* A large dim body low in the middle: the bass. Every loop goes round it on a line of its own, once while the loop goes
 * round, and glows on its notes. The haze is the pad, the innermost line stirs with the beat, the voice passes far
 * above */

/* body i, drawn from where it was in the last picture: one that rushes leaves a streak, not a row of dots */
static void sc_body(uint32_t i, float x, float y, float r, float lv)
{
    static struct { float x, y; } last[LOOPS_MAX];           /* on the screen, from its middle */
    const float dx = last[i].x / sc.zoom + 120.0f - x, dy = last[i].y / sc.zoom + 120.0f - y;
    const float far = sc.zoom * (fm_fabsf(dx) + fm_fabsf(dy));               /* (too far: it has just come up) */
    const uint32_t n = far > 60.0f ? 1u : 1u + (uint32_t)fm_minf(0.4f * far, 11.0f);
    for (uint32_t k = 0; k < n; k++)
        sc_spot(x + dx * (float)k / (float)n, y + dy * (float)k / (float)n, r, 1.0f, lv);
    last[i].x = (x - 120.0f) * sc.zoom, last[i].y = (y - 120.0f) * sc.zoom;
}
static void sc_env1(void)
{
    const float bass = sc.layer[L_BASS], pad = sc.layer[L_PAD], voice = sc.layer[L_VOICE], deep = set_frac(S_SPACE);
    const float stray = set_frac(S_DRIFT), tilt = -0.045f + 0.024f * stray * sc_wander(30, 47000);
    const float x = 120.0f + 16.0f * stray * sc_wander(31, 67000), y = 150.0f + 8.0f * stray * sc_wander(32, 59000);
    const float r = (40.0f + sc_wave(7000) + 6.0f * bass) * (1.0f - 0.3f * sc.apart);
    const float out = 1.0f + 0.5f * sc.apart;
    static float was = 1.0f, zoom = 1.0f;    /* the last picture's out and sc.zoom */
    sc_oval_t o = {x, y, 172.0f, 114.0f, 0.6f * tilt, 1.4f * set_frac(S_WEAR), 0, 0};
    uint32_t i;
    if (sc.full) {
        sc_haze(x - 24.0f, y - 36.0f, 88.0f, 68.0f, 21.0f + 18.0f * pad);
        sc_haze(x + 40.0f * sc_wander(1, 23000), y - 56.0f + 14.0f * sc_wander(2, 19000), 150.0f, 92.0f,
                19.0f + 10.0f * pad);
        sc_put_ball(x, y, r, 84.0f + 44.0f * bass, 3.0f);
        for (i = 0; i < 24u; i++) {          /* the dust: far points of light, each breathing in its own time */
            const float dx = sc_rnd(i * 3u + 5u) * 240.0f - x, dy = sc_rnd(i * 3u + 6u) * 236.0f - y;
            const float lv = (0.3f + sc.layer[L_DUST]) * 56.0f * (1.0f + sc_wave(6000u + i * 311u));
            sc_spot(x + dx * out, y + dy * out, -1.1f - 0.7f * sc_rnd(i * 3u + 7u), 1.2f, lv);
            if (out != was || sc.zoom != zoom)       /* they rush: a line from where they were */
                sc_line(120.0f + (x + dx * was - 120.0f) * zoom / sc.zoom,
                        120.0f + (y + dy * was - 120.0f) * zoom / sc.zoom, x + dx * out, y + dy * out, -1.1f, lv);
        }
        was = out, zoom = sc.zoom;
        if (voice > 0.01f) {
            const float at = 0.72f + 0.10f * sc_wander(40, 9000);
            sc_arc(&o, at, 0.17f, 1.8f, 150.0f * voice, 0, 1);
            sc_arc(&o, at, -0.17f, 1.8f, 150.0f * voice, 0, 1);
        }
        o.a = 51.0f + 4.0f * sc.kick, o.b = 0.3f * o.a, o.tilt = tilt;
        sc_arc(&o, 0, 0.5f, 1.5f, 14.0f + 40.0f * sc.kick, 14.0f + 40.0f * sc.kick, 1);
    }
    o.far = 1;
    for (i = 0; i < LOOPS_MAX; i++) {
        const float ph = sc.loop[i].ph + 0.381966f * (float)i + 0.1f;        /* (each starts at a place of its own) */
        const float on = sc.loop[i].on, light = sc.loop[i].light, lit = fm_maxf(sc.loop[i].lit, 0.7f * sc.apart);
        const float s = fm_sin_turns(ph), c = sc_cos(ph), near = 1.0f + 0.4f * s * deep;
        const float size = s < 0.0f ? -near : near;          /* (its far half passes behind the ball) */
        float px, py, ct, st;
        if (on < 0.02f)
            continue;
        o.a = 62.0f + sc.loop[i].at * sc_mix(5.0f, 11.0f, deep);
        o.a *= 1.0f + sc.apart * (0.35f + 0.5f * sc_rnd(i + 70u));
        o.b = o.a * (0.30f + 0.07f * stray * sc_wander(20u + i, 61000));
        o.tilt = tilt + 0.05f * stray * sc_wander(50u + i, 53000);
        o.seed = 60u + i;
        if (sc.full)
            sc_arc(&o, ph, -1.0f, 1.5f, on * 22.0f + light * (38.0f + 90.0f * lit), on * 22.0f, 0.45f);
        if (light < 0.02f)
            continue;
        ct = sc_cos(o.tilt), st = fm_sin_turns(o.tilt);
        px = o.a * c * ct - o.b * s * st, py = o.a * c * st + o.b * s * ct;
        if (lit > 0.05f)
            sc_spot(x + px, y + py, (10.0f + 10.0f * lit) * size, 1.0f, light * 100.0f * lit);
        sc_body(i, x + px, y + py, (4.4f + 2.0f * lit) * size, light * (190.0f + 50.0f * lit));
    }
    for (i = 0; i < 6u; i++) {               /* the player's notes: bodies over it, low notes left, high notes right */
        const float lit = sc.guest[i].lit * (1.0f - 0.5f * sc.guest[i].far), at = 0.53f + 0.44f * sc.guest[i].at;
        const float off = 1.0f + 0.16f * sc.guest[i].far + 0.012f * sc.guest[i].age;
        const float px = x + 100.0f * off * sc_cos(at), py = y + 96.0f * off * fm_sin_turns(at);
        if (lit < 0.01f)
            continue;
        sc_spot(px, py, 12.0f + 14.0f * lit, 1.0f, 100.0f * lit);
        sc_disc(px, py, 1.5f + 2.5f * lit, 240.0f * fm_minf(1.0f, 1.5f * lit));
    }
}

/* ------------------------------------------------------------- environment 2 --- */
/* Tall lines, one for each loop: a light goes down each, once while the loop goes round, and on its note the line
 * swings, wide for a low one. The pad is a band of light that moves across, and shows the lines behind that nobody
 * plays; the bass sways them all, the beat shakes them at the foot, the voice drifts among them as a soft light */
static struct {
    float band, x, y;                    /* where the band is; where the voice's light is */
    float sway, top, foot;               /* how far they sway now; how wide apart they are at the top and at the foot */
} sc_by;
static float sc_shine(float x, float y)  /* how much light falls there */
{
    const float d = (x - sc_by.band) / 38.0f, dx = (x - sc_by.x) / 34.0f, dy = (y - sc_by.y) / 40.0f;
    return (0.5f + 2.0f * sc.layer[L_PAD]) * fm_exp2f(-d * d) + 3.0f * sc.layer[L_VOICE] * fm_exp2f(-dx * dx - dy * dy);
}
/* one line: x in the middle, swing how far it swings there; seed: where it is thin. The wider it swings the fainter
 * it is, and the clearer its two edges are: it has hardly more light to give than a still one */
static void sc_upright(float x, float swing, float lv, uint32_t seed)
{
    const float wear = 0.7f * set_frac(S_WEAR), edge = 0.6f * fm_minf(1.0f, 0.25f * swing - 0.5f);
    sc_pt_t *const at = sc_pen + SC_PEN - 33u;               /* (behind those drawn) w: how far it swings there */
    uint32_t k;
    for (k = 0; k <= 32u; k++) {
        const float s = (float)k / 32.0f, arch = fm_sin_turns(0.5f * s);
        const float shake = s > 0.8f ? 7.0f * sc.kick * (s - 0.8f) * (sc.n & 2u ? 1.0f : -1.0f) : 0.0f;
        const float px = 120.0f + (x - 120.0f) * sc_mix(sc_by.top, sc_by.foot, s) + sc_by.sway * arch;
        at[k] = (sc_pt_t){px + shake, -2.0f + 244.0f * s, swing * arch, lv * fm_minf(1.0f, 0.3f + 2.0f * arch)};
        at[k].lv *= (1.0f + sc_shine(px, at[k].y)) * (1.0f - wear * sc_rnd(seed * 64u + k));
    }
    for (int e = edge > 0.0f ? -1 : 0; e <= (edge > 0.0f); e++) {
        for (k = 0; k <= 32u; k++)
            sc_pen[k] = e ? (sc_pt_t){at[k].x + (float)e * at[k].w, at[k].y, 1.4f, edge * at[k].lv}
                          : (sc_pt_t){at[k].x, at[k].y, 1.2f + at[k].w, at[k].lv / (1.0f + 0.2f * at[k].w)};
        sc_stroke(33);
    }
}
static void sc_env2(void)
{
    const float pad = sc.layer[L_PAD], voice = sc.layer[L_VOICE], deep = set_frac(S_SPACE), stray = set_frac(S_DRIFT);
    float bare = 1.0f, sum = 0.0f;       /* bare: no loop has a line: 1; then the others stand out more */
    uint32_t i, k;
    for (i = 0; i < LOOPS_MAX; i++)
        bare = fm_maxf(0.0f, bare - sc.loop[i].on);
    sc_by.band = 120.0f + 104.0f * sc_wave(41000);
    sc_by.sway = (3.0f + 5.0f * stray) * sc.layer[L_BASS] * sc_wave(7300);
    sc_by.x = 120.0f + 80.0f * sc_wander(70, 8000);
    sc_by.y = sc_toward(sc_by.y, 170.0f - 2.2f * (float)((int32_t)mus_view.voice_note - 60), 1.5f);
    sc_by.top = sc_mix(0.94f, 0.42f, deep) * (1.0f + 0.8f * sc.apart);
    sc_by.foot = sc_mix(1.06f, 1.5f, deep) * (1.0f + 0.8f * sc.apart);
    if (sc.full) {
        sc_haze(sc_by.band, 108.0f, 66.0f, 140.0f, 29.0f + 14.0f * pad);
        sc_haze(120.0f, 240.0f, 170.0f, 84.0f, 32.0f + 8.0f * sc.kick);
        sc_haze(sc_by.x, sc_by.y, 30.0f, 32.0f, 24.0f * voice);
    }
    for (i = 0; sc.full && i < 17u; i++) {
        const float x = 2.0f + 14.7f * (float)i + 5.0f * sc_rnd(i + 31u);
        const float lv = (9.0f + 16.0f * sc_rnd(i + 53u)) * (1.0f + bare);
        for (k = 0; k < 9u; k++) {
            const float s = (float)k / 8.0f, y = -2.0f + 244.0f * s, px = 120.0f + (x - 120.0f) * (0.8f + 0.4f * s);
            sc_pen[k] = (sc_pt_t){px, y, 1.15f, 0.85f * lv * (1.0f + sc_shine(px, y)) * (k % 8u ? 1.0f : 0.4f)};
        }
        sc_stroke(9);
    }
    for (i = 0; i < LOOPS_MAX; i++) {
        const float on = sc.loop[i].on, lit = fm_maxf(sc.loop[i].lit, 0.7f * sc.apart), at = sc.loop[i].at;
        const float x = 120.0f + (at - 0.5f * (sc.loops - 1.0f)) * 26.0f + 5.0f * sc_noise(80, at) +
                        9.0f * stray * (sc_noise(90, at + 0.5f) + sc_wander(90u + i, 37000));
        const float low = 1.0f - fm_clampf((float)(mus_view.loop[i].note - 48) / 40.0f, 0.0f, 1.0f);
        const float swing = lit * lit * (6.0f + 9.0f * low);
        if (on < 0.02f)
            continue;
        if (sc.full)
            sc_upright(x, swing, on * (40.0f + 40.0f * lit), i);
        for (k = 0; k < 9u; k++) {           /* its light, on the way down, trailing upwards */
            const float s = sc.loop[i].ph + 0.016f - 0.024f * (float)k, u = 1.0f - (float)k / 8.0f;
            const float arch = s > 0.0f ? fm_sin_turns(0.5f * s) : 0.0f;
            const float l = sc.loop[i].light * (190.0f + 50.0f * lit) * fm_minf(1.0f, 6.0f * arch) * u;
            const float px = 120.0f + (x - 120.0f) * sc_mix(sc_by.top, sc_by.foot, s) + sc_by.sway * arch;
            sc_pen[k] = (sc_pt_t){px, -2.0f + 244.0f * s, 1.7f + 0.5f * swing * arch * u, k ? l : 0.0f};
        }
        sc_stroke(9);
    }
    /* the player's notes: a line of its own each, low notes left. They share their light: a chord is no flash. One
     * that is still coming is drawn in every picture */
    for (i = 0; i < 6u; i++)
        sum += sc.guest[i].lit;
    sum = fm_sqrtf(fm_maxf(sum, 1.0f));
    for (i = 0; i < 6u; i++) {
        const float at = sc.guest[i].at, lit = sc.guest[i].lit * (1.0f - 0.5f * sc.guest[i].far);
        if (lit > 0.01f && (sc.full || sc.guest[i].lit < sc.guest[i].hit))
            sc_upright(20.0f + 200.0f * at, lit * lit * (14.0f - 8.0f * at), 190.0f * lit / sum, 9);
    }
}

/* ------------------------------------------------------------- environment 3 --- */
/* A wide dark plane, seen at a slant. Every loop has its place: its note lands there and sends out rings. The pad is a
 * long light down its middle, and the rings bend it; the bass makes it sway slowly, the voice is a second light that
 * drifts, the dust small rings everywhere */
#define SC_HITS 20u
static struct { float x, y, age, life, lv, r, now; } sc_hit[SC_HITS];   /* r: its outer ring; now: its light */
static uint32_t sc_hits;
static float sc_edge;                    /* the row where the plane ends */
static void sc_land(float x, float y, float life, float lv)
{
    uint32_t i = sc_hits % SC_HITS;
    if (lv < 0.05f)                      /* (an old note, or one that nobody hears) */
        return;
    sc_hits++;
    sc_hit[i].x = x, sc_hit[i].y = y, sc_hit[i].age = 0.0f, sc_hit[i].life = life, sc_hit[i].lv = lv;
    sc_hit[i].r = sc_hit[i].now = 0.0f;
}
static float sc_near(float y)            /* how near that row is, 0..1 */
{
    return fm_clampf((y - sc_edge) / (240.0f - sc_edge), 0.0f, 1.0f);
}
static float sc_slant(float y) { return 0.26f + 0.16f * sc_near(y); }    /* a ring's height there, by its width */
/* a long light on the plane: two sets of waves come nearer, small and close far away, wide near by, and it shines where
 * both turn the same way */
static void sc_long_light(float x, float wide, float lv)
{
    static int8_t sine[256];
    const float swell = 0.4f * sc.layer[L_BASS] * sc_wave(9000), t = sc_turn(8 * 3600 * 1000) * 7200.0f;
    const int32_t calm = 24 + (int32_t)(50.0f * set_frac(S_WEAR));
    if (!sine[64])
        for (uint32_t i = 0; i < 256u; i++)
            sine[i] = (int8_t)(127.0f * fm_sin_turns((float)i / 256.0f));
    for (int32_t row = 0; row < SC_W; row++) {
        const float y = 120.0f + ((float)row - 120.0f) / sc.zoom, far = y - sc_edge, d = far / (240.0f - sc_edge);
        const float wave = 9.9f * fm_log2f(1.0f + fm_maxf(far, 0.0f) / 65.0f), w = sc.zoom * wide * (0.5f + 1.5f * d);
        const int32_t l = (int32_t)(fm_minf(sc.gain * lv, SC_LIGHT) * (1.0f - 0.45f * d) * fm_minf(1.0f, 0.15f * far));
        float bend = 0.0f, c, a;
        uint32_t p, q, across;
        int32_t j, j1, f, k;
        uint8_t *px = sc_row(row);
        if (l < 1 || y > 240.0f)
            continue;
        for (uint32_t i = 0; i < SC_HITS; i++) {             /* the rings push it aside */
            float dx, dy, e;
            if (sc_hit[i].age >= sc_hit[i].life || sc_hit[i].life < 2.0f)
                continue;
            dx = x - sc_hit[i].x, dy = (y - sc_hit[i].y) / sc_slant(sc_hit[i].y), e = sc_hit[i].r + 18.0f;
            if (dx > e || dx < -e || dy > e || dy < -e)
                continue;                                    /* (most are far off) */
            e = (fm_sqrtf(dx * dx + dy * dy) - sc_hit[i].r) * 0.14f;
            if (e > -2.5f && e < 2.5f)
                bend += (dx < 0.0f ? -e : e) * fm_exp2f(-e * e) * sc_hit[i].now;
        }
        c = x + (2.0f + 6.0f * d) * fm_sin_turns(0.21f * wave - 0.11f * t) + 20.0f * bend;
        c = 120.0f + (c - 120.0f) * sc.zoom, k = (int32_t)(65536.0f / w);
        j = clamp((int32_t)(c - w + 0.5f), 0, SC_W), j1 = clamp((int32_t)(c + w + 0.5f), 0, SC_W);
        f = (int32_t)(((float)j + 0.5f - c + w) * (65536.0f / w));
        a = wave - 0.23f * t + swell + bend, p = (uint32_t)(int32_t)((a - fm_floorf(a + 0.5f)) * 4294967040.0f);
        a = 1.31f * wave - 0.31f * t + swell, q = (uint32_t)(int32_t)((a - fm_floorf(a + 0.5f)) * 4294967040.0f);
        across = (uint32_t)(4294967040.0f / fm_maxf(sc.zoom * (30.0f + 110.0f * d), 1.0f));
        for (; j < j1; j++, f += k, p += across, q -= across) {
            int32_t v = sine[p >> 24] + sine[q >> 24] - calm;
            if (v <= 0)
                continue;
            v = (v > 160 ? 160 : v) * (l * sc_bell[f >> 10] >> 8) / 160;
            if (v > px[j])
                px[j] = (uint8_t)v;
        }
    }
}
static void sc_env3(void)
{
    static const uint8_t AT[LOOPS_MAX][2] = {{66, 172}, {176, 136}, {104, 208}, {204, 196},
                                             {36, 124}, {140, 118}, {28, 214}, {218, 120}};
    static uint32_t seen[LOOPS_MAX], met;
    static float next, burst;
    const float pad = sc.layer[L_PAD], voice = sc.layer[L_VOICE], bass = sc.layer[L_BASS];
    const float stray = 40.0f * set_frac(S_DRIFT);
    uint32_t i, k;
    sc_edge = sc_mix(48.0f, 96.0f, set_frac(S_SPACE));
    for (i = 0; i < LOOPS_MAX; i++)
        if (sc.loop[i].hits != seen[i] || sc.burst > burst) {
            seen[i] = sc.loop[i].hits;
            sc_land((float)AT[i][0] + stray * (sc_rnd(seen[i] + 40u * i) - 0.5f),
                    (float)AT[i][1] + 0.5f * stray * (sc_rnd(seen[i] + 40u * i + 7u) - 0.5f), 3.6f,
                    fm_maxf(sc.loop[i].hit, 0.6f * sc.burst));
        }
    burst = sc.burst;
    for (met = sc.guests - met > 6u ? sc.guests - 6u : met; met != sc.guests; met++)
        sc_land(20.0f + 200.0f * sc.guest[met % 6u].at, sc.guest[met % 6u].far > 0.0f ? 124.0f : 190.0f, 3.6f,
                sc.guest[met % 6u].hit * 1.2f);
    if ((next -= sc.dt * sc.layer[L_DUST]) < 0.0f) {
        next = 0.12f + 0.3f * sc_rnd(sc.n);
        sc_land(sc_rnd(sc.n + 1u) * 240.0f, sc_mix(sc_edge + 6.0f, 238.0f, sc_rnd(sc.n + 2u)), 1.2f, 0.25f);
    }
    if (sc.full) {
        sc_haze(120.0f, sc_edge - 4.0f, 110.0f, 38.0f, 28.0f + 20.0f * pad);
        sc_haze(120.0f, 160.0f, 140.0f, 90.0f, 25.0f + 5.0f * pad + 6.0f * bass * (1.0f + sc_wave(9000)));
        sc_long_light(120.0f + stray * 0.6f * sc_wander(61, 29000), 26.0f * (1.0f + sc.apart), 60.0f + 150.0f * pad);
        if (voice > 0.01f)
            sc_long_light(120.0f + 84.0f * sc_wander(60, 13000), 12.0f, 190.0f * voice);
    }
    for (i = 0; i < SC_HITS; i++) {
        const float x = sc_hit[i].x, y = sc_hit[i].y, big = 0.4f + 0.8f * sc_near(y);
        const int small = sc_hit[i].life < 2.0f;
        float u = sc_hit[i].age / sc_hit[i].life, lv, r;
        if (!(u < 1.0f))
            continue;
        sc_hit[i].age += sc.dt;
        lv = sc_hit[i].now = sc_hit[i].lv * fm_minf(1.0f, 1.25f - 1.25f * u) * fm_minf(1.0f, 1.8f - 1.8f * u);
        r = sc_hit[i].r = big * (3.0f + 21.0f * sc_hit[i].age * (1.0f - 0.35f * u));
        for (k = 0; k < (small ? 1u : 3u) && r > 2.5f * big; k++, r -= 12.0f * big, lv *= 0.6f) {
            sc_oval_t o = {x, y, r, r * sc_slant(y), 0, set_frac(S_WEAR), 0, i};
            sc_arc(&o, 0.75f, 0.5f, 1.2f + 0.6f * big, 240.0f * lv, 90.0f * lv, 1);
            sc_arc(&o, 0.75f, -0.5f, 1.2f + 0.6f * big, 240.0f * lv, 90.0f * lv, 1);
        }
        u = 1.0f - 3.0f * sc_hit[i].age;
        if (!small && u > 0.0f) {            /* how it came down */
            sc_pen[0] = (sc_pt_t){x, y - 64.0f * big, 0.8f, 0.0f};
            sc_pen[1] = (sc_pt_t){x, y - 14.0f * big, 1.0f, 110.0f * sc_hit[i].lv * u};
            sc_pen[2] = (sc_pt_t){x, y, 1.0f, 0.0f};
            sc_stroke(3);
        }
    }
}

/* ----------------------------------------------------- the controls' shapes --- */
/* When a control is used the picture steps back and the control's own shape stands in the middle, with an arc along the
 * edge as long as its value. Each has its own form and movement: nobody has to read it, or see its colour */
#define SC_SHOWN 1200u                   /* ms it stays after the last use; then it melts away */
static struct {
    uint32_t what, ms, since;            /* the control; its last use; when its shape came up, or it was switched */
    float v, open, turn;                 /* its value; a switch opening or closing, 0..1; a hand or a disc, gliding */
    float lit;                           /* its light: half of it at once, all of it five pictures later, or it flashes;
                                          * then how much of it is left while it melts */
    int up, gone;                        /* it is shown; what is there of the shape before it must go now */
    uint8_t was[NSET];                   /* the settings a moment ago: from where a switch opens or closes */
} sc_use;

static void sc_bow(float x, float y, float r, float at, float len, float w, float lv)     /* a part of a circle */
{
    sc_oval_t o = {x, y, r, r, 0, 0, 0, 0};
    sc_arc(&o, at, len, w, lv, lv, 1);
}
static void sc_wavy(float x0, float x1, float y, float high, float waves, float at, float teeth, float w, float lv)
{
    for (uint32_t k = 0; k < SC_PEN; k++) {
        const float u = (float)k / (float)(SC_PEN - 1u), a = u * waves - at;
        const float up = fm_sin_turns(a) - 0.16f * teeth * fm_sin_turns(3.0f * a);
        sc_pen[k] = (sc_pt_t){sc_mix(x0, x1, u), y - high * up, w, lv * fm_minf(1.0f, 8.0f * fm_minf(u, 1.0f - u))};
    }
    sc_stroke(SC_PEN);
}
/* a layer's shape. open 0: a thin still outline that has sunk a little .. 1: full and moving; size 0..1 */
static void sc_layer_shape(uint32_t layer, float open, float size, float t)
{
    const float y = 120.0f + 16.0f * (1.0f - open), lv = sc_mix(90.0f, 210.0f, open), w = sc_mix(1.0f, 1.6f, open);
    uint32_t i;
    t *= open;
    switch (layer) {
    case L_BEAT:                         /* a big drum and a small one, in turn */
        for (i = 0; i < 2u; i++) {
            const float at = sc.beat + 0.5f * (float)i, u = at - fm_floorf(at);
            const float hit = open * fm_minf(1.0f, 18.0f * u) * fm_exp2f(-7.0f * u);     /* (never at once: no flash) */
            const float x = i ? 162.0f : 100.0f, r = (i ? 18.0f : 36.0f) * size, cy = y + (i ? -20.0f : 6.0f);
            sc_ring(x, cy, r + 3.0f * hit * size, w, lv);
            sc_spot(x, cy, 0.86f * r, 2.0f, open * (34.0f + 130.0f * hit));
        }
        break;
    case L_BASS:                         /* one long low wave */
        sc_wavy(46, 194, y + 8.0f, (6.0f + 18.0f * open) * size, 1.0f, 0.22f * t, 0, sc_mix(1.0f, 4.0f, open), lv);
        break;
    case L_PAD:                          /* three soft wide bars, floating */
        for (i = 0; i < 3u; i++) {
            const float x = 120.0f + 9.0f * open * fm_sin_turns(0.14f * t + 0.37f * (float)i);
            const float cy = y + 27.0f * ((float)i - 1.0f) * sc_mix(0.6f, 1.0f, size);
            const float half = (i == 1u ? 62.0f : 50.0f) * size, high = sc_mix(1.0f, 4.5f + 4.5f * size, open);
            sc_pen[0] = (sc_pt_t){x - half, cy, high, 0};
            sc_pen[1] = (sc_pt_t){x - 0.7f * half, cy, high, sc_mix(90.0f, 150.0f, open)};
            sc_pen[2] = (sc_pt_t){x + 0.7f * half, cy, high, sc_mix(90.0f, 150.0f, open)};
            sc_pen[3] = (sc_pt_t){x + half, cy, high, 0};
            sc_stroke(4);
        }
        break;
    case L_LOOPS:                        /* three wheels of different size, turning at different speeds */
        for (i = 0; i < 3u; i++) {
            static const uint8_t AT[3][3] = {{96, 134, 34}, {158, 118, 22}, {126, 76, 14}};
            const float x = 120.0f + ((float)AT[i][0] - 120.0f) * sc_mix(0.7f, 1.0f, size);
            const float cy = y + ((float)AT[i][1] - 120.0f) * sc_mix(0.7f, 1.0f, size);
            const float r = (float)AT[i][2] * size, at = t * (0.16f + 0.13f * (float)i);
            sc_bow(x, cy, r, at, sc_mix(1.0f, 0.8f, open), w, lv);
            if (open > 0.3f)
                sc_disc(x + r * sc_cos(at - 0.1f), cy + r * fm_sin_turns(at - 0.1f), 2.0f + 2.0f * size, 235.0f * open);
        }
        break;
    case L_VOICE:                        /* a thin line that opens like a mouth and closes */
        for (i = 0; i < 2u; i++) {
            const float high = (3.0f + open * (13.0f - 13.0f * sc_cos(0.36f * t))) * size;
            for (uint32_t k = 0; k <= 24u; k++) {
                const float u = (float)k / 24.0f, a = fm_sin_turns(0.5f * u) * fm_sin_turns(0.5f * u);
                sc_pen[k] = (sc_pt_t){120.0f + (124.0f * u - 62.0f) * size, y + (i ? 1.0f : -0.75f) * high * a, w, lv};
            }
            sc_stroke(25);
        }
        break;
    default:                             /* a drift of fine specks; the more dust, the more of them */
        size = 0.4f + 0.6f * size;
        for (i = 0; i < (uint32_t)(100.0f * size) - 40u; i++) {
            float x = sc_rnd(i * 2u + 300u) + 0.05f * t * (0.6f + sc_rnd(i));
            float cy = sc_rnd(i * 2u + 301u) - 0.035f * t, d;
            x = 2.0f * (x - fm_floorf(x)) - 1.0f, cy = 2.0f * (cy - fm_floorf(cy)) - 1.0f;
            d = 1.0f - x * x - cy * cy;
            if (d > 0.0f)
                sc_disc(120.0f + 66.0f * size * x, y + 66.0f * size * cy, 0.7f + 1.2f * sc_rnd(i + 40u) * open,
                        1.1f * lv * fm_minf(1.0f, 3.0f * d) * (0.5f + 0.5f * sc_rnd(i + 80u)));
        }
        if (open < 1.0f)
            sc_ring(120.0f, y, 66.0f * size, 1.0f, 90.0f * (1.0f - open));
    }
}
/* two rings linked as in a chain (link 1), or only near each other, x1 y1 and x2 y2 */
static void sc_links(float x1, float y1, float x2, float y2, float r, float w, float lv)
{
    const float dx = x2 - x1, dy = y2 - y1, d = fm_sqrtf(dx * dx + dy * dy);
    const float gap = d < 1.8f * r ? 0.05f : 0.0f;           /* where one passes behind the other */
    float at = 0.0f, half = 0.0f;
    /* the angle towards the other, and to where they cross: found by halves (there is no arc cosine) */
    for (float step = 0.25f; step > 0.001f; step *= 0.5f) {
        const float up = (dx * -fm_sin_turns(at) + dy * sc_cos(at)) >= 0.0f ? step : -step;
        at += up;
        half += sc_cos(half + step) * r > 0.5f * d ? step : 0.0f;
    }
    sc_bow(x1, y1, r, at + half + gap, 1.0f - 2.0f * gap, w, lv);
    sc_bow(x2, y2, r, at + 0.5f + half + gap, 1.0f - 2.0f * gap, w, lv);
}

static void sc_shape(void)
{
    const uint32_t s = sc_use.what;
    const float v = sc_use.v, open = sc_use.open, t = (float)(sc.ms - sc_use.since) / 1000.0f;
    const float x = 120.0f, y = 120.0f;
    uint32_t i;
    float a, b, r;
    switch (s) {
    case S_TEMPO:                        /* a pendulum in time; a fast one is short */
        r = 122.0f - 46.0f * v;
        for (i = 3; i--;) {              /* (where it was a moment ago too: what moves fast is blurred) */
            a = 0.085f * sc_cos(sc.beat - 0.0055f * (float)i), b = 1.0f - 0.14f * (float)i;
            sc_pen[0] = (sc_pt_t){x, 60, 1.2f, 40 * b};
            sc_pen[1] = (sc_pt_t){x + r * fm_sin_turns(a), 60 + r * sc_cos(a), 1.2f, 180 * b};
            sc_stroke(2);
            sc_disc(sc_pen[1].x, sc_pen[1].y, 9, 225 * b);
        }
        sc_disc(x, 60, 2.4f, 150);
        break;
    case S_DRIFT:                        /* a dot straying round a middle, as far as the value */
        r = 10.0f + 53.0f * v;
        sc_ring(x, y, r, 1.1f, 95);
        sc_disc(x, y, 2.2f, 130);
        a = 0.2f * t + 0.22f * sc_wander(90, 1400), b = r * (0.62f + 0.38f * sc_wander(91, 1100));
        sc_disc(x + b * sc_cos(a), y + b * fm_sin_turns(a), 5, 225);
        break;
    case S_NOTES:                        /* a seed head: as many seeds as the value */
        for (i = 0; i < 2u + (uint32_t)(22.0f * v + 0.5f); i++) {
            r = 13.0f * fm_sqrtf((float)i + 0.35f), a = 0.381966f * (float)i + 0.02f * t;
            sc_disc(x + r * sc_cos(a), y + r * fm_sin_turns(a), 3.8f, 215);
        }
        break;
    case S_TONE:                         /* one wave, round and slow .. finely toothed */
        sc_wavy(52, 188, y, 25.0f - 9.0f * v, 2.0f + 8.0f * v * v + v, 0.25f * t, v, 1.6f, 215);
        break;
    case S_SPACE:                        /* rings going away into the depth */
        b = 0.3f * t - fm_floorf(0.3f * t);
        for (i = 0; i < 7u; i++) {
            const float deep = (float)i + b, k = 1.0f / (1.0f + (0.015f + 0.5f * v) * deep);
            sc_ring(x, y - 26.0f * v * (1.0f - k), 63.0f * k, 0.8f + 0.9f * k,
                    215.0f * (i ? 1.0f : fm_minf(1.0f, 2.0f * b)) * (1.0f - deep / 7.0f) * (0.4f + 0.6f * k));
        }
        break;
    case S_WEAR:                         /* a record's groove: whole, or broken and wavy */
        for (i = 0; i < 3u; i++) {
            sc_oval_t o = {x, y, 62.0f - 9.0f * (float)i, 0, 0.12f * t, 3.2f * v, 0, 5u + i};
            o.b = o.a;
            sc_arc(&o, 0, 1, 1.2f, 205, 205, 1);
        }
        sc_disc(x, y, 3, 160);
        break;
    case S_ROOT:                         /* twelve places in a ring, a hand on one */
        a = (float)(uint32_t)(11.0f * v + 0.5f) / 12.0f - 0.25f - sc_use.turn;
        sc_use.turn = sc_use.turn + (a - fm_floorf(a + 0.5f)) * fm_minf(1.0f, 14.0f * sc.dt);
        for (i = 0; i < 12u; i++) {
            const int on = i == (uint32_t)(11.0f * v + 0.5f);
            a = (float)i / 12.0f - 0.25f;
            sc_disc(x + 60.0f * sc_cos(a), y + 60.0f * fm_sin_turns(a), on ? 7.5f : 2.6f, on ? 235.0f : 120.0f);
        }
        sc_line(x, y, x + 45.0f * sc_cos(sc_use.turn), y + 45.0f * fm_sin_turns(sc_use.turn), 1.6f, 190);
        sc_disc(x, y, 3, 190);
        break;
    case S_BEAT: case S_BASS: case S_PAD: case S_LOOPS: case S_VOICE: case S_DUST:
        sc_layer_shape(s - S_BEAT, open, 1, t);
        break;
    case S_BEAT_LEVEL: case S_BASS_LEVEL: case S_PAD_LEVEL: case S_LOOPS_LEVEL: case S_VOICE_LEVEL: case S_DUST_LEVEL:
        sc_layer_shape(s - S_BEAT_LEVEL, 1, 0.28f + 0.72f * v, t);
        break;
    case S_SWING:                        /* two dots hopping, one long, one short */
        r = 0.5f + v / 6.0f, a = 2.0f * sc.beat, a -= fm_floorf(a);
        for (i = 0; i < 2u; i++) {
            const float len = i ? 1.0f - r : r, x0 = i ? 58.0f + 124.0f * r : 58.0f;
            sc_line(x0 + 4.0f, 146, x0 + 124.0f * len - 4.0f, 146, 1.6f, 150);
            for (uint32_t k = 3; k--;) {
                const float u = fm_clampf((a - 0.011f * (float)k - (i ? r : 0.0f)) / len, 0.0f, 1.0f);
                b = 1.0f - 0.14f * (float)k;
                sc_disc(x0 + 62.0f * len, 135.0f - 440.0f * u * (1.0f - u) * len * len, 7, 225.0f * b);
            }
        }
        break;
    case S_KEYS_LEVEL:                   /* a few plain keys, rising */
        for (i = 0; i < 5u; i++) {
            const float x0 = 61.0f + 24.5f * (float)i, wave = fm_sin_turns(0.5f * t - 0.17f * (float)i);
            const float up = 142.0f - 66.0f * v * (0.86f + 0.14f * wave);
            sc_line(x0, 158, x0, up, 1.3f, 205);
            sc_line(x0, up, x0 + 20.0f, up, 1.3f, 205);
            sc_line(x0 + 20.0f, up, x0 + 20.0f, 158, 1.3f, 205);
            sc_line(x0, 158, x0 + 20.0f, 158, 1.3f, 205);
        }
        break;
    case S_OCTAVE:                       /* five steps, one of them raised */
        for (i = 0; i < 5u; i++) {
            const int on = i == (uint32_t)(4.0f * v + 0.5f);
            const float x0 = 57.0f + 26.0f * (float)i;
            const float up = 158.0f - 13.0f * (float)i - (on ? 16.0f * sc_ease(t * 5.0f + 0.4f) : 0.0f);
            sc_line(x0, up, x0 + 22.0f, up, on ? 2.6f : 1.3f, on ? 230.0f : 115.0f);
            if (on)
                sc_disc(x0 + 11.0f, up - 13.0f, 4.5f, 230);
        }
        break;
    case S_PULSE:                        /* a dot that comes again and again along a line; the line sinks, one rests */
        b = 132.0f + 16.0f * (1.0f - open);
        sc_line(54, b, 186, b, 1.1f, 110);
        for (i = 0; i < 7u; i++) {
            a = 14.0f * sc.beat - (float)i, a -= 7.0f * fm_floorf(a / 7.0f);     /* how long ago it was there */
            sc_disc(66.0f + 18.0f * (float)i, b - 11.0f, 6, 230.0f * open * fm_exp2f(-0.8f * a));
        }
        sc_disc(66, b - 9.0f, 7, 190.0f * (1.0f - open));
        break;
    case S_KEEP:                         /* a ring that closes and turns; one that opens and drifts apart */
        if (v > 0.5f) {
            const sc_oval_t o = {x, y, 52, 52, 0, 0, 0, 0};
            sc_arc(&o, 0.3f * t, -sc_mix(0.5f, 0.97f, sc_ease(t * 1.6f)), 2.2f, 235, 60, 1);
            sc_disc(x + 52.0f * sc_cos(0.3f * t), y + 52.0f * fm_sin_turns(0.3f * t), 5, 235);
        } else {
            for (i = 0; i < 3u; i++) {
                a = (float)i / 3.0f + 0.08f, r = 3.0f + 20.0f * sc_ease(t * 0.8f);
                sc_bow(x + r * sc_cos(a), y + r * fm_sin_turns(a), 52, a - 0.12f, 0.24f, 1.4f,
                       160.0f - 60.0f * sc_ease(t));
            }
        }
        break;
    case S_SNAP:                         /* scattered dots fall onto a line; they float off it */
        sc_line(54, 146, 186, 146, 1.2f, 110);
        for (i = 0; i < 8u; i++) {
            a = 22.0f + 56.0f * sc_rnd(i * 5u + 11u);
            b = v > 0.5f ? 1.0f - sc_ease(2.2f * t - 0.5f * sc_rnd(i)) : 0.12f + 0.88f * sc_ease(1.4f * t);
            sc_disc(64.0f + 16.0f * (float)i + 9.0f * b * (sc_rnd(i + 9u) - 0.5f), 140.0f - a * b, 4.2f, 220);
        }
        break;
    case S_MIDI_NOTES:                   /* a ring with gates, and dots leave through them; closed, and they stay in */
    case S_MIDI_CLOCK:                   /* the same with a hand that ticks */
        r = s == S_MIDI_CLOCK ? 36.0f : 28.0f;
        if (s == S_MIDI_CLOCK) {
            a = 0.125f * (float)(sc.ms / (30000u / (uint32_t)set_get(S_TEMPO)) % 8u) - 0.1875f;     /* each half beat */
            sc_line(x, y, x + 21.0f * sc_cos(a), y + 21.0f * fm_sin_turns(a), 1.6f, 220);
        }
        for (i = 0; i < 8u; i++) {
            a = (float)i / 8.0f;
            if (v > 0.5f) {
                sc_bow(x, y, r, a + 0.038f, 0.049f, 1.6f, 200);
                b = 0.7f * t + sc_rnd(i + 17u), b -= fm_floorf(b);
                sc_disc(x + (r + 38.0f * b) * sc_cos(a), y + (r + 38.0f * b) * fm_sin_turns(a), 3.8f - 1.4f * b,
                        230.0f * (1.0f - b * b));
            } else {
                a += 0.04f * t;
                sc_disc(x + (r - 8.0f) * sc_cos(a), y + (r - 8.0f) * fm_sin_turns(a), 2.2f, 130);
            }
        }
        if (v <= 0.5f)
            sc_ring(x, y, r, 1.5f, 200);
        break;
    case S_BLE:                          /* two rings that link; that part and turn away */
        r = sc_mix(46.0f, 20.0f, open), a = 0.09f * (1.0f - open);
        b = r * fm_sin_turns(a), r *= sc_cos(a);
        sc_links(x - r, y - b, x + r, y + b, 30, 1.7f, sc_mix(110.0f, 215.0f, open));
        break;
    case SHOW_PLAY:                      /* a ring that opens into the picture; that closes to a dot */
        if (v > 0.5f) {
            for (i = 0; i < 2u; i++)
                sc_ring(x, y, 28.0f + 112.0f * sc_ease(0.55f * t + 0.18f - 0.11f * (float)i), 1.8f,
                        (i ? 110.0f : 220.0f) * (1.0f - 0.6f * sc_ease(t)));
        } else {
            b = sc_ease(1.5f * t);
            sc_ring(x, y, sc_mix(64.0f, 5.0f, b), 1.7f, 205);
            sc_disc(x, y, 6.0f * b, 215);
        }
        break;
    case SHOW_SAVED:                     /* a ring closes round a dot that comes to rest in it */
        b = sc_ease(1.7f * t - 0.1f);
        sc_bow(x, y, sc_mix(54.0f, 31.0f, b), -0.25f, sc_mix(0.6f, 1.0f, b), 2.0f, 215);
        sc_disc(x, sc_mix(y - 84.0f, y, b), 8, 230);
        break;
    case SHOW_SAVE_FAILED:               /* a ring that twice does not quite close, and trembles */
        a = t < 1.0f ? 0.5f - 0.5f * sc_cos(2.0f * t) : 0.0f, b = 1.6f * fm_sin_turns(9.0f * t) * (t > 1.0f ? 1.0f : a);
        sc_bow(x + b, y, 50, -0.25f + 0.2f - 0.12f * a, 0.6f + 0.24f * a, 2.0f, 200);
        break;
    case SHOW_VOLUME:                    /* a ring as large as the value; what fills it comes a bit later: no flash */
        r = 14.0f + 49.0f * v;
        sc_use.turn = sc_toward(t < 0.05f ? 0.0f : sc_use.turn, r - 3.0f, 0.4f);
        sc_disc(x, y, sc_use.turn, 78);
        sc_ring(x, y, r, 1.7f, 215);
        break;
    case SHOW_LOOKING:                   /* two rings circling each other */
        a = 0.36f * t, r = 38.0f + 5.0f * fm_sin_turns(0.9f * t);
        for (i = 0; i < 2u; i++, a += 0.5f)
            sc_ring(x + r * sc_cos(a), y + r * fm_sin_turns(a), 19, 1.7f, i ? 120.0f : 215.0f);
        break;
    default:                             /* SHOW_LINKED: they meet and link */
        r = sc_mix(44.0f, 16.0f, sc_ease(2.4f * t));
        sc_links(x - 0.8f * r, y + 0.8f * r, x + 0.8f * r, y - 0.8f * r, 29, 1.9f, 220);
        sc_spot(x, y, 22, 1, 150.0f * sc_ease(2.4f * t - 0.9f));
    }
    if (s == SHOW_VOLUME || (s < NSET && SET[s].hi - SET[s].lo > 1)) {       /* the arc: how much of it */
        a = 0.375f + 0.75f * v;
        sc_bow(x, y, 114, 0.375f, 0.75f, 0.9f, 26);
        sc_bow(x, y, 114, 0.375f, fm_maxf(0.75f * v, 0.002f), 1.4f, 150);
        sc_disc(x + 114.0f * sc_cos(a), y + 114.0f * fm_sin_turns(a), 2.8f, 225);
    }
}

static float sc_size(void)               /* HOME: all goes to one dot in the middle and out again: how large it is */
{
    const float t = 1.0f - sc.gather;
    if (sc.gather <= 0.0f)
        return 1.0f;
    return fm_maxf(0.03f, t < 0.3f ? 1.0f - sc_ease(t / 0.3f) : sc_ease((t - 0.36f) / 0.64f));
}
static int sc_logo_on(uint32_t ms)       /* the logo is still up. (Signed: sc.logo can be 1 ahead of ms) */
{
    return sc.logo && (int32_t)(ms - sc.logo) < (int32_t)SC_LOGO_MS;
}
static void scn_show(uint32_t what, float value)
{
    const uint32_t ms = plat_ms();
    const int again = sc_use.what == what && (sc_use.up || sc_use.lit > 0.5f);       /* its shape goes on */
    const int two = what < NSET && SET[what].hi - SET[what].lo == 1;         /* a switch: a layer (shown when its button
                                                                              * goes down too, as it is), or another */
    const int anew = !again || (what >= NSET && what < SHOW_VOLUME) || (two && what > S_DUST && value != sc_use.v);
    if (sc_logo_on(ms))                  /* the logo makes room at once */
        sc.logo = (ms - SC_LOGO_MS) | 1u;
    if (what == SHOW_NEW)                                    /* (again, before it is over: it goes on from there) */
        sc.burst = 1.0f - 0.2f * sc_when(sc.apart);
    if (what == SHOW_HOME)
        sc.gather = 1.0f - 0.3f * sc_when(1.0f - sc_size());
    if (what == S_ENV)
        sc.shown = 1.2f;
    sc_use.gone |= anew && sc_use.lit > (sc_use.up ? 0.4f : 0.1f);           /* (0.4: it was never drawn) */
    if (what == S_ENV || what == SHOW_NEW || what == SHOW_HOME) {            /* their shape is the picture itself */
        sc_use.what = what;
        sc_use.lit = 0.0f;
        sc_use.up = 0;
        return;
    }
    value = fm_clampf(value, 0.0f, 1.0f);
    if (anew)
        sc_use.since = ms;
    if (!again) {
        sc_use.lit = 0.4f;
        sc_use.open = two ? sc_use.was[what] : 0.0f;
        sc_use.turn = (float)(uint32_t)(11.0f * value + 0.5f) / 12.0f - 0.25f;
    } else if (!two && value > sc_use.v) {                   /* a leap upwards, as from MIDI: that comes softly too */
        sc_use.lit = fm_maxf(0.4f, sc_use.lit - 0.6f * (value - sc_use.v));
    }
    sc_use.what = what;
    sc_use.v = value;
    sc_use.ms = ms;
    sc_use.up = 1;
}

/* --------------------------------------------------------------- the logo --- */
/* At boot only. For two seconds its knobs turn a little, a light runs down the bolt and the stars breathe one after the
 * other; then, or as soon as a control is used, it melts into the first picture */
static uint32_t sc_logo_light(uint32_t light, uint32_t part, float y, float t)       /* a facet's light in row y now; */
{                                                                                    /* 0: it stays as it is */
    float u;
    if (part == 1u) {                    /* (each is painted once more when it has come to rest) */
        u = (300.0f * t - 130.0f - y) / 34.0f;
        if (!light || u < -2.6f || u > 2.6f + 9.0f * sc.dt)
            return 0;
        return light + (uint32_t)((SC_LIGHT - (float)light) * 0.75f * fm_exp2f(-u * u));
    }
    u = (t - 0.35f - 0.4f * (float)(part - 2u)) / 0.9f;
    if (u < 0.0f || u > 1.0f + 1.2f * sc.dt)
        return 0;
    u = fm_sin_turns(0.5f * fm_minf(u, 1.0f));
    return (uint32_t)((float)light * (1.0f - 0.6f * u * u) + 0.5f);
}
/* the facets of some of its parts, 4 x 4 samples a pixel. fresh: as they are, over what is there; else what moves, over
 * itself */
static void sc_logo_facets(uint32_t part0, uint32_t part1, int fresh, float t)
{
    const eight_t each = 0x00FF00FF00FF00FFull;
    lcd_sync();
    memset(&sc_out, 0, sizeof sc_out);
    for (uint32_t y = 0; y < SC_W; y++) {
        const int16_t (*p)[2] = LOGO_CORNER;
        uint8_t *px = sc_row((int32_t)y);
        int32_t from = 4 * SC_W, to = 0;                     /* the samples painted */
        for (uint32_t f = 0; f < sizeof LOGO_FACET / sizeof *LOGO_FACET; p += LOGO_FACET[f++].corners) {
            const uint32_t n = LOGO_FACET[f].corners, part = LOGO_FACET[f].part;
            uint32_t light = LOGO_FACET[f].light;
            if (y < LOGO_FACET[f].y0 || y > LOGO_FACET[f].y1 || part < part0 || part > part1)
                continue;
            if (!fresh && !(light = sc_logo_light(light, part, (float)y, t)))
                continue;
            for (uint32_t i = 0; fresh && from > to && i < 4u * 4u * SC_W; i++)
                sc_out.at[i / (4u * SC_W)][i % (4u * SC_W)] = px[i / 4u % SC_W];
            for (uint32_t r = 0; r < 4u; r++) {
                const int32_t at = (int32_t)(y * 16u + 2u + 4u * r);
                int32_t x[8];
                uint32_t i, j, m = 0;
                for (i = 0, j = n - 1u; i < n; j = i++)      /* where its outline crosses this row, left to right */
                    if ((p[i][1] > at) != (p[j][1] > at)) {
                        const int16_t *a = p[i][1] > at ? p[j] : p[i], *b = p[i][1] > at ? p[i] : p[j];
                        int32_t c = (a[0] + (at - a[1]) * (b[0] - a[0]) / (b[1] - a[1]) + 1) >> 2;
                        uint32_t k = m++;
                        for (c = clamp(c, 0, 4 * SC_W); k && x[k - 1u] > c; k--)
                            x[k] = x[k - 1u];
                        x[k] = c;
                    }
                for (i = 0; i + 1u < m; i += 2u) {
                    memset(sc_out.at[r] + x[i], (int)light, (uint32_t)(x[i + 1u] - x[i]));
                    from = x[i] < from ? x[i] : from, to = x[i + 1u] > to ? x[i + 1u] : to;
                }
            }
        }
        for (int32_t i = from >> 3; i < (to + 7) >> 3; i++) {        /* 16 samples make a pixel */
            eight_t a = 0;
            for (uint32_t r = 0; r < 4u; r++) {
                a += (sc_out.two[r][i] & each) + (sc_out.two[r][i] >> 8 & each);
                sc_out.two[r][i] = 0;
            }
            a += a >> 16;
            if ((a & 0xFFFFu) || fresh)
                px[2 * i] = (uint8_t)((a & 0xFFFFu) >> 4);
            if ((a >> 32 & 0xFFFFu) || fresh)
                px[2 * i + 1] = (uint8_t)((a >> 32 & 0xFFFFu) >> 4);
        }
    }
}
static void sc_logo_knobs(uint32_t n, float t)       /* the first n */
{
    const float r = LOGO_KNOB_R / 16.0f, in = r - LOGO_KNOB_RIM / 16.0f, half = LOGO_KNOB_POINTER / 16.0f;
    for (uint32_t i = 0; i < n; i++) {
        const float x = (float)LOGO_KNOB[i].x / 16.0f, y = (float)LOGO_KNOB[i].y / 16.0f;
        const float u = fm_clampf(t / 1.7f - 0.09f * (float)i, 0.0f, 1.0f), way = i == 1u ? -0.09f : 0.09f;
        const float at = LOGO_KNOB[i].at + way * fm_sin_turns(sc_ease(u)) * (1.0f - 0.5f * u);
        const float c = sc_cos(at), s = fm_sin_turns(at);
        for (int32_t py = (int32_t)(y - r) - 1; py <= (int32_t)(y + r) + 1; py++)
            for (int32_t px = (int32_t)(x - r) - 1; px <= (int32_t)(x + r) + 1; px++) {
                const float dx = (float)px + 0.5f - x, dy = (float)py + 0.5f - y, d = fm_sqrtf(dx * dx + dy * dy);
                const float to = (dx * LOGO_LIGHT_X + dy * LOGO_LIGHT_Y) / (d + 0.01f);      /* its rim, to the light */
                const float along = fm_minf(dx * c + dy * s - 1.0f, 0.0f), off = dy * c - dx * s;    /* its pointer */
                float lv = 175.0f + to * (to > 0.0f ? 57.0f : 65.0f) * fm_clampf(d - in + 0.5f, 0.0f, 1.0f);
                lv *= 1.0f - fm_clampf(half + 0.5f - fm_sqrtf(along * along + off * off), 0.0f, 1.0f);
                if (d < r + 0.5f)
                    sc_row(py)[px] = (uint8_t)(lv * fm_minf(r + 0.5f - d, 1.0f));
            }
    }
}

/* --------------------------------------------------------------- the frame --- */
static void scn_splash(void)
{
    sc_light_init();
    sc.zoom = sc.dim = 1.0f;
    sc_logo_facets(0, 0, 1, 0.0f);       /* the case; the knobs; over them the bolt, it hides the fourth; the stars */
    sc_logo_knobs(sizeof LOGO_KNOB / sizeof *LOGO_KNOB, 0.0f);
    sc_logo_facets(1, 9, 1, 0.0f);
    sc.logo = 1;
    sc_send_all();
}
static void scn_init(void)               /* the screen has been wiped: all of it again */
{
    sc_send_all();
    if (sc.logo)
        sc.logo = plat_ms() | 1u;
}
static void sc_picture(uint32_t ms)
{
    const uint32_t fade = ms - sc.faded > 190u ? 1u : ms - sc.faded > 95u ? 2u : 3u;     /* (slow calls: faster) */
    float fall, t;
    uint32_t i;
    sc.dt = fm_minf((float)(ms - sc.ms) / 1000.0f, 0.25f);
    sc.ms = ms;
    sc.n++;
    if (sc_logo_on(ms)) {
        t = fm_maxf((float)(int32_t)(ms - sc.logo), 0.0f) / 1000.0f;
        sc_logo_knobs(3, t);             /* (the fourth shows no pointer: nothing of it moves) */
        sc_logo_facets(1, 9, 0, t);
        sc.faded = ms;
        return;
    }
    sc.grain = 1792;
    i = sc_use.what == SHOW_SAVE_FAILED || sc_use.what == SHOW_LOOKING ? 1900u : SC_SHOWN;
    if (sc_use.up && ms - sc_use.ms > i)
        sc_use.up = 0;
    if (sc.env != (uint32_t)set_get(S_ENV))
        for (sc.env = (uint32_t)set_get(S_ENV), sc.fresh = 0.0f, i = 0; i < LOOPS_MAX; i++)
            sc.loop[i].light = 0.0f;         /* (the music takes other loops with its next beat) */
    sc_follow();
    sc.shown = fm_maxf(0.0f, sc.shown - sc.dt);
    sc.lit = sc_toward(sc.lit, sc.shown > 0.0f ? 1.0f : 0.0f, sc.shown > 0.0f ? 0.4f : 2.0f);
    sc.burst = fm_maxf(0.0f, sc.burst - sc.dt / 2.4f);
    sc.gather = fm_maxf(0.0f, sc.gather - sc.dt / 1.9f);
    t = 1.0f - sc.burst;
    sc.apart = sc_ease(t / 0.2f) * (1.0f - sc_ease((t - 0.2f) / 0.8f));
    sc.zoom = sc_size();
    fall = fm_maxf(fm_exp2f(-25.0f * sc.dt), sc.bright / (sc.bright + 40.0f * sc.dt));       /* no faster: no flash */
    if (sc_use.up) {
        sc.dim = fm_maxf(sc.dim * fall, 0.33f);
        sc_use.open = sc_toward(sc_use.open, sc_use.v > 0.5f ? 1.0f : 0.0f, 0.45f);
    } else {
        sc.dim = sc_toward(sc.dim, 1.0f, sc_use.what == S_ENV ? 0.4f : 1.6f);
    }
    sc.full = sc_use.up || sc_use.gone || sc.zoom < 1.0f || sc.logo || ms - sc.faded > 50u;
    if (sc_use.up && sc.bright < 4.0f)
        sc.logo = 0;
    if (sc_use.gone || (sc_use.up && fade < 3u)) {
        memset(sc_glow, 0, sizeof sc_glow);
        sc.wiped = sc_use.gone;
    } else if (sc_use.up && sc.logo) {   /* the logo makes room for a control: soon, but no flash */
        sc_melt(sc.bright > 9.6f ? 4u : sc.bright > 6.5f ? 3u : 2u);
    } else if (sc_use.up) {
        sc_fall(sc.bright > 7.0f ? 3u : sc.bright > 4.5f ? 2u : 1u);         /* (a bright one gently: no flash) */
    } else if (sc.logo) {                /* it goes in 0.8 s, slowly at first */
        sc_melt(fade + (ms - sc.logo < SC_LOGO_MS + 200u));
        if (ms - sc.logo > SC_LOGO_MS + 800u)
            sc.logo = 0;
    } else if (sc.full) {                /* environment 3 moves more: its light goes faster; not while a shape melts */
        sc_melt(fade - (sc.env == 2u && ms - sc_use.ms > 3500u));
    }
    sc_use.gone = 0;
    if (sc.full) {
        sc.faded = ms;
        memset(sc_hz_to, 0, sizeof sc_hz_to);
    }
    t = (1.0f + sc_mix(0.13f, 0.05f, sc.run) * sc_wave(7300)) * sc.dim;      /* (it breathes) */
    sc.gain = t * sc_mix(0.8f, 1.15f, sc.tone) * sc_mix(0.78f, 1.0f, fm_maxf(sc.run, sc.lit)) * sc.fresh;
    sc.haze = t * sc_mix(0.95f, 1.1f, sc.tone) * sc_mix(1.03f, 1.0f, sc.run);
    t = fm_maxf(sc.near, sc.lit);        /* left alone, it dims a little */
    sc.gain *= sc_mix(0.75f, 1.0f, t), sc.haze *= sc_mix(0.82f, 1.0f, t);
    if (sc.env == 0)
        sc_env1();
    else if (sc.env == 1)
        sc_env2();
    else
        sc_env3();
    for (i = 0; i < SC_HZ * SC_HZ; i++) {                    /* (for a control it goes soon, but it comes slowly) */
        t = fm_minf(sc_hz_to[i], SC_HAZY);
        sc_hz[i] = sc_use.up && t < sc_hz[i] ? fm_maxf(t, sc_hz[i] * fall) : sc_toward(sc_hz[i], t, 1.0f);
    }
    if (sc.zoom < 0.5f)
        sc.gain = 1.0f, sc_disc(120, 120, 4.0f / sc.zoom, 230.0f * (1.0f - 2.0f * sc.zoom));
    sc_use.lit = sc_use.up ? fm_minf(sc_use.lit + 4.0f * sc.dt, 1.0f) : sc_toward(sc_use.lit, 0.0f, 1.2f);
    sc.gain = sc_use.lit, sc.zoom = 1.0f;
    if (sc_use.up)
        sc_shape();
}
static void scn_frame(void)              /* a picture is made in one call and sent in the next; slow calls do both */
{
    uint32_t ms = plat_ms(), slow = ms - sc.call > 24u;
    sc.call = ms;
    for (uint32_t i = 0; i < NSET; i++)
        sc_use.was[i] = (uint8_t)set_get(i);
    if (!sc.drawn && ms - sc.ms >= 28u) {
        sc_picture(ms);
        sc.drawn = 1;
        if (!slow)
            return;
    }
    if (sc.drawn)
        sc_send();
    sc.drawn = 0;
}
