# Licensing

vellomir is Copyright (C) 2026 clectric.audio, under MPL-2.0 ([LICENSE](LICENSE)). `app/app.c`, `app/app.h` and
`app/fm1.toml` started as fm1-base's template, and `app/tests/remote_test.mjs` and `tests/keys_test.c` follow two of
its tests: Copyright (C) 2026 Charles Vestal, MPL-2.0. A few lines of `app/tests/companion_test.py` follow another:
Copyright (C) 2026 Henri David, MPL-2.0. The code files keep these notices.

Nothing in the firmware may be under a licence stricter than MPL-2.0. MIT, BSD and Apache-2.0 are fine. GPL code is not.

The licence covers the code and the picture files. It gives no right to use the names clectric.audio and vellomir, or
the logo, as marks (MPL-2.0, section 2.3): a changed version needs a name and a logo of its own.

## What it uses

| Part | Licence | Its notices |
| --- | --- | --- |
| [fm1-base](https://github.com/charlesvestal/fm1-base) (`fm1-base/`), Copyright (C) 2026 the fm1-base contributors | MPL-2.0 | `fm1-base/LICENSING.md`, `NOTICE`, `CREDITS.md` |
| [Emscripten](https://emscripten.org)'s run-time library, with [musl](https://musl.libc.org): in the `.rfm1` and the browser emulator | MIT; a few functions are in the public domain or LLVM's, Apache-2.0 with its exception, and ask for no notice | in Emscripten: `LICENSE`, `system/lib/libc/musl/COPYRIGHT` |
| [felucca-bsp](https://github.com/hugelton/felucca-bsp) (`fm1-base/bsp/`), Copyright (C) 2026 Leo Kuroshita, Hügelton Instruments, and others: only in a package for the FM-1 | MPL-2.0 | `fm1-base/bsp/LICENSE`, `NOTICE` |
| Three files of JieLi's [AC79 SDK](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK) (`uboot.boot`, `cfg_tool.bin`, `eq_cfg_hw.bin`), Copyright (c) Zhuhai Jieli Technology Co., Ltd.: only in a package for the FM-1 too | Apache-2.0 | `fm1-base/LICENSES/Apache-2.0.txt` |

The `.rfm1` has the text of every licence it needs in it, with this page and the credits. A package for the FM-1 has
none of them in it. A release has them beside it, in `LICENSES.txt`: this page, the credits, `LICENSE`,
`fm1-base/bsp/NOTICE`, `fm1-base/LICENSES/Apache-2.0.txt` and where the source is. Whoever passes a package on adds
them too.

Some of fm1-base and felucca-bsp was first published under the GPL, in Felucca and in other firmwares for the FM-1.
The two projects have it under MPL-2.0 from its authors, and that is how it is used here: `fm1-base/LICENSING.md` and
`fm1-base/bsp/NOTICE` say what came from where. Nothing is taken from Felucca itself, or from those other firmwares.

The browser emulator's page, which is not part of the firmware, uses the Barlow fonts under SIL OFL 1.1
(`fm1-base/web/fonts/OFL.txt`). The build puts that licence beside it, but no other: a site that shows the emulator has
to add those of vellomir, fm1-base, Emscripten and musl, and a link to the source. The app draws no text, and the
letters that a test version has (`app/cal.c`) were drawn for it, so it uses none of fm1-base's fonts.

## What stays out

Three of fm1-base's settings must stay off in `app/fm1.toml`, because of what they bring in. `tests/run_tests.sh` checks
that they are.

- `link = true`: Ableton Link, GPL-3.0-only.
- `ble_stack = "own"`: fm1-base's own Bluetooth, whose radio data was recorded from firmware published in fm1_open.
- `ble = true`: JieLi's Bluetooth libraries, out of the whole AC79 SDK (fm1-base does not have them). The SDK says
  Apache-2.0 for them too, but one of them, `btstack.a`, looks like BlueKitchen's BTstack, whose own licence allows no
  commercial use. Bluetooth can go in once that is clear.

The emulator's optional voice (fm1-reader's eSpeak NG, GPL-3.0-or-later) is not used either. A separate checkout of
fm1-reader would be needed for it.
