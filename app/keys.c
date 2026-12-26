/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* vellomir: when a key of the panel counts as down. Part of the unity build, in app.c; lib/touch.c is in scope.
 *
 * How hard the top seven keys (C#5 to G5) are struck is measured every 3.3 ms, so an FM-1 can know that one is down
 * before it knows how hard. The key waits for that, or it would sound as hard as it did the time before. The simulators
 * know both at once; tests/keys_test.c has the FM-1's own scan. */
#define KEY_WAIT_MS 5u                   /* no longer than this: a key on a remote control is never measured */

static uint32_t keys_down(uint32_t held, uint32_t were)    /* of those held now, with those that were down last time */
{
    static uint32_t waits, since[NKEYS];
    const uint32_t now = plat_ms();
    for (uint32_t k = 0; k < NKEYS; k++) {
        const uint32_t bit = 1u << k;
        if (held & ~were & bit && !touch_sensed(k) && !touch_vel_contact(k)) {
            if (!(waits & bit))
                since[k] = now;
            waits |= bit;
            if (now - since[k] < KEY_WAIT_MS) {
                held &= ~bit;
                continue;
            }
        }
        held |= waits & bit;                 /* (let go while it waited: it sounds all the same) */
        waits &= ~bit;
    }
    return held;
}
