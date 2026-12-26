/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal (the model of the ports and the clock: fm1-base's bsp/tests/input_rate_test.c)
 * Copyright (C) 2026 clectric.audio */
/* app/keys.c with the FM-1's own scan of the panel (fm1_input.h) and the platform's reading of it (lib/touch.c), which
 * the simulators do without: the top seven keys, struck softly and hard in turn at any moment of the scan. Each stroke
 * has to sound once, soon, and as hard as it was. tests/run_tests.sh builds it.
 *
 * Each line: ok or FAIL, what was measured, what it was, what it may be. It ends with 1 if anything failed. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "fm1_time.h"
#include "fm1_gpio.h"
#include "fm1_adc.h"

/* the clock (24 ticks a microsecond), the ports, and the converter: what it reads when it is asked */
static uint32_t now, port[8][16], line;
static uint32_t clock_read(void) { return ++now; }
static uint32_t reading(void);
static void adc_start(uint32_t ch, uint32_t con) { (void)con, line = ch; }
static int adc_done(void) { return 1; }
static uint32_t adc_take(void) { return reading(); }
static void adc_stop(void) {}
#define fm1_ticks clock_read
#define fm1_adc_start adc_start
#define fm1_adc_done adc_done
#define fm1_adc_take adc_take
#define fm1_adc_abort adc_stop
#undef FM1_PR
#define FM1_PR(p, r) (*(now += 2u, &port[(p) & 7u][((r) / 4u) & 15u]))

/* the scan's readings go to the keys as in device/unity.c */
void app_key_sample(uint32_t key, uint32_t v, uint32_t ticks, int driven);
int app_key_drive(uint32_t key);
void app_key_probe(uint32_t key, uint32_t v, uint32_t pressed);
int app_key_led_ok(uint32_t key);
#define KEY_AT(col, row) ((uint32_t)FM1_KEYMAP[row][col] - 14u)
#define IS_KEY(col, row) (FM1_KEYMAP[row][col] >= 14)
#define FM1_INPUT_ANALOG(col, row, v, driven) \
    (IS_KEY(col, row) ? app_key_sample(KEY_AT(col, row), (v), fm1_ticks(), (int)(driven)) : (void)0)
#define FM1_INPUT_DRIVE(col, row) (IS_KEY(col, row) && app_key_drive(KEY_AT(col, row)))
#define FM1_INPUT_PROBE(col, row, v, pressed) \
    (IS_KEY(col, row) ? app_key_probe(KEY_AT(col, row), (v), (pressed)) : (void)0)
#define FM1_INPUT_LED_OK(col, row) (!IS_KEY(col, row) || app_key_led_ok(KEY_AT(col, row)))
#include "fm1_input.h"

/* the platform, as far as lib/touch.c asks for it */
uint32_t plat_ms(void) { return now / 24000u; }
uint32_t plat_keys(void) { return fm1_in.notes; }
static uint32_t plat_remote_keys(void) { return 0; }
uint32_t plat_analog_mask(void) { return 0xFFFFFu; }
void plat_sense(int on) { fm1_an.drive = fm1_an.probe = 1, fm1_an.con = on ? 0x200Fu : 0u; }
#include "touch.h"
#include "touch.c"
#include "keys.c"

static int failed;
static void check(const char *what, double v, double lo, double hi)
{
    int ok = v >= lo && v <= hi;
    printf("%s  %-62s %9.3f  (%g .. %g)\n", ok ? "ok  " : "FAIL", what, v, lo, hi);
    failed |= !ok;
}

/* one key: down from one moment to another, struck so hard that it lifts the line by so much (lib/sense.c) */
static uint32_t key = 20, from, to, lift;
static int closed(void) { return (int32_t)(now - from) >= 0 && (int32_t)(now - to) < 0; }
static uint32_t reading(void)
{
    if (line == FM1_ADC_LED_PA10)
        return 100u + (closed() && KEY_AT(fm1_an.col, 2) == key ? lift : 0u);
    return line == FM1_ADC_MASTER || line == FM1_ADC_BATT ? 512u : 1023u;
}
static void tick(void)                   /* the scan's interrupt, every 100 us */
{
    static uint32_t next;
    uint32_t low = 0;
    now = next += 24u * FM1_TICK_US;
    for (uint32_t row = 1; row < 5u; row++)
        if (KEY_AT(fm1__tick_col, row) == key && closed())
            low |= 1u << (row + 4u);
    port[FM1_PA][FM1_IN / 4u] = ~low;
    port[FM1_PB][FM1_IN / 4u] = ~0u;
    fm1_input_tick();
}

/* 1,400 strokes, soft and hard. The app looks at the keys every 150 us, and not at all while it draws a picture */
static void strokes(uint32_t picture_ms, int wait, double *wrong, double *lost, double *late)
{
    static uint32_t down, look, drawn;
    const uint32_t n = 1400;
    uint32_t heard = 0, off = 0;
    *late = 0.0;
    for (uint32_t i = 0; i < n; i++) {
        const int hard = (int)(i / 7u & 1u);
        key = 20u + i % 7u;
        lift = hard ? 44u : 28u;
        from = now + 24u * (20000u + (uint32_t)rand() % 40000u);
        to = from + 24u * 100000u;
        while ((int32_t)(now - to) < 24 * 40000) {
            tick();
            for (; (int32_t)(now - look) >= 0; look += 24u * 150u) {
                uint32_t keys;
                touch_poll();
                keys = touch_keys();
                keys = wait ? keys_down(keys, down) : keys;
                if (keys & ~down) {
                    const int v = touch_vel(key);
                    heard++;
                    off += hard ? v < 90 : v > 60;       /* (as it is measured: 101 or 127, 35 or 46) */
                    *late = fmax(*late, (double)(int32_t)(now - from) / 24000.0);
                }
                down = keys;
                if (look - drawn >= 24u * 32000u)
                    drawn = look, look += 24000u * picture_ms;
            }
        }
    }
    *wrong = 100.0 * off / heard, *lost = (double)n - heard;
}

int main(void)
{
    double wrong, lost, late;
    uint32_t t;
    memset(port, 0xFF, sizeof port);
    from = to = 0;
    touch_on(1);
    for (uint32_t i = 0; i < 20000u; i++)
        tick();
    strokes(5, 0, &wrong, &lost, &late);
    check("without app/keys.c, strokes as hard as the one before, %", wrong, 5.0, 100.0); /* (else this test is no use) */
    for (uint32_t ms = 5; ms <= 45; ms += 40) {
        printf("      a picture takes %u ms\n", (unsigned)ms);
        strokes(ms, 1, &wrong, &lost, &late);
        check("strokes as hard as the one before, %", wrong, 0.0, 0.0);
        check("strokes not heard, or twice", lost, 0.0, 0.0);
        check("from the contact to the note, ms at most", late, 1.0, ms + 7.0);
    }
    key = 26, from = now, to = now + 24u * 100000u, lift = 0;                /* (between two readings) */
    memset(sn_probe, 0, sizeof sn_probe);
    check("a key without a reading waits", keys_down(1u << 26, 0), 0, 0);
    check("let go meanwhile, it sounds all the same", keys_down(0, 0) == 1u << 26, 1, 1);
    check("and it is let go with the next look", keys_down(0, 1u << 26), 0, 0);
    (void)keys_down(1u << 26, 0);
    for (t = plat_ms(); !keys_down(1u << 26, 0) && plat_ms() - t < 50u;)
        now += 24000u;
    check("one that is never measured waits no longer than, ms", plat_ms() - t, 1, 5);
    check("the other keys never wait", keys_down(0xFFFFFu, 0) == 0xFFFFFu, 1, 1);
    printf(failed ? "FAILED\n" : "all passed\n");
    return failed;
}
