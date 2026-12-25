/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* A stand-in for the beat and the air: nothing yet. */
static void beat_init(void) {}
static void beat_hit(uint32_t at, uint32_t drum, float vel) { (void)at, (void)drum, (void)vel; }
static void beat_render(float *l, float *r, float *far, uint32_t n) { (void)l, (void)r, (void)far, (void)n; }
static void beat_quiet(void) {}
static void air_render(float *l, float *r, uint32_t n) { (void)l, (void)r, (void)n; }
