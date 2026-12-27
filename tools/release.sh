#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
# Makes a release's files in app/build/release/, tested, and built from the commit that is checked out:
#   vellomir-X.Y.Z.fwsc   for an FM-1
#   vellomir-X.Y.Z.rfm1   for RemoteFM1
#   firmware.json         what the .fwsc is and has, for the services that list firmwares
#   LICENSES.txt          the texts that go with the .fwsc (LICENSING.md); the .rfm1 has its own in it
# They are only there when they have passed everything. It publishes nothing (docs/REMOTEFM1.md, Making a release).
#   tools/release.sh X.Y.Z [FM1VST]
# FM1VST: a folder with https://github.com/Quixotic7/FM1VST in it, whose tools/rfm1_check.py then looks at the .rfm1 as
# RemoteFM1's directory does.
set -eu
V=${1:?tools/release.sh X.Y.Z [FM1VST]}
CHECK=${2:+$(cd "$2" && pwd)/tools/rfm1_check.py}
[ -z "$CHECK" ] || [ -f "$CHECK" ] || { echo "no $CHECK"; exit 2; }
cd "$(dirname "$0")/.."
PY="${PYTHON:-python3}"
B=app/build
NEW=$B/release.new
RFM1=$NEW/vellomir-$V.rfm1
FWSC=$NEW/vellomir-$V.fwsc
echo "$V" | grep -Eq '^[0-9]{1,2}\.[0-9]{1,2}\.[0-9]{1,2}$' || { echo "$V: a version is X.Y.Z"; exit 2; }
committed() {           # the files name their commit as their source, so the commit has to be the whole of it
    [ -z "$(git status --porcelain)" ] || { git status --short; echo "these changes are not committed"; exit 2; }
}

committed
rm -rf $B/release $NEW
mkdir -p $NEW
tests/run_tests.sh | tee $B/tests.log
grep -qx "all passed" $B/tests.log || { echo "every test has to run, and pass, for a release"; exit 1; }
committed               # (still so? the build writes firmware.json anew when app/fm1.toml has changed)

"$PY" fm1-base/tools/build.py app --rfm1 --release "$V"
mv "$B/vellomir-$V.rfm1" "$RFM1"
node app/tests/remote_test.mjs "$RFM1"
[ -z "$CHECK" ] || "$PY" -I "$CHECK" "$RFM1"

"$PY" fm1-base/tools/build.py app --release "$V"
ID=$(sed -n 's/^#define FELUCCA_ID "\(.*\)"$/\1/p' app/app.h)       # (the number that the firmware itself gives)
"$PY" fm1-base/tools/fm1pkg_make.py $B/vellomir.bin $B/loader/ota.bin "$FWSC" --product "$ID"
for t in "ota $FWSC fm1-base/web/m-bootloader/fm1-uboot-2.4.fwsc" "ldr $B/tests/old.fwsc $FWSC"; do
    set -- $t                                                       # (tests/run_tests.sh, with this very file)
    $B/tests/$1_test "$2" "$3" >$B/install.log || { cat $B/install.log; echo "an FM-1 does not take it"; exit 1; }
done
"$PY" tools/words.py "$RFM1" "$FWSC"                                # (only a test version has words on its screen)
cp $B/firmware.json $NEW/
{
    echo "vellomir $V, the file for an FM-1 (vellomir-$V.fwsc): the licences and the notices of what is in it."
    echo "Its source is https://github.com/clectric-audio/vellomir, commit $(git rev-parse HEAD), with its submodules."
    for f in LICENSING.md CREDITS.md fm1-base/CREDITS.md LICENSE fm1-base/bsp/NOTICE \
        fm1-base/LICENSES/Apache-2.0.txt; do
        printf '\n\n======== %s\n\n' "$f"
        cat "$f"
    done
} > $NEW/LICENSES.txt
mv $NEW $B/release
sha256sum $B/release/*
