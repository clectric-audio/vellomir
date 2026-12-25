# Licensing

vellomir is Copyright (C) 2026 clectric.audio, under MPL-2.0 ([LICENSE](LICENSE)). The files in `app/` started as
fm1-base's template, Copyright (C) 2026 Charles Vestal, MPL-2.0; they keep that notice.

Nothing in the firmware may be under a licence stricter than MPL-2.0. MIT, BSD and Apache-2.0 are fine. GPL code is not.

The licence covers the code and the picture files. It gives no right to use the names clectric.audio and vellomir, or
the logo, as marks (MPL-2.0, section 2.3): a changed version needs a name and a logo of its own.

## What it uses

| Part | Licence | Its notices |
| --- | --- | --- |
| [fm1-base](https://github.com/charlesvestal/fm1-base) (`fm1-base/`) | MPL-2.0 | `fm1-base/LICENSING.md`, `NOTICE`, `CREDITS.md` |
| [felucca-bsp](https://github.com/hugelton/felucca-bsp) (`fm1-base/bsp/`), Copyright (C) 2026 Leo Kuroshita, Hügelton Instruments, and others | MPL-2.0 | `fm1-base/bsp/LICENSE`, `NOTICE` |
| JieLi's Bluetooth libraries and SDK parts, Copyright (c) Zhuhai Jieli Technology Co., Ltd.: only in a build for the FM-1, not made yet | Apache-2.0 | `fm1-base/LICENSES/Apache-2.0.txt` |

Some of fm1-base and felucca-bsp was first published in Felucca under the GPL. Its authors published those files again
under MPL-2.0, and that is how they are used here. Nothing is taken from Felucca itself.

The browser emulator's page, which is not part of the firmware, uses the Barlow fonts under SIL OFL 1.1
(`fm1-base/web/fonts/OFL.txt`). The app draws no text, so it uses none of fm1-base's fonts.

## What stays out

The fm1-base checkout holds two optional parts that must stay off in `app/fm1.toml`. `tests/run_tests.sh` checks it.

- `link = true`: Ableton Link, GPL-3.0-only.
- `ble_stack = "own"`: its radio data was recorded from firmware published in fm1_open.

The emulator's optional voice (fm1-reader's eSpeak NG, GPL-3.0-or-later) is not used either. A separate checkout of
fm1-reader would be needed for it.
