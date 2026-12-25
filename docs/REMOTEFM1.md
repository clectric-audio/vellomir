# RemoteFM1

vellomir is to support what RemoteFM1 offers and to be listed in its "Get firmware" directory. This is the plan. So
far the `.rfm1` builds and is tested, and the directory card (`RemoteFM1Metadata.json`) is made. Checked on 2026-12-25 against RemoteFM1IOS `bb83b0a`,
FM1VST `b76c291`, RemoteFM1FW `88e9a9e` and fm1-base `6701f09`, by reading their documents and source.

RemoteFM1 runs an `.rfm1` file, which fm1-base builds from the same app: `fm1-base/tools/build.py app --rfm1`.
`app/tests/remote_test.mjs` drives it as RemoteFM1 does: notes in and out, clock in, a saved setting, the screen.

## What it offers, and what the app has to do

| Feature | For an `.rfm1` today | What the app needs |
| --- | --- | --- |
| Notes in | Yes. "Keys from MIDI" in RemoteFM1 can play the panel's keys instead | Done: `midi_in` in `app.c` plays them |
| Clock and transport in | Yes: 24 ticks a beat, Start, Stop, Continue, Song Position | To build: `midi_in` ignores them. One clock in the app, its own or the one it follows |
| MIDI out | Yes, what the app sends to USB | Done for the keys: `TO_USB` must stay among the outs of whatever is sent later |
| Saved state | Yes: the host keeps the app's flash image | Keep everything that must come back in a stored object. What was never saved is not in the image |
| The knobs, buttons and keys from a music app | Yes, as 49 fixed parameters, by their printed names | Nothing |
| 80 settings of the app's own (P01 to P80) | **No.** Only for firmwares built into RemoteFM1; format version 1 carries none | See Settings below |
| Fixed names on the panel's controls | From `RemoteFM1Metadata.json`, when RemoteFM1FW builds the file | Wording to be decided, so none are given |
| Names that change while it plays | Not in the iOS app yet, and fm1-base does not export them | Nothing yet |

## Settings

One table in the app will describe every setting: a number that never changes, its range, its default and a neutral
name. New settings go at the end, and there are 80 at most. Everything else reads that table:

- MIDI controllers in, one a setting. This reaches the app from a music app such as AUM today.
- fm1-base's companion parameters over USB (`APP_PARAMS`; its limit is 64 unless `APP_PARAM_MAX` says 80).
- P01 to P80, if a later `.rfm1` format carries them.

The names never go on the FM-1's screen. Their wording is not decided.

## Being listed

The maintainer of RemoteFM1FW decides which firmwares are listed. It builds from a public repository's release, and
later releases can attach their own `.rfm1`. Neither the release nor the request is made yet.
