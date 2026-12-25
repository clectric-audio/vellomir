# vellomir

A firmware for the M-VAVE FM-1 by clectric.audio: a fully generative musical instrument. It is built on
[fm1-base](https://github.com/charlesvestal/fm1-base), a git submodule here.

This is the setup only. The screen shows one moving shape; the sound is still the simple test voice of fm1-base's
template, played from the keys. There is no package to install on an FM-1 yet.

![The screen: a white disc on black](docs/img/screen.png)

## Design rules

- No words, letters or numbers on the FM-1's screen. Feedback is shape and movement, and never color alone.
- What is built here are generative environments with made-up names. What inspires one is never written down: not in
  code, comments, file names, commits or docs. Names come from the project's owner.
- Nothing in the firmware is under a licence stricter than MPL-2.0 ([LICENSING.md](LICENSING.md)).

`app/tests/screen_test.py` checks the first rule.

## Build and test

    git clone --recursive https://github.com/clectric-audio/vellomir
    tests/run_tests.sh                          # builds the simulator, the emulator and the .rfm1, and tests them

Or one at a time:

    python3 fm1-base/tools/build.py app --host  # the simulator: app/build/host/vellomir_host SCRIPT OUT_DIR
    python3 fm1-base/tools/build.py app --web   # the browser emulator: app/build/emu/
    python3 fm1-base/tools/build.py app --rfm1  # the file RemoteFM1 runs: app/build/rfm1/
    python3 -m http.server -d app/build         # then open http://localhost:8000/emu/

This needs a C compiler and Python 3.11 or later with Pillow. The last two also need Node and
[Emscripten](https://github.com/emscripten-core/emsdk) (6.0.10 is the version used here).

## What is where

| Path | What |
| --- | --- |
| `app/app.c`, `app/app.h` | The app |
| `app/fm1.toml` | Its build settings |
| `app/words.tsv` | How a screen reader says what the app tells it (over USB, not on the screen) |
| `app/tests/`, `tests/run_tests.sh` | The tests |
| `firmware.json` | A description of the firmware, written by every build |
| `RemoteFM1Metadata.json`, `docs/REMOTEFM1.md` | The card for RemoteFM1's directory, and the plan for supporting it |
| `fm1-base/` | The platform, the simulator, the emulator and the build tools |
