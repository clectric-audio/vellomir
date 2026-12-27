/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal
 * Copyright (C) 2026 clectric.audio */
/* vellomir, started from fm1-base's template.
 * This header is the app's half of the contract with the platform (device/unity.c, host/plat_host.c); what the app's
 * own parts say to each other is in vellomir.h. */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "vellomir"              /* for a screen reader and the computer: never on the screen */
#if defined TEST_VERSION && defined APP_VERSION
#error "a test version has words on its screen (cal.c), so it can never have a release's number"
#endif
#ifndef PLAT_HOST
/* an FM-1 gives every installer this one number, and a release's package has the same (tools/release.sh). The build's
 * own has the version in it: an installer that is told only its first three digits then calls a good install a failed
 * one */
#undef FELUCCA_ID
#define FELUCCA_ID "FM-1_565"
#endif
#define APP_SPLASH                       /* the first screen at boot: app_splash, the logo instead of the name */
#define APP_SYS_TEXT                     /* the platform's own screens: bars instead of words (app.c app_sys_text) */
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz */
#define FM1B_ERASE_SLICED 1              /* SAVE while it plays: the flash is erased in slices, the sound goes on */
#define APP_TOUCH                        /* velocity and pressure from the keys (lib/touch.h) */
#define APP_BTDEV                        /* Bluetooth MIDI devices (lib/btdev.h) */
/* the buttons' names for a host that asks for no live ones (RemoteFM1 on iOS, the plugin); app.c has those */
#define APP_BUTTON_NAMES {"BEAT", "BASS", "PAD", "LOOPS", "VOICE", "DUST", "HOME", "SAVE", "PULSE", "NEW", "PLAY", \
                          "KEEP", "OCT-", "OCT+"}
#define APP_BLE_AT_BOOT (!vellomir_ble_off())   /* Bluetooth at power-on: as the player left it (REC held) */
int vellomir_ble_off(void);

/* the store: the app's objects, the panel calibration (the platform's) and Bluetooth's address and pairing among
 * them, and their flash offsets */
enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_BLE, OBJ_NOBJ };
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xDE000u}

/* the objects a computer may keep as files (fm1.toml companion = true: web/companion, tools/fm1_companion.py): object,
 * kind, what it may do, the file's name. Never OBJ_PANEL (the unit's own) or OBJ_BLE (this FM-1's pairings) */
#define APP_FILE_OBJS {{OBJ_SETTINGS, PLAT_FK_SETTINGS, PLAT_FF_READ | PLAT_FF_WRITE, "settings"}}
int app_file_busy(void);                 /* 1: no file written now (playing) */
void app_file_changed(uint32_t obj);     /* the computer wrote obj: load it again */

/* the settings one by one, for a page or a computer (the same services): settings.h's table, each with its number */
#define APP_PARAMS
#define APP_PARAM_MAX 80
int app_param(uint32_t i, plat_param_t *p);
const char *app_param_group(uint32_t g);
int32_t app_param_get(uint32_t i);
int32_t app_param_set(uint32_t i, int32_t v);

/* the contract: the platform calls these */
void app_init(void);                     /* boot: the engine, then the saved settings (or defaults) */
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);   /* audio interrupt: n stereo frames, 24-bit */
void app_panic(void);                    /* silence now (before an update rewrites the flash) */
#define APP_UPDATE_BEGIN                 /* and before that: */
int app_update_begin(void);              /* the music stopped, what is set saved: 1 while it needs more time */
void app_ui_init(void);                  /* the screen, after the splash */
void app_splash(void);                   /* the splash */
void app_frame(void);                    /* the UI: input and a redraw, about 60 times a second */
void app_input_only(void);               /* between frames: input only */
void app_say(const char *a, const char *b);   /* a short message to a screen reader */

/* the host simulator's checks (host/plat_host.c "expect"): app.c app_expect lists them */
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
#define APP_HOST_REBOOT
void app_host_reboot(void);              /* its "reboot": the RAM forgotten, as an FM-1's */
