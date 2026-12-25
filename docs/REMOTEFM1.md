# RemoteFM1

[RemoteFM1](https://remotefm1.com) runs FM-1 firmwares in a browser, on iOS and Android, in music programs and on the
Ableton Move. It runs an `.rfm1` file, which fm1-base builds from the same app as everything else. vellomir is made for
it first.

This page says what vellomir uses of it, and how it gets into its directory. Checked on 2026-12-25 against
[remotefm1format](https://github.com/Quixotic7/remotefm1format), RemoteFM1IOS `bb83b0a`, FM1VST `b76c291`, RemoteFM1FW
`88e9a9e` and fm1-base `6701f09`, by reading their documents and source.

## What RemoteFM1 offers, and what vellomir does with it

| Feature | In vellomir |
| --- | --- |
| Notes in | They play the keys. "Keys from MIDI" in RemoteFM1 plays the panel's keys instead |
| Clock and transport in | It follows them: Start, Stop, Continue, Song Position |
| MIDI out | Every part on a channel of its own ([SETTINGS.md](SETTINGS.md) turns it off; the README has the channels) |
| Saved state | What is left is kept by itself a few seconds after the last touch, so a music program that saves its project has it |
| The knobs, buttons and keys from a music program | RemoteFM1's own 49 parameters, by the names printed on an FM-1 |
| Settings | Each has a number and a MIDI controller ([SETTINGS.md](SETTINGS.md)) |
| Names on the panel | Live ones: they change while a button is held. The same names in `RemoteFM1Metadata.json` |
| A card and a skin | `RemoteFM1Metadata.json`, `docs/img/card.png` and the skin's pictures |

Not yet: 80 settings as a music program's own parameters (P01 to P80). RemoteFM1 has those only for firmwares built into
it, and an `.rfm1` cannot carry them so far. The numbers in SETTINGS.md are ready for it. The Ableton Move's extras (its
display, its pads' parameters) need more in fm1-base's `.rfm1` first.

## Making the file

    tools/release.sh 0.1.0                      # app/build/release/vellomir-0.1.0.rfm1: built, tested, its skin in it

It has to be made from a commit that is public by then: the file names it as its source. When a release is published on
GitHub, `.github/workflows/release.yml` makes the same file from the release's commit and attaches it.

## Being listed

1. The repository is public, and a release on GitHub has the `.rfm1`: a tag like `v0.1.0` (no beta or test in it), the
   same version in the file.
2. Someone asks for it, once, with the form [Add a firmware to the RemoteFM1
   catalog](https://github.com/Quixotic7/RemoteFM1FW/issues/new?template=add-firmware.yml). The maintainer tries it and
   decides.
3. From then on a newer release is picked up by itself, every night.

None of this has been done yet.
