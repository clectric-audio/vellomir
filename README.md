![vellomir](docs/img/hero.png)

# vellomir

A firmware for the M-VAVE FM-1 by clectric.audio that turns it into an instrument for slow, generative music: dusty
half-time drums, deep bass, held chords, a far voice, and loops of lengths that never line up twice. Play over it and
what you play stays in the air for a while, softer each time it comes round.

It is made to be left alone. Every knob and button answers at once; let go, and it melts into the room.
[docs/DESIGN.md](docs/DESIGN.md) has the rule behind that, and how it is tested.

It runs in [RemoteFM1](https://remotefm1.com), the FM-1 in a browser, on a phone or in a music program. **This is an
early version, and it is not released yet. There is no package to install on an FM-1.**

## Playing it

Press PLAY. Then turn things, and leave them.

![The three places](docs/img/screens.png)

| On the FM-1 | In RemoteFM1 | What it does |
| --- | --- | --- |
| PLAY | PLAY | Starts and stops, softly |
| PRESETS | PLACE | One of three places. Each keeps its own settings |
| SELECT | TEMPO | 40 to 100 beats a minute |
| ALGORITHM | DRIFT | How far it strays by itself before it comes back |
| KNOB1 | NOTES | How many notes there are |
| KNOB2 | TONE | From dark to light |
| KNOB3 | SPACE | From close to far away |
| KNOB4 | WEAR | From a new record to an old one |
| FX SEL ENV LFO EDIT GLO | BEAT BASS PAD LOOPS VOICE AIR | Each layer, on or off. Held, KNOB1 is its level |
| SEQ | NEW | New loops, bass and beat in the same place |
| The keys | The keys | Play along: they give the nearest note that fits, and what you play comes round every four bars until it is gone |
| REC | KEEP | What you play comes round for good |
| ARP | PULSE | Held keys repeat in time. Held, KNOB1 is the swing |
| OCT-, OCT+ | OCT-, OCT+ | The keys, down or up |
| SAVE | SAVE | This is the place's home now. It is lit while you are away from home |
| HOME | HOME | Back home, in one press. Held for a second and a half: as the place first came. Held with a key: the key is the root. Held, KNOB1 is the level of the keys |

What you leave is kept by itself: it is there again the next time.

**MIDI.** It follows a MIDI clock, start, stop and song position. Notes on any channel play the keys; every setting has
a controller ([docs/SETTINGS.md](docs/SETTINGS.md)). What it plays goes out: the keys on channel 1, bass 2, pad 3, loops
4, voice 5, what comes round of yours 6, beat 10.

**A screen reader** hears what every control does ([fm1-reader](https://github.com/charlesvestal/fm1-reader)). The
screen itself shows no words, letters or numbers.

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
| `app/vellomir.h` | What the app's parts say to each other: start here |
| `app/settings.h` | Every setting, its number, range and controller |
| `app/sound.c`, `app/beat.c` | The instruments, the drums, the room, the mix |
| `app/music.c` | The clock and the composer |
| `app/scene.c`, `app/logo.h` | The screen |
| `app/app.c`, `app/app.h` | Knobs, buttons, keys, lights, MIDI in, saving |
| `app/fm1.toml`, `app/words.tsv` | Build settings; how a screen reader says what the app tells it |
| `app/tests/`, `tests/` | The tests |
| `tools/` | The logo, the pictures, the settings' list, the skin, a release's file |
| `RemoteFM1Metadata.json`, `docs/REMOTEFM1.md` | How RemoteFM1 shows it |
| `fm1-base/` | The platform, the simulator, the emulator and the build tools: a git submodule |

## Thanks and licences

vellomir is inspired by Brian Eno and David Bowie, with thanks. It is built on
[fm1-base](https://github.com/charlesvestal/fm1-base) by Charles Vestal and
[felucca-bsp](https://github.com/hugelton/felucca-bsp) by Leo Kuroshita ([CREDITS.md](CREDITS.md)).

It is under MPL-2.0, and so is everything it uses, or something less strict ([LICENSING.md](LICENSING.md)).
