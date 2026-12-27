# Design

vellomir makes slow music that never comes round twice, in three places so far. This is what every part of it has to
serve.

## The rule

If it distracts someone while it plays, or makes them feel they have to bring it back to something they liked, it has
failed. What they do with the knobs, the buttons and the keys has to work, at once and clearly. When they leave it
alone, it has to become part of the room.

The idea is Brian Eno's: music that leaves room for every kind of attention and asks for none, as easy to ignore as it
is good to listen to.

1. **What you set stays set.** It never changes a setting. It strays a little around it, slowly, and comes back.
2. **What you do is heard and seen at once.** A knob within about half a second, a layer or another place within about
   a beat.
3. **When you let go, it melts in.** Within half a minute the lights go down and the picture is quiet again. What you
   played comes round as part of the place, farther away, and softer each time, until it is gone.
4. **Nothing stands out.** No fills, no drops, no flash. When it strays from what you set, it takes ten seconds or more.
5. **It never repeats, and it never leaves.** The loops have different lengths and rarely line up; the harmony keeps
   coming home.
6. **One press brings it back.** HOME goes to the place as you saved it, or as it came. SAVE says: this is home now.
7. **Nothing is lost.** What you leave is kept by itself, half a minute after the last change or as soon as the music
   stops, and is there at the next start, even if the power just went. The music waits for PLAY.

## The screen

- No words, letters or numbers, except in a test version (below). Feedback is shape and movement, and never colour
  alone.
- Orange on black, in one hue: the logo's.
- Each place has its own picture of the music: every loop has a part in it, which lights up when its note sounds.
- A control shows a shape of its own while it is used, then the picture comes back. PLACE, NEW and HOME change the
  picture itself.

## Test versions

Whoever says how something should sound or look, and whoever writes the code, need the same numbers to talk about. So a
test version has a calibration mode (`app/cal.c`): words and numbers on the screen. It starts without them, and is then
like the real one. HOME together with OCT+ goes a step on, HOME together with OCT- a step back. Both have to be down at
once, whichever goes first: HOME alone sets the place back, as it always does. SAVE before that keeps what was tuned.

1. **The strip,** at the bottom of the screen: what was used last, its number, and in brackets the number it starts from
   in this place, as in `WEAR 41 (35)`. The names are those in [SETTINGS.md](SETTINGS.md), and the numbers cover all
   there is. NEW has a number too: the music it gave can be had again by it.
2. **The list:** every setting that is not as it starts, and NEW's number, in every place, and which version this is.
   One photo says it all. When it is longer than the screen, each page says which one it is, as in `PAGE 1 OF 2`, and
   HOME together with OCT+ goes on to the next.

The picture beside the words and the music stay as they are without them. But the two buttons are a touch like any
other: what was left alone is a little louder and lighter again, for half a minute. The words stay up, so wait until
that has passed to see and hear how it is when it is left alone.

What only the code knows is not shown, until it is needed.

    tools/test_version.sh                       # app/build/test/vellomir-test-COMMIT.rfm1 and .fwsc

The commit in the name and in the list's title is what the version was built from. One for the owner is built from a
commit, with nothing changed after it: a `+` at the end stands for changes that nobody could find again.

No release has any of this. The build leaves it out, letters and all, unless it is asked for a test version, and a test
version cannot have a release's number. `tools/release.sh` looks for the letters in both finished files, and stops when
it finds one. A test version goes straight to the owner, and never on GitHub, not even as a pre-release.

## What is never written down

The places have numbers, and no names. What inspires one of them is not written down anywhere: not in code, comments,
file names, commits or documents. (The thanks in CREDITS.md and on the site are for vellomir as a whole.)

## How it is checked

`tests/run_tests.sh` runs all of these.

| Rule | Test |
| --- | --- |
| 1 | `app/tests/controls.txt`: after a minute of music, what the knobs set is as it was left. `tests/music_test.c`: after twenty, every setting |
| 2, 4 | `tests/calm_test.py` records each place left alone and measures how much it moves (`tests/listen.c` has the limits); then with each knob, each layer and a key used, how much that changes soon after |
| 2 | `tests/keys_test.c`: with an FM-1's own scan of the keys, the top seven sound as hard as they are struck |
| 3 | `tests/music_test.c`: the player's notes come back softer each time and go |
| 5 | `tests/music_test.c`: no half minute is like another, every minute is like the whole |
| 6 | `app/tests/controls.txt` |
| 7 | `tests/power_test.c`: somebody plays at random and the power goes, a thousand times, a third of them in the middle of a save. `app/tests/left.txt`: every setting is as it was left, home or not |
| The sound | `tests/calm_test.py`: each place, left alone, is as loud and has the same colour as when its owner approved it, within 0.2 dB |
| The screen | `tests/scene_test.py`: one hue, no flash, no writing, and every control's shape different from the others with the colour taken away |
| Test versions | `tests/cal_test.py`: each word and number, read from the pixels, is what the app has; the picture and the music are the same with them and without; a release has none of them. `tools/words.py`: nor has either finished file |
