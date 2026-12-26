# RemoteFM1

[RemoteFM1](https://remotefm1.com) runs FM-1 firmwares in a browser, on iOS and Android, in music programs and on the
Ableton Move. It runs an `.rfm1` file, which fm1-base builds from the same app as everything else. vellomir is made for
it first.

This page says what vellomir uses of it, how a release is made, and how it gets into RemoteFM1's directory. Checked on
2026-12-25 against [remotefm1format](https://github.com/Quixotic7/remotefm1format) `cf86e47`, RemoteFM1IOS `bb83b0a`,
FM1VST `b76c291`, RemoteFM1FW `88e9a9e` and fm1-base `6701f09`, by reading their documents and source.

## What RemoteFM1 offers, and what vellomir does with it

| Feature | In vellomir |
| --- | --- |
| Notes in | They play the keys, on any channel but 2 to 6 and 10. The music's own notes go out on those: a computer that sends back what it gets would play them twice. With MIDI NOTES off ([SETTINGS.md](SETTINGS.md)) every channel plays. "Keys from MIDI" in RemoteFM1 plays the panel's keys instead |
| Clock and transport in | It follows them: Start, Stop, Continue, Song Position. From about 103 beats a minute it plays at half the speed, from about 206 at a quarter, under about 38.5 at twice. With MIDI CLOCK on it sends its own clock instead and follows no other |
| MIDI out | Every part on a channel of its own ([SETTINGS.md](SETTINGS.md) turns it off; the README has the channels) |
| Saved state | What is left is kept by itself: half a second after the last touch, and every five seconds while the touches go on. So a music program that saves its project has it |
| The knobs, buttons and keys from a music program | RemoteFM1's own 49 parameters, by the names printed on an FM-1 |
| Settings | Each has a number and, all but BLUETOOTH, a MIDI controller ([SETTINGS.md](SETTINGS.md)) |
| Names on the panel | Live ones on the website, on Android and on the Move: they change while a button is held. iOS and the plugin show the buttons' names, always the same ones, and the knobs' as printed on an FM-1. The ones in `RemoteFM1Metadata.json` are only for a file that RemoteFM1 builds itself |
| A card | `RemoteFM1Metadata.json` and `docs/img/card.png` |
| A skin | None, on purpose: RemoteFM1 shows its own FM-1, orange unless the player picks another colour, with vellomir's names on it |

Not yet: 80 settings as a music program's own parameters (P01 to P80). RemoteFM1 has those only for firmwares built into
it, and an `.rfm1` cannot carry them so far. The numbers in SETTINGS.md are ready for it. The Ableton Move's extras (its
display, its pads' parameters) need more in fm1-base's `.rfm1` first.

## Making a release

1. Put everything right first. The file names its commit as its source, and RemoteFM1 reads the card's words and picture
   from that commit. So all of it is on the branch `main` by then. The repository is public, and so is the site
   (`docs/`): the card links to it, and a screen reader gets its words from there (`docs/words`, `app/words.tsv`).
2. On GitHub: Actions, "release", "Run workflow", with the new version, like 1.0.0. It builds the file from the newest
   commit and runs every test of it, then leaves a draft of the release with the file in it. The file is there twice:
   with the version in its name, and as `vellomir.rfm1`, which the site's Download button asks for. Only the project's
   own people see a draft. When a step fails, publish nothing: put it right and run it again.
3. Try that file as a stranger would. Download it from the draft and drop it on [remotefm1.com](https://remotefm1.com).
   PLAY, the knobs, the keys, a layer's button held; then load the page again: the settings are still there. The same on
   a phone.
4. Publish the draft, not as a pre-release, but as the latest release: that is the one that the Download button gets.
   This makes the tag, `v1.0.0`, on the commit that the file names.

A file that is public is never changed. RemoteFM1 does not take another file with the same version, so what is wrong in
1.0.0 is put right in 1.0.1.

    tools/release.sh 1.0.0                      # the same on a computer, up to app/build/release/vellomir-1.0.0.rfm1

## Being listed

1. When the release is public, someone asks for it, once, with the form [Add a firmware to the RemoteFM1
   catalog](https://github.com/Quixotic7/RemoteFM1FW/issues/new?template=add-firmware.yml). It wants the link to the
   release's `.rfm1`, the one with the version; most other answers are in `RemoteFM1Metadata.json`. The card's picture
   goes in as a link, or `docs/img/card.png` is dropped on the description's box. The maintainer tries the file and
   decides.
2. From then on a newer release is taken by itself, every night: one that is not a pre-release, with a tag like `v1.0.1`
   (no beta or test in it) and the same version in the file. When the file does not load and play there, the one before
   it stays.

RemoteFM1 asks for an `.rfm1m` beside the `.rfm1`: the file for the Ableton Move (remotefm1format, docs/RFM1M.md). It
can be left out: for now the Move's catalog makes its own from the `.rfm1`.
