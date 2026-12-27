/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* The calibration mode: words and numbers on the screen, so that the owner can say which value is right. Only a test
 * version has it (tools/test_version.sh defines TEST_VERSION). In every other build, so in every release, the functions
 * here do nothing and no letter is built in; tools/words.py looks for them in the finished files all the same.
 *
 * HOME together with OCT+ goes a step on, and with OCT- a step back:
 *   off        as a test version starts: it looks and sounds like the real one
 *   the strip  at the bottom: what was turned or pressed last, its number and, in brackets, the one it starts from here
 *   the list   every setting that is not as it starts, and NEW's number, in every environment; and which version this
 *              is. When that is more than one page has room for, the next step on is the next page
 * The words are laid over the pixels on their way to the screen: the picture and the music know nothing of them. */
#ifndef TEST_VERSION
static int cal_button(uint32_t k) { (void)k; return 0; }
static uint32_t cal_words(void) { return 0; }
static void cal_over(uint16_t *px, uint32_t x0, uint32_t y0, uint32_t w) { (void)px; (void)x0; (void)y0; (void)w; }
static void cal_off(void) { }
#else
#define CAL_STRIP 212u                   /* the strip begins here: below the shapes of the controls */
#define CAL_ROWS 17u                     /* so many lines of small letters fit under the list's title, and as many
                                          * beside them; half as many large ones, with nothing beside them */
#define CAL_LINES (2u * CAL_ROWS)
#define CAL_PAGE (CAL_LINES - 1u)        /* lines of the list on a page: the last one there is for the page's number */
#define CAL_LONG 40u                     /* bytes for a line */
/* the letters, "(" to "Z": nine rows each, from the top, a row's five pixels as one digit to the base of 32. They were
 * drawn for this: fm1-base's have a licence of their own */
static const char CAL_LETTERS[] =
    "488ggg884" "g8844488g" "000000000" "0044v4400" "000000000" "0000s0000" "0000000gg" "1122488gg"   /* ( ) * + , - . / */
    "ehjjlpphe" "4ck44444v" "eh11248gv" "eh11611he" "266aaiv22" "vggu111he" "ehgguhhhe" "v12244444"   /* 0 to 7 */
    "ehhaeahhe" "ehhhf11he" "00gg00gg0" "000000000" "000000000" "000000000" "000000000" "000000000"   /* 8 9 : ; < = > ? */
    "000000000" "4aahhvhhh" "uhhhuhhhu" "ehggggghe" "uhhhhhhhu" "vgggugggv" "vgggugggg" "ehggnhhhe"   /* @ A to G */
    "hhhhvhhhh" "s8888888s" "7222222ic" "hikkokkih" "ggggggggv" "hrrllhhhh" "hpplljjhh" "ehhhhhhhe"   /* H to O */
    "uhhhugggg" "ehhhhhlid" "uhhhukiih" "ehgge11he" "v44444444" "hhhhhhhhe" "hhhhaaa44" "hhhhlllaa"   /* P to W */
    "hhaa4aahh" "hhhaa4444" "v11248ggv";                                                              /* X Y Z */
_Static_assert(sizeof CAL_LETTERS == ('Z' - '(' + 1) * 9 + 1, "each letter has nine rows");
_Static_assert(sizeof TEST_VERSION <= 8, "the list's title has room for seven letters of the version");

static struct {
    uint32_t step;                       /* 0 off, 1 the strip, from 2 on the list's pages */
    uint32_t moved;                      /* which of OCT- and OCT+ went down before HOME, and moved the octave */
    int32_t octave;                      /* as it was before that, */
    uint32_t what;                       /* and what was used last, but for that (sc_use) */
    float v;
    uint32_t size;                       /* a letter's pixel is so many of the screen's wide and high */
    char line[2u + CAL_LINES][CAL_LONG]; /* the strip, or the list's title; the list; and one that nobody sees. \1 to
                                          * \3 in a line: how light the rest is: a name, a number, where it starts */
    uint32_t sent[SC_TILES];             /* what was to be read in each row of tiles when it last went to the screen */
} cal PLAT_POOL;
static void cal_off(void) { memset(&cal, 0, sizeof cal); }

static uint32_t cal_bits(char c, uint32_t row)
{
    const char v = c < '(' || c > 'Z' ? '0' : CAL_LETTERS[(uint32_t)(c - '(') * 9u + row];
    return (uint32_t)(v <= '9' ? v - '0' : v - 'a' + 10);
}
static uint32_t cal_wide(char c)         /* as wide as its pixels; a blank has three */
{
    uint32_t all = 0, wide = 5;
    for (uint32_t row = 0; row < 9u; row++)
        all |= cal_bits(c, row);
    while (all && !(all >> (5u - wide) & 1u))
        wide--;
    return all ? wide : 3u;
}
static uint32_t cal_length(const char *t)            /* of a line, with a pixel after each letter */
{
    uint32_t n = 0;
    for (; *t; t++)
        n += *t < 4 ? 0u : cal_wide(*t) + 1u;
    return n;
}

/* ------------------------------------------------------- what is to be read --- */
static void cal_setting(char *t, uint32_t env, uint32_t s)   /* "WEAR 41 (35)" */
{
    char v[12];
    env = SET[s].own ? env : 0u;
    text_cat(t, "\1");
    text_cat(t, SET[s].name);
    text_cat(t, " \2");
    value_text(s, set_v[env][s], v);
    text_cat(t, v);
    text_cat(t, " \3(");
    value_text(s, env_start(env, s), v);
    text_cat(t, v);
    text_cat(t, ")");
}
static void cal_new(char *t, uint32_t env)           /* "NEW 1059754439": by this number its music can be had again */
{
    char v[11], *digit = v + 10;
    *digit = 0;
    for (uint32_t seed = mus_seed(env); seed; seed /= 10u)
        *--digit = (char)('0' + seed % 10u);
    text_cat(t, "\1NEW \2");
    text_cat(t, digit);
}
static void cal_last(char *t)            /* what the last shape on the screen was for */
{
    static const char *const WORD[] = {"PLAY", "NEW", "HOME", "SAVED", "SAVE FAILED", "LEVEL", "BLUETOOTH",
                                       "BLUETOOTH"};         /* (SHOW_PLAY and what follows it: vellomir.h) */
    const uint32_t s = sc_use.what, env = (uint32_t)set_get(S_ENV);
    char v[12];
    if (s < NSET) {
        cal_setting(t, env, s);
    } else if (s == SHOW_NEW) {
        cal_new(t, env);
    } else {
        text_cat(t, "\1");
        text_cat(t, s == SHOW_PLAY && sc_use.v < 0.5f ? "STOP" : WORD[s - SHOW_PLAY]);
        if (s == SHOW_VOLUME) {
            int_text((int32_t)(100.0f * sc_use.v + 0.5f), v);
            text_cat(t, " \2");
            text_cat(t, v);
        }
    }
}
static char *cal_line(uint32_t i)        /* line i of the page, empty; if it is on another one, the line nobody sees */
{
    char *t = cal.line[1u + (i < CAL_LINES ? i : CAL_LINES)];
    *t = 0;
    return t;
}
static uint32_t cal_list(uint32_t page)  /* this page of the list -> how many lines it has in all */
{
    uint32_t n = 0;
    char v[12];
    for (uint32_t e = 0; e <= ENVS; e++) {           /* (the last time round: what is the same everywhere) */
        const uint32_t own = e < ENVS, env = own ? e : 0u;
        int head = 1;
        for (uint32_t s = S_ENV + 1u; s <= NSET; s++) {      /* (NSET: NEW) */
            char *t;
            if (s < NSET ? SET[s].own != own || set_v[env][s] == env_start(env, s) : !own || !mus_seed(env))
                continue;
            if (head || n % CAL_PAGE % CAL_ROWS == 0u) {     /* (again where a column begins, never alone at its end) */
                n += n % CAL_PAGE % CAL_ROWS == CAL_ROWS - 1u || n % CAL_PAGE == CAL_PAGE - 1u;
                t = cal_line(n++ - page * CAL_PAGE);
                text_cat(t, own ? "\2PLACE " : "\2EVERYWHERE");
                value_text(S_ENV, (int32_t)e, v);
                text_cat(t, own ? v : "");
                head = 0;
            }
            t = cal_line(n++ - page * CAL_PAGE);
            if (s < NSET)
                cal_setting(t, env, s);
            else
                cal_new(t, env);
        }
    }
    return n;
}
/* line i of cal.line: where it stands on the screen, and its size */
static void cal_at(uint32_t i, uint32_t *x, uint32_t *y, uint32_t *size)
{
    const uint32_t row = (i - 1u) % CAL_ROWS, column = (i - 1u) / CAL_ROWS;
    *size = i || cal.step < 2u ? cal.size : 2u;
    *x = i ? 6u + 118u * column : 6u;
    *y = i ? 28u + 12u * cal.size * row : cal.step < 2u ? CAL_STRIP + 5u : 3u;
}
/* before a picture goes to the screen: what is to be read now -> the rows of tiles that have to go again for it, and in
 * bit 31 that there is nothing of the picture to be seen */
static uint32_t cal_words(void)
{
    uint32_t again = 0, n = 0, wide = 0, i;
    if (cal.step) {
        memset(cal.line, 0, sizeof cal.line);
        if (cal.step == 1u) {
            cal_last(cal.line[0]);
        } else {
            const uint32_t page = cal.step - 2u;
            char v[12];
            value_text(S_ENV, set_get(S_ENV), v);
            text_cat(cal.line[0], "\2TEST " TEST_VERSION " \1PLACE ");
            text_cat(cal.line[0], v);
            n = cal_list(page);
            if (page && n <= page * CAL_PAGE) {      /* (the list ends before this page: a step on too many, or it has
                                                      * become shorter) */
                cal.step--;
                return cal_words();
            }
            if (n > CAL_PAGE) {                      /* (on the last page too: it is not all there is) */
                char *t = cal_line(CAL_PAGE);
                text_cat(t, "\2PAGE ");
                int_text((int32_t)page + 1, v);
                text_cat(t, v);
                text_cat(t, " OF ");
                int_text((int32_t)((n - 1u) / CAL_PAGE + 1u), v);
                text_cat(t, v);
            } else if (!n) {
                text_cat(cal_line(0), "\1AS IT CAME");
            }
        }
        for (i = cal.step > 1u; i <= CAL_LINES; i++) {
            const uint32_t w = cal_length(cal.line[i]);
            wide = w > wide ? w : wide;
        }
        cal.size = n <= CAL_ROWS / 2u && 2u * wide <= 230u ? 2u : 1u;
    }
    for (uint32_t ty = 0; ty < SC_TILES; ty++) {
        uint32_t h = cal.step > 1u ? 2u : cal.step && 16u * ty + 15u >= CAL_STRIP ? 1u : 0u, x, y, size;
        for (i = 0; h && i <= CAL_LINES; i++) {
            cal_at(i, &x, &y, &size);
            for (const char *t = cal.line[i]; *t && y < 16u * ty + 16u && y + 9u * size > 16u * ty; t++)
                h = (h ^ (uint32_t)*t ^ size << 8 ^ x << 12) * 16777619u;
        }
        again |= (uint32_t)(h != cal.sent[ty]) << ty;
        cal.sent[ty] = h;
    }
    return again | (uint32_t)(cal.step > 1u) << 31;
}
/* eight rows of pixels on their way to the screen, w wide, from x0, y0 on: the words over them */
static void cal_over(uint16_t *px, uint32_t x0, uint32_t y0, uint32_t w)
{
    static const uint8_t LIGHT[4] = {0, 178, 255, 140};
    const uint32_t from = cal.step > 1u ? 0u : CAL_STRIP;
    for (uint32_t at = y0; cal.step && at < y0 + 8u; at++, px += w) {
        if (at < from)
            continue;
        memset(px, 0, 2u * w);
        for (uint32_t i = 0; i <= CAL_LINES; i++) {
            uint32_t x, y, size, light = 1;
            cal_at(i, &x, &y, &size);
            for (const char *t = cal.line[i]; *t && at >= y && at < y + 9u * size; t++) {
                if (*t < 4) {
                    light = (uint32_t)*t;
                    continue;
                }
                const uint32_t bits = cal_bits(*t, (at - y) / size), wide = cal_wide(*t) * size;
                for (uint32_t k = 0; k < wide; k++)
                    if (bits >> (4u - k / size) & 1u && x + k - x0 < w)
                        px[x + k - x0] = sc_colour[LIGHT[light]];
                x += wide + size;
            }
        }
    }
}

/* ------------------------------------------------------------ the buttons --- */
static int cal_button(uint32_t k)        /* a button has gone down: 1 when it is for the mode */
{
    const uint32_t oct = ui.btn & (1u << B_OCTDN | 1u << B_OCTUP);
    if (!oct || (k != B_HOME && k != B_OCTDN && k != B_OCTUP))
        return 0;
    cal.moved &= oct & ~(1u << k);           /* (those that are still down) */
    if (!cal.moved)
        cal.octave = set_get(S_OCTAVE);
    if (!cal.moved || sc_use.what != S_OCTAVE)
        cal.what = sc_use.what, cal.v = sc_use.v;
    if (!(ui.btn >> B_HOME & 1u)) {
        cal.moved |= 1u << k;
        return 0;
    }
    if (cal.moved) {                         /* back, as if it had not. Only that: whatever was used since then stays */
        cal.moved = 0;
        *set_at(S_OCTAVE) = (int8_t)cal.octave;
        to_save(BY_HAND);
        if (sc_use.what == S_OCTAVE)
            sc_use.what = cal.what, sc_use.v = cal.v, sc_use.up = 0;
    }
    if (k == B_OCTUP || (k == B_HOME && oct >> B_OCTUP & 1u))
        cal.step++;                          /* (cal_words knows where the list ends) */
    else
        cal.step -= cal.step > 0u;
    return 1;
}
#endif
