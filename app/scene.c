/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* A stand-in for the screen: one disc. */
static void st_disc(float r)
{
    cv_begin(120, 120, C_BLACK);
    for (int32_t y = 0; y < 120; y++)
        for (int32_t x = 0; x < 120; x++)
            if ((float)((x - 60) * (x - 60) + (y - 60) * (y - 60)) < r * r)
                cv_pset(x, y, RGB(236, 120, 64));
    cv_blit(60, 60);
}
static void scn_splash(void) { lcd_fill(0, 0, 240, 240, C_BLACK); st_disc(40.0f); }
static void scn_init(void) {}
static void scn_frame(void) { st_disc(30.0f + 20.0f * (1.0f - mus_view.beat) * mus_view.playing); }
static void scn_show(uint32_t what, float value) { (void)what, (void)value; }
