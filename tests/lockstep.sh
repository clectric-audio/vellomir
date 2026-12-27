#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
# vellomir.rfm1 and vellomir.fwsc are the same instrument, and change in lockstep (CLAUDE.md). This fails when the app's
# code tells them apart in a place that is not listed here. A new place is listed only when the player hears, sees and
# can do the same with both.
cd "$(dirname "$0")/.." || exit 1
listed=$(sed 's/ *|.*//' <<'LIST' | sort
app/app.c #ifdef PLAT_RFM1    | how soon what is set is saved: an FM-1's flash wears, RemoteFM1 has none
app/app.c #ifdef PLAT_RFM1    | the names that RemoteFM1 shows round the screen: on an FM-1 they are printed
app/app.c #ifdef PLAT_HOST    | what the tests ask the simulator
app/app.h #if defined TEST_VERSION && defined APP_VERSION | a test version is never a release, whichever file it is
app/app.h #ifndef PLAT_HOST   | the number that an FM-1 gives an installer
app/cal.c #ifndef TEST_VERSION | the calibration mode: in both files of a test version, in neither of a release
app/keys.c #ifndef PLAT_HOST  | how hard a key is struck takes an FM-1 a moment to measure; the others are told
LIST
)
places() { grep -n -E '^[[:space:]]*#[[:space:]]*(if|ifdef|ifndef|elif)' app/*.c app/*.h; }
there=$(places | sed -E 's:/\*.*::; s/^([^:]*):[0-9]+:[[:space:]]*#[[:space:]]*/\1 #/; s/[[:space:]]+/ /g; s/ $//' | sort)
[ "$there" = "$listed" ] && echo "the .rfm1 and the .fwsc differ only where tests/lockstep.sh says" && exit 0
echo "the code tells the .rfm1 and the .fwsc apart in other places than tests/lockstep.sh lists. It has:"
places
exit 1
