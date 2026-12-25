#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Builds vellomir's host simulator, browser emulator and .rfm1 (the file RemoteFM1 runs) and tests them. The last two
# need Emscripten (emcc) and node: without them they are skipped, and the last line says so.
set -e
cd "$(dirname "$0")/.."
PY="${PYTHON:-python3}"
BASE=fm1-base
HOST=app/build/host/vellomir_host
OUT=app/build/tests
mkdir -p "$OUT"
bad=0
run() {                                             # run NAME COMMAND...: its output only when it fails
    name=$1; shift
    if "$@" >"$OUT/$name.log" 2>&1; then echo "ok    $name"; else echo "FAIL  $name"; cat "$OUT/$name.log"; bad=1; fi
}
licences() {                                        # README.md, Licences: the opt-in parts that are ruled out
    if grep -Eq '^[[:space:]]*(link[[:space:]]*=[[:space:]]*true|ble_stack[[:space:]]*=[[:space:]]*"own")' app/fm1.toml; then
        echo 'app/fm1.toml: link = true is GPL-3.0-only (Ableton Link); ble_stack = "own" uses data taken from fm1_open'
        return 1
    fi
}

run licences licences
run host-build "$PY" $BASE/tools/build.py app --host
# (the checks write to folders of their own, so they run beside the emulator's build)
mkdir -p $OUT/controls $OUT/settings
rm -f $OUT/failed
(run controls "$HOST" app/tests/basic.txt $OUT/controls; [ $bad = 0 ] || : >>$OUT/failed) &
(run settings-file "$HOST" app/tests/companion.txt $OUT/settings; [ $bad = 0 ] || : >>$OUT/failed) &
(run screen "$PY" app/tests/screen_test.py "$HOST" $OUT/screen; [ $bad = 0 ] || : >>$OUT/failed) &
if command -v emcc >/dev/null && command -v node >/dev/null; then
    run emulator-build "$PY" $BASE/tools/build.py app --web
    run emulator node $BASE/tests/emu_test.mjs app/build/emu
    rm -f app/build/rfm1/*.rfm1                     # (its name has the commit in it)
    run rfm1-build "$PY" $BASE/tools/build.py app --rfm1
    run rfm1 node $BASE/tests/rfm1_test.mjs app/build/rfm1/*.rfm1
    run remote node app/tests/remote_test.mjs app/build/rfm1/*.rfm1
    skipped=
else
    skipped=" (the browser emulator and the .rfm1 SKIPPED: no emcc or no node)"
fi
wait
[ ! -f $OUT/failed ] || bad=1
[ $bad = 0 ] && echo "all passed$skipped" || { echo "FAILED$skipped"; exit 1; }
