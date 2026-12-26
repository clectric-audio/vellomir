/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* vellomir: how hard a key of the panel has just been struck, for its note (app.c) and its light (scene.c). Part of the
 * unity build, in app.c; lib/touch.c is in scope.
 *
 * The top seven keys (C#5 to G5) are measured every 3.3 ms, so an FM-1 can know that one is down before it knows how
 * hard it was struck, and lib/touch.c then still has the time before. It is waited for here: the note comes a little
 * later, with its own strength. tests/keys_test.c has the FM-1's own scan. */
#define KEY_WAIT_MS 7u                   /* no longer than this: a key on a remote control is never measured */

static uint32_t key_vel(uint32_t k)      /* 1 to 127 */
{
#ifndef PLAT_HOST                        /* (the simulators know both at once, and their clock stands still in here) */
    const uint32_t t = plat_ms();
    /* (an interrupt brings it. 0: not yet; 1: the contact bounced and was open just then, the next one is right) */
    while (!touch_sensed(k) && touch_vel_contact(k) < 2u && plat_keys() >> k & 1u && plat_ms() - t < KEY_WAIT_MS)
        MU_FENCE();
#endif
    return touch_vel(k);
}
