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
| Saved state | What is left is kept by itself: half a second after the last change, and every five seconds while the changes go on. So a music program that saves its project has it |
| The knobs, buttons and keys from a music program | RemoteFM1's own 49 parameters, by the names printed on an FM-1 |
| Settings | Each has a number and, all but BLUETOOTH, a MIDI controller ([SETTINGS.md](SETTINGS.md)) |
| Names on the panel | Live ones on the website, on Android and on the Move: they change while a button is held. iOS and the plugin show the buttons' names, always the same ones, and the knobs' as printed on an FM-1. The ones in `RemoteFM1Metadata.json` are only for a file that RemoteFM1 builds itself |
| A card | `RemoteFM1Metadata.json` and `docs/img/card.png` |
| A skin | None, on purpose: RemoteFM1 shows its own FM-1, orange unless the player picks another colour, with vellomir's names on it |

Not yet: 80 settings as a music program's own parameters (P01 to P80). RemoteFM1 has those only for firmwares built into
it, and an `.rfm1` cannot carry them so far. The numbers in SETTINGS.md are ready for it. The Ableton Move's extras (its
display, its pads' parameters) need more in fm1-base's `.rfm1` first.

## Making a release

A release has two files to play: `vellomir-1.1.0.rfm1` for RemoteFM1 and `vellomir-1.1.0.fwsc` for an FM-1 itself. They
are the same instrument, built from the same code, and change in lockstep, so there is never one without the other
([CLAUDE.md](../CLAUDE.md)). Both are there a second time without the version in their names, for the site's two
download buttons. Beside them are `LICENSES.txt`, which has to go with the `.fwsc` ([LICENSING.md](../LICENSING.md)),
and `firmware.json`, which tells the services that list firmwares what the `.fwsc` is and has (fm1-base,
`docs/FIRMWARE-JSON.md`).

1. Put everything right first, on a branch with a pull request into `main` that stays open for now. The files name their
   commit as their source, and RemoteFM1 reads the card's words and picture from that commit, so all of it is on the
   branch by then. The repository is public, and so is the site (`docs/`): the card links to it, and a screen reader
   gets its words from there (`docs/words`, `app/words.tsv`).
2. On GitHub: Actions, "release", "Run workflow", with that branch and the new version, like 1.1.0. It builds the files
   from the branch's newest commit and runs every test of them, looks into both for the letters that only a test version
   has, then leaves a draft of the release with the files in it. Only the project's own people see a draft. When a step
   fails, publish nothing: put it right and run it again. What goes on the branch after that is not in the draft: when
   it would change the files, run it again too.
3. Try the files as a stranger would. Download the `.rfm1` from the draft and drop it on
   [remotefm1.com](https://remotefm1.com). PLAY, the knobs, the keys, a layer's button held; then load the page again:
   the settings are still there. The same on a phone. Then the `.fwsc`, on an FM-1, with
   [RemoteFM1's installer](https://remotefm1.com/installer/).
4. Publish the draft: under Releases, open it to edit, and press "Publish release". Not as a pre-release, but as the
   latest release: that is the one that the site's download buttons get. This makes the tag, `v1.1.0`, on the commit
   that the files name.
5. Then merge the pull request, with a merge commit, so that the files' commit is on `main` too: with git and not on
   GitHub, which would put the address of whoever is signed in on it ([CLAUDE.md](../CLAUDE.md) has the commands). The
   site goes live with it. Never the other way round: its buttons would ask for files that nobody can get yet. Then look
   at the site, and download both files from it.

Claude does this, all but the fourth step: the owner publishes ([CLAUDE.md](../CLAUDE.md)). And only the owner can try
it on a real FM-1.

A file that is public is never changed. RemoteFM1 does not take another file with the same version, so what is wrong in
1.1.0 is put right in 1.1.1.

    tools/release.sh 1.1.0                      # the same on a computer, up to app/build/release/

A test version ([DESIGN.md](DESIGN.md), Test versions) is no release. It goes straight to the owner, and never on
GitHub, not even as a pre-release.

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
