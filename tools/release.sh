#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
# Makes a release's file, app/build/release/vellomir-X.Y.Z.rfm1: tested, built from the commit that is checked out, with
# its skin in it. It publishes nothing (.github/workflows/release.yml attaches the same file to a release on GitHub).
#   tools/release.sh X.Y.Z [FM1VST]
# FM1VST: a folder with https://github.com/Quixotic7/FM1VST in it, whose tools/rfm1_check.py then looks at the file as
# RemoteFM1's directory does.
set -eu
cd "$(dirname "$0")/.."
V=${1:?tools/release.sh X.Y.Z [FM1VST]}
PY="${PYTHON:-python3}"
OUT=app/build/release/vellomir-$V.rfm1
echo "$V" | grep -Eq '^[0-9]{1,2}\.[0-9]{1,2}\.[0-9]{1,2}$' || { echo "$V: a version is X.Y.Z"; exit 2; }
# the file names its commit as its source, so the commit has to be the whole of it
[ -z "$(git status --porcelain)" ] || { echo "there are changes that are not committed"; exit 2; }

mkdir -p app/build/release
tests/run_tests.sh | tee app/build/tests.log
grep -qx "all passed" app/build/tests.log || { echo "every test has to run, and pass, for a release"; exit 1; }
"$PY" fm1-base/tools/build.py app --rfm1 --release "$V"
"$PY" tools/skin.py "app/build/vellomir-$V.rfm1" "$OUT"
node app/tests/remote_test.mjs "$OUT"
[ $# -lt 2 ] || "$PY" -I "$2/tools/rfm1_check.py" "$OUT"
sha256sum "$OUT"
