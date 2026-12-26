#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
# Makes a release's file, app/build/release/vellomir-X.Y.Z.rfm1: tested, and built from the commit that is checked out.
# A file is only there when it has passed everything. It publishes nothing (docs/REMOTEFM1.md, Making a release).
#   tools/release.sh X.Y.Z [FM1VST]
# FM1VST: a folder with https://github.com/Quixotic7/FM1VST in it, whose tools/rfm1_check.py then looks at the file as
# RemoteFM1's directory does.
set -eu
V=${1:?tools/release.sh X.Y.Z [FM1VST]}
CHECK=${2:+$(cd "$2" && pwd)/tools/rfm1_check.py}
[ -z "$CHECK" ] || [ -f "$CHECK" ] || { echo "no $CHECK"; exit 2; }
cd "$(dirname "$0")/.."
PY="${PYTHON:-python3}"
NEW=app/build/vellomir-$V.rfm1
OUT=app/build/release/vellomir-$V.rfm1
echo "$V" | grep -Eq '^[0-9]{1,2}\.[0-9]{1,2}\.[0-9]{1,2}$' || { echo "$V: a version is X.Y.Z"; exit 2; }
committed() {           # the file names its commit as its source, so the commit has to be the whole of it
    [ -z "$(git status --porcelain)" ] || { git status --short; echo "these changes are not committed"; exit 2; }
}

committed
mkdir -p app/build/release
rm -f "$OUT"
tests/run_tests.sh | tee app/build/tests.log
# (a release has no package for an FM-1 yet, so the tests of that one may be left out)
grep -Eqx "all passed( \(the package for an FM-1 SKIPPED: .*\))?" app/build/tests.log ||
    { echo "every test has to run, and pass, for a release"; exit 1; }
committed               # (still so? the build writes firmware.json anew when app/fm1.toml has changed)
"$PY" fm1-base/tools/build.py app --rfm1 --release "$V"
node app/tests/remote_test.mjs "$NEW"
[ -z "$CHECK" ] || "$PY" -I "$CHECK" "$NEW"
mv "$NEW" "$OUT"
sha256sum "$OUT"
