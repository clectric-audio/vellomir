![vellomir](docs/img/hero.png)

# vellomir

A firmware by clectric.audio for the M-VAVE FM-1, a small groovebox. It turns the FM-1 into an instrument for slow,
generative music, which plays by itself: dusty half-time drums, deep bass, held chords, a far voice, and loops of
different lengths that rarely line up. Play over it and what you play stays in the air for a while, softer each time it
comes round.

It is made to be left alone. Every knob and button answers at once; let go, and it melts into the room.
[docs/DESIGN.md](docs/DESIGN.md) has the rule behind that, and how it is tested.

**To hear it,** press PLAY on [vellomir.clectric.audio](https://vellomir.clectric.audio).

**To put it on an FM-1,** download `vellomir.fwsc` there, or from the
[newest release](https://github.com/clectric-audio/vellomir/releases/latest), and put it on with
[RemoteFM1's installer](https://remotefm1.com/installer/): at the bottom of that page, under "Install a package file
from here". That page does not know vellomir, and at first refuses to put anything over it. For the way back to
RemoteFM1, or for the next version, press "Install RemoteFM1" once and tick the box that appears. Then press it again
to go back, or install the new file as before.

**To play it without an FM-1,** download `vellomir.rfm1`, drop it on [remotefm1.com](https://remotefm1.com) and press
PLAY. RemoteFM1 is the FM-1 in a browser, on a phone or in a music program.

## Playing it

Press PLAY. Then turn things, and leave them.

![The three places](docs/img/screens.png)

| On the FM-1 | In RemoteFM1 | What it does |
| --- | --- | --- |
| PLAY | PLAY | Starts and stops, softly |
| MASTER | LEVEL | How loud it is |
| PRESETS | PLACE | One of three places. Every click takes you to the next, round and round. Each keeps its own settings |
| SELECT | TEMPO | 40 to 100 beats a minute |
| ALGORITHM | DRIFT | How far it strays by itself before it comes back |
| KNOB1 | NOTES | How many notes there are |
| KNOB2 | TONE | From dark to light |
| KNOB3 | SPACE | From close to far away |
| KNOB4 | WEAR | From a new record to an old one |
| FX SEL ENV LFO EDIT GLO | BEAT BASS PAD LOOPS VOICE DUST | Each layer, on or off. Held, KNOB1 is its level |
| SEQ | NEW | New loops, bass and beat in the same place |
| The keys | The keys | Play along: they give the nearest note that fits. While the music plays, your notes come round every four bars, softer each time, until they are gone |
| REC | KEEP | Your notes come round for good, the last 24 of them. HOME lets them go |
| ARP | PULSE | Held keys repeat in time. Held, KNOB1 is the swing |
| OCT-, OCT+ | OCT-, OCT+ | The keys, an octave down or up |
| SAVE | SAVE | This is the place's home now. It is lit while you are away from home |
| HOME | HOME | Back home, in one press. Held for a second and a half: as the place first came. Held while you press a key: that note is the root of the music. Held, KNOB1 is the level of the keys |

"Held" means that you keep the button down; KNOB2, KNOB3 and KNOB4 then do the same as KNOB1. With a mouse, a right
click keeps it down until you click it again (on the emulator's page and in RemoteFM1's plugin).

While you use the controls, the buttons that are on are lit, and the keys that fit the music glow. Left alone, the
lights go down.

What you leave is kept by itself: half a minute after the last change (in RemoteFM1 about two seconds), or as soon as the
music stops. The next time it is all there again, even if the power just went: the same place, every knob as you left it,
and the notes that KEEP holds. As soon as you touch something, SAVE is lit again if you are away from home. The music
waits for PLAY.

**MIDI.** It follows a MIDI clock, start, stop and song position; above 103 beats a minute, at half the speed. What it
plays goes out: the keys on channel 1, bass 2, pad 3, loops 4, voice 5, what comes round of yours 6, beat 10. Notes sent
to it, on channel 1 or any channel that the music does not use, sound like the keys, but are not moved to a note that
fits. A pedal, pressure and the modulation wheel work too. Every setting but BLUETOOTH has a controller:
[docs/SETTINGS.md](docs/SETTINGS.md).

**A screen reader** hears what every button and every knob but MASTER does
([fm1-reader](https://github.com/charlesvestal/fm1-reader)): on the emulator's page and, in RemoteFM1, on the Ableton
Move so far. The screen itself shows no words, letters or numbers.

## Build and test

    git clone --recursive https://github.com/clectric-audio/vellomir
    cd vellomir
    tests/run_tests.sh                          # builds the simulator, the emulator and the .rfm1, and tests them

Or one at a time:

    python3 fm1-base/tools/build.py app --host  # the simulator: app/build/host/vellomir_host SCRIPT OUT_DIR
    python3 fm1-base/tools/build.py app --web   # the browser emulator: app/build/emu/
    python3 fm1-base/tools/build.py app --rfm1  # the file RemoteFM1 runs: app/build/rfm1/
    python3 -m http.server -d app/build         # then open http://localhost:8000/emu/

This needs a C compiler, Python 3.11 or later with Pillow 11.2.1 or later, and FriBiDi (on Debian and Ubuntu:
`libfribidi0`). The emulator and the `.rfm1` also need Node 22.7 or later and
[Emscripten](https://github.com/emscripten-core/emsdk) (6.0.10 is the version used here); without them the tests leave
these two out, and say so.

On the emulator's page, press "Switch on" first. To play the `.rfm1`, drop it on the page of
[remotefm1.com](https://remotefm1.com).

The package for an FM-1 itself is built on Linux (x86-64), with JieLi's compiler and three files of its SDK. The first
line gets them: about 30 MB to download, 170 MB on the disk. Once they are there, the tests build the package too:

    fm1-base/tools/setup_toolchain.sh --only jieli,ac79-sdk
    python3 fm1-base/tools/build.py app         # the package: app/build/vellomir.fwsc

Both files as a test version, whose screen can show words and numbers while something is being tuned. No release has
that ([docs/DESIGN.md](docs/DESIGN.md), Test versions):

    tools/test_version.sh                       # app/build/test/

For a package that you built yourself, RemoteFM1's installer ends with "installed, but the device reports FM-1_565". It
is installed. Bluetooth is not in it, for now: [LICENSING.md](LICENSING.md) says why.

## What is where

| Path | What |
| --- | --- |
| `app/vellomir.h` | What the app's parts say to each other: start here |
| `app/settings.h` | Every setting, its number, range and controller |
| `app/sound.c`, `app/beat.c` | The instruments, the drums, the room, the mix |
| `app/music.c` | The clock and the composer |
| `app/scene.c`, `app/logo.h` | The screen |
| `app/cal.c` | Words and numbers on it, in a test version only |
| `app/app.c`, `app/keys.c`, `app/app.h` | Knobs, buttons, keys, lights, MIDI in, saving |
| `app/fm1.toml`, `app/words.tsv` | Build settings (the build makes `firmware.json` from them); how a screen reader says what the app tells it |
| `app/tests/`, `tests/` | The tests |
| `tools/` | The logo, the pictures, the settings' list, the site's pictures and film, the files of a test version and of a release |
| `docs/index.html`, `docs/controls/`, `docs/site/`, `docs/words/` | The site, and a screen reader's words for every version |
| `RemoteFM1Metadata.json`, `docs/REMOTEFM1.md` | How RemoteFM1 shows it |
| `fm1-base/` | The platform, the simulator, the emulator and the build tools: a git submodule |

## Thanks and licences

vellomir is inspired by David Bowie, Brian Eno, and the Bristol Sound. It is built on
[fm1-base](https://github.com/charlesvestal/fm1-base) by Charles Vestal and
[felucca-bsp](https://github.com/hugelton/felucca-bsp) by Leo Kuroshita ([CREDITS.md](CREDITS.md)). The FM-1 is
made by M-VAVE; vellomir is not one of its products.

vellomir is under MPL-2.0. Everything else in it is under MPL-2.0 too, or under a less strict licence
([LICENSING.md](LICENSING.md)).
