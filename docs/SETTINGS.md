# Settings

Every setting vellomir has. Made from `app/settings.h` by `tools/settings_doc.py`: change it there.

A setting's number and its MIDI controller never change. New ones go at the end, 80 at most. RemoteFM1 prints the
short names round the screen, and a screen reader says them. On the screen itself they are only in a test version
([DESIGN.md](DESIGN.md)).

A controller's 0 to 127 covers the setting's whole range, on any MIDI channel. Program changes 0 to 2 choose the place.

Where the table says "held + KNOB1", KNOB2, KNOB3 and KNOB4 do the same.

| | Name | What it does | On the FM-1 | Range | Starts at | Controller |
| --: | --- | --- | --- | --- | --- | --: |
| 1 | PLACE | Which place plays \* | PRESETS | 1 to 3 | 1 | 20 |
| 2 | TEMPO | Beats a minute | SELECT | 40 to 100 | 64, 74, 68 | 21 |
| 3 | DRIFT | How far it strays by itself before it comes back | ALGORITHM | 0 to 100 | 40 | 22 |
| 4 | NOTES | How many notes there are, in every layer | KNOB1 | 0 to 100 | 40, 50, 45 | 16 |
| 5 | TONE | From dark to light | KNOB2 | 0 to 100 | 50, 55, 50 | 17 |
| 6 | SPACE | From close to far away: the room and the echo | KNOB3 | 0 to 100 | 60, 50, 65 | 18 |
| 7 | WEAR | From a new record to an old one | KNOB4 | 0 to 100 | 35, 25, 50 | 19 |
| 8 | ROOT | The key it is in \* | HOME held + a key | C to B | D | 23 |
| 9 | BEAT | The drums | FX | off, on | on | 102 |
| 10 | BASS | The bass | SEL | off, on | on | 103 |
| 11 | PAD | The held chords | ENV | off, on | on | 104 |
| 12 | LOOPS | The loops, each of another length | LFO | off, on | on | 105 |
| 13 | VOICE | The far voice | EDIT | off, on | on | 106 |
| 14 | DUST | The record's surface, and what is outside | GLO | off, on | on | 107 |
| 15 | BEAT LEVEL | How loud the drums are: 70 is as the place has them | FX held + KNOB1 | 0 to 100 | 70 | 108 |
| 16 | BASS LEVEL | The same for the bass | SEL held + KNOB1 | 0 to 100 | 70 | 109 |
| 17 | PAD LEVEL | For the held chords | ENV held + KNOB1 | 0 to 100 | 70 | 110 |
| 18 | LOOPS LEVEL | For the loops | LFO held + KNOB1 | 0 to 100 | 70 | 111 |
| 19 | VOICE LEVEL | For the far voice | EDIT held + KNOB1 | 0 to 100 | 70 | 112 |
| 20 | DUST LEVEL | For the dust | GLO held + KNOB1 | 0 to 100 | 70 | 113 |
| 21 | SWING | Pairs of notes from even to long and short | ARP held + KNOB1 | 0 to 100 | 40, 30, 60 | 24 |
| 22 | KEYS LEVEL | How loud the keys are \* | HOME held + KNOB1 | 0 to 100 | 70 | 114 |
| 23 | OCTAVE | The panel's keys, down or up \* | OCT-, OCT+ | -2 to 2 | 0 | 115 |
| 24 | PULSE | Held keys repeat in time \* | ARP | off, on | off | 116 |
| 25 | KEEP | The notes you play come round for good, not fading \* | REC | off, on | off | 117 |
| 26 | SNAP | The panel's keys play the nearest note that fits \* | MIDI only | off, on | on | 118 |
| 27 | MIDI NOTES | What plays goes out as MIDI notes \* | MIDI only | off, on | on | 25 |
| 28 | MIDI CLOCK | Its own clock goes out, and it follows no other \* | MIDI only | off, on | off | 26 |
| 29 | BLUETOOTH | Bluetooth MIDI, on an FM-1, once it is built in \* | REC held | off, on | on | none |

Each place keeps its own, except the settings marked \*, which are the same everywhere. Where a place starts
differently from the others, the three values are those of places 1, 2 and 3.
