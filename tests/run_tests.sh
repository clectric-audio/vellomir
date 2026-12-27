#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
# Builds vellomir's host simulator, browser emulator and .rfm1 (the file RemoteFM1 runs) and tests them
# (docs/DESIGN.md says what for). The last two need Emscripten (emcc) and node. The package for an FM-1 needs JieLi's
# compiler and SDK (README.md). What is not there is skipped, and the last line says so. A few minutes on four cores.
set -e
cd "$(dirname "$0")/.."
PY="${PYTHON:-python3}"
BASE=fm1-base
OUT=app/build/tests
HOST=$OUT/radio/build/host/vellomir_host
rm -rf "$OUT"
mkdir -p "$OUT"
run() {                                             # run NAME COMMAND...: its output only when it fails
    name=$1; shift
    if "$@" >"$OUT/$name.log" 2>&1; then echo "ok    $name"; else echo "FAIL  $name"; cat "$OUT/$name.log"; : >>"$OUT/failed"; fi
}
licences() {                                        # LICENSING.md: the opt-in parts that are ruled out
    "$PY" - <<'PY'
import sys, tomllib
c = tomllib.load(open("app/fm1.toml", "rb"))
if c.get("link") or c.get("ble_stack") == "own" or c.get("ble"):
    sys.exit('app/fm1.toml: link = true is GPL-3.0-only (Ableton Link); ble_stack = "own" uses data taken from fm1_open; '
             "ble = true links JieLi's Bluetooth libraries")
PY
}
radio() {                                           # a simulator with Bluetooth (it has none of JieLi's code), for the
    mkdir -p $OUT/radio                             # tests: what the app does with it stays right until it can go in
    cp app/*.[ch] app/*.tsv $OUT/radio
    sed 's/^\(ble[_a-z]* *= *\)false/\1true/' app/fm1.toml >$OUT/radio/fm1.toml
    "$PY" $BASE/tools/build.py $OUT/radio --host
}
cal() {                                             # and one of a test version: only that has the calibration mode
    tools/test_version.sh $OUT/cal && "$PY" $BASE/tools/build.py $OUT/cal --host
}
part() {                                            # one of the app's parts on its own, or all of it (power):
                                                    # tests/NAME_test.c
    cc -std=gnu99 -O2 -ffp-contract=off -Wall -Wextra -Wno-unused-function -Iapp -I$BASE/include -I$BASE/lib \
        -I$BASE/bsp/chip -I$BASE/bsp/boards/fm1 -o "$OUT/$1_test" "tests/$1_test.c" -lm
    mkdir -p "$OUT/$1"
    "$OUT/$1_test" "$OUT/$1"
}
installs() {                                        # an FM-1 takes the package: its own update code, on a computer
    head -c 60000 app/build/vellomir.bin > $OUT/old.bin         # (over another app, or nothing has to be written)
    "$PY" $BASE/tools/fm1pkg_make.py $OUT/old.bin app/build/loader/ota.bin $OUT/old.fwsc || return 1
    for t in "ota $1 $BASE/web/m-bootloader/fm1-uboot-2.4.fwsc" "ldr $OUT/old.fwsc $1"; do
        set -- $t
        cc -w -DLDR_SLOT_SWITCH=1 -o "$OUT/$1_test" "$BASE/tests/$1_test.c" && "$OUT/$1_test" "$2" "$3" || return 1
    done
}

run addresses tests/addresses.sh
run lockstep tests/lockstep.sh
run licences licences
run made-files "$PY" tools/settings_doc.py --check
run logo "$PY" tools/logo.py --check
run pictures "$PY" tools/pictures.py --check
run site "$PY" tools/site.py --check
run host-build "$PY" $BASE/tools/build.py app --host &
run host-radio radio &
run host-cal cal &
wait
cc -O2 -Wall -Wextra -o $OUT/listen tests/listen.c -lm
# (each writes to a folder of its own, so they run side by side)
mkdir -p $OUT/controls $OUT/left
run sound part sound &
run beat part beat &
run keys part keys &
run music part music &
run power part power &
run controls "$HOST" app/tests/controls.txt $OUT/controls &
run left "$HOST" app/tests/left.txt $OUT/left &
run words "$PY" tests/cal_test.py app/build/host/vellomir_host $OUT/cal/build/host/vellomir_host $OUT/words &
run settings-file "$PY" app/tests/companion_test.py "$HOST" $OUT/settings &
skipped=
if command -v emcc >/dev/null && command -v node >/dev/null; then
    (
        run emulator-build "$PY" $BASE/tools/build.py app --web
        run emulator node $BASE/tests/emu_test.mjs app/build/emu
        rm -f app/build/rfm1/*.rfm1                 # (its name has the commit in it)
        run rfm1-build "$PY" $BASE/tools/build.py app --rfm1
        run rfm1 node $BASE/tests/rfm1_test.mjs app/build/rfm1/*.rfm1
        run rfm1-words "$PY" tools/words.py app/build/rfm1/*.rfm1
        run remote node app/tests/remote_test.mjs app/build/rfm1/*.rfm1
    ) &
else
    skipped=" (the browser emulator, the .rfm1 and a test version's files SKIPPED: no emcc or no node)"
fi
wait
if [ -n "$JIELI_TOOLCHAIN" ] || [ -d $BASE/.toolchain/jieli ]; then
    run fm1-build "$PY" $BASE/tools/build.py app
    run fm1-install installs app/build/vellomir.fwsc
    run fm1-words "$PY" tools/words.py app/build/vellomir.fwsc
else
    skipped="$skipped (the package for an FM-1 and a test version's files SKIPPED: no JieLi compiler)"
fi
[ -n "$skipped" ] || run test-version tools/test_version.sh &       # (both files, and the words are found in them)
run screen "$PY" tests/scene_test.py "$HOST" $OUT/screen
run calm "$PY" tests/calm_test.py app/build/host/vellomir_host $OUT/listen $OUT/calm
wait
if [ -f $OUT/failed ]; then echo "FAILED$skipped"; exit 1; fi
echo "all passed$skipped"
