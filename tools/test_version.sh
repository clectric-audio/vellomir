#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
# Makes a test version, the only one that has the calibration mode in it (docs/DESIGN.md, Test versions):
#   app/build/test/vellomir-test-COMMIT.fwsc   for an FM-1
#   app/build/test/vellomir-test-COMMIT.rfm1   for RemoteFM1
# It goes to the owner and nowhere else, and is never a release or a pre-release. So it has no number of a version, but
# the commit that it is built from. With a + at its end there were changes that were not committed: that one is for
# trying something out and not for the owner, because its name does not say what is in it.
#   tools/test_version.sh           both files
#   tools/test_version.sh FOLDER    only the app as a test version, in FOLDER, for the build tools (tests/run_tests.sh)
set -eu
cd "$(dirname "$0")/.."
PY="${PYTHON:-python3}"
OUT=app/build/test
V=$(git rev-parse --short=7 HEAD 2>/dev/null) || V=NOGIT
[ -z "$(git status --porcelain 2>/dev/null)" ] || V=$(git rev-parse --short=6 HEAD)+

source_in() {           # the app in this folder, with the mode switched on, and its name says what it is
    mkdir -p "$1"
    cp app/*.[ch] app/*.tsv app/fm1.toml "$1"
    {
        echo "#define TEST_VERSION \"$(echo "$V" | tr a-f A-F)\""
        sed 's/^#define APP_NAME "vellomir"/#define APP_NAME "vellomir test"/' app/app.h
    } >"$1/app.h"
}
if [ $# -gt 0 ]; then source_in "$1"; echo "$(cd "$1" && pwd): the app as a test version"; exit; fi

rm -rf $OUT
for kind in rfm1 fwsc; do source_in $OUT/$kind; done
"$PY" fm1-base/tools/build.py $OUT/rfm1 --rfm1 >$OUT/rfm1.log 2>&1 &
RFM1=$!
"$PY" fm1-base/tools/build.py $OUT/fwsc >$OUT/fwsc.log 2>&1 || { cat $OUT/fwsc.log; wait $RFM1 || true; exit 1; }
wait $RFM1 || { cat $OUT/rfm1.log; exit 1; }
FILE=$OUT/vellomir-test-$V
mv $OUT/rfm1/build/rfm1/*.rfm1 "$FILE.rfm1"
ID=$(sed -n 's/^#define FELUCCA_ID "\(.*\)"$/\1/p' app/app.h)       # (the number that the firmware itself gives)
B=$OUT/fwsc/build
"$PY" fm1-base/tools/fm1pkg_make.py $B/vellomir.bin $B/loader/ota.bin "$FILE.fwsc" --product "$ID"
"$PY" tools/words.py --test "$FILE.rfm1" "$FILE.fwsc"
case $V in *+) echo "(with changes that are not committed: not for the owner)" ;; esac
