/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal (the model of the ports and the clock: fm1-base's bsp/tests/input_rate_test.c)
 * Copyright (C) 2026 clectric.audio */
/* app/keys.c with the FM-1's own scan of the panel (fm1_input.h) and the platform's reading of it (lib/touch.c), which
 * the simulators do without: the top seven keys, struck softly and hard in turn at any moment of the scan. Each stroke
 * has to be heard once, soon, and as hard as it was. tests/run_tests.sh builds it.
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
static uint32_t scans;
uint32_t plat_ms(void) { return scans * FM1_TICK_US / 1000u; }
uint32_t plat_keys(void) { return fm1_in.notes; }
static uint32_t plat_remote_keys(void) { return 0; }
uint32_t plat_analog_mask(void) { return 0xFFFFFu; }
void plat_sense(int on) { fm1_an.drive = fm1_an.probe = 1, fm1_an.con = on ? 0x200Fu : 0u; }
#include "touch.h"
#include "touch.c"
static void tick(void);
#define MU_FENCE() tick()                /* (music.c has its own: here the interrupts come while the app waits) */
#include "keys.c"

static int failed;
static void check(const char *what, double v, double lo, double hi)
{
    int ok = v >= lo && v <= hi;
    printf("%s  %-62s %9.3f  (%g .. %g)\n", ok ? "ok  " : "FAIL", what, v, lo, hi);
    failed |= !ok;
}

/* one key: down from one moment to another, struck so hard that it lifts the line by so much (lib/sense.c); its contact
 * may bounce: open again for a moment, soon after */
static uint32_t key = 20, from, to, lift, open_at, open_for;
static int closed(void)
{
    return (int32_t)(now - from) >= 0 && (int32_t)(now - to) < 0 && now - open_at >= open_for;
}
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
    now = next += 24u * FM1_TICK_US, scans++;
    for (uint32_t row = 1; row < 5u; row++)
        if (KEY_AT(fm1__tick_col, row) == key && closed())
            low |= 1u << (row + 4u);
    port[FM1_PA][FM1_IN / 4u] = ~low;
    port[FM1_PB][FM1_IN / 4u] = ~0u;
    fm1_input_tick();
}

/* 1,400 strokes of so many ms, soft and hard in turn. The app looks at the keys every 150 us, but not while it draws a
 * picture. Counted: those that sounded as hard as the time before, those not heard, or twice, and how late, in ms */
static void strokes(int wait, int bounce, uint32_t stroke_ms, uint32_t picture_ms,
                    double *wrong, double *lost, double *late)
{
    const uint32_t n = 1400;
    uint32_t heard = 0, off = 0, down = touch_keys(), look = now, drawn = now;
    *late = 0.0;
    for (uint32_t i = 0; i < n; i++) {
        const int hard = (int)(i / 7u & 1u);
        key = 20u + i % 7u;
        lift = hard ? 44u : 28u;
        from = now + 24u * (20000u + (uint32_t)rand() % 40000u);
        to = from + 24000u * stroke_ms;
        open_at = from + 24u * ((uint32_t)rand() % 3000u);
        open_for = bounce ? 24u * (100u + (uint32_t)rand() % 400u) : 0u;
        while ((int32_t)(now - to) < 24 * 80000) {
            uint32_t keys;
            tick();
            if ((int32_t)(now - look) < 0)
                continue;
            touch_poll();
            keys = touch_keys();
            if (keys & ~down) {
                const uint32_t v = wait ? key_vel(key) : touch_vel(key);
                heard++;
                off += hard ? v < 60u : v > 60u;                             /* (as measured: 73 to 127, 26 to 46) */
                *late = fmax(*late, (double)(int32_t)(now - from) / 24000.0);
            }
            down = keys;
            look = now + 24u * 150u;
            if (now - drawn >= 24u * 32000u)
                drawn = now, look += 24000u * picture_ms;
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
    strokes(0, 0, 100, 5, &wrong, &lost, &late);
    check("without key_vel, strokes as hard as the time before, %", wrong, 5.0, 100.0); /* (else this shows nothing) */
    printf("      strokes of 100 ms, pictures of 5 ms\n");
    strokes(1, 0, 100, 5, &wrong, &lost, &late);
    check("strokes as hard as the time before, %", wrong, 0.0, 0.0);
    check("strokes not heard, or heard twice", lost, 0.0, 0.0);
    check("from the contact to the note, ms at most", late, 1.0, 10.0);
    printf("      taps of 25 ms, pictures of 20 ms\n");
    strokes(1, 0, 25, 20, &wrong, &lost, &late);
    check("strokes as hard as the time before, %", wrong, 0.0, 0.0);
    check("strokes not heard, or heard twice", lost, 0.0, 0.0);
    check("from the contact to the note, ms at most", late, 1.0, 25.0);
    printf("      taps of 40 ms, pictures of 45 ms, the longest there are\n");
    strokes(1, 0, 40, 45, &wrong, &lost, &late);
    check("strokes as hard as the time before (let go when it looks), %", wrong, 0.0, 15.0);
    check("strokes not heard, or heard twice", lost, 0.0, 0.0);
    check("from the contact to the note, ms at most", late, 1.0, 52.0);
    printf("      strokes of 100 ms whose contact bounces once, for 0.1 to 0.5 ms\n");
    strokes(1, 1, 100, 5, &wrong, &lost, &late);
    check("strokes as hard as the time before, or hardly heard, %", wrong, 0.0, 0.0);
    check("strokes not heard, or heard twice", lost, 0.0, 0.0);
    check("from the contact to the note, ms at most", late, 1.0, 14.0);
    memset(sn_probe, 0, sizeof sn_probe);
    open_for = 0;
    key = 26, lift = 0, from = now, to = now + 24000u * 500u;                /* down, and never measured */
    fm1_an.probe = 0;
    while (!(plat_keys() >> key & 1u))
        tick();
    t = plat_ms();
    (void)key_vel(key);
    check("a key that is never measured waits no longer than, ms", plat_ms() - t, 1, 7);
    key = 3, from = now, to = now + 24000u * 500u;                           /* and one that is not of the seven */
    while (!(plat_keys() >> key & 1u))
        tick();
    t = now;
    check("the other keys are as hard as the platform says", key_vel(key), touch_vel(key), touch_vel(key));
    check("and do not wait", now - t, 0, 100);
    printf(failed ? "FAILED\n" : "all passed\n");
    return failed;
}
