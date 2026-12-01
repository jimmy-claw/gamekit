#!/usr/bin/env bash
# The gifter's tests: claims from Skyway and Grassroots checked through their WASM verifiers.
# Builds the verifiers first if they aren't there (games/*/verifier/out).
set -euo pipefail
cd "$(dirname "$0")/.."
source ../sdk/test/deps.sh
G=../games
for n in skyway grassroots; do [ -f $G/$n/verifier/out/$n-verifier.wasm ] || $G/$n/verifier/build.sh >/dev/null; done
OUT=${TMPDIR:-/tmp}/gifter_test
OBJ=${TMPDIR:-/tmp}/gifter_wasm3; mkdir -p $OBJ
for f in wasmhost/wasm3/m3_*.c; do o=$OBJ/$(basename $f .c).o; [ -f $o ] && [ $o -nt $f ] || gcc -O2 -c -Iwasmhost/wasm3 $f -o $o; done
g++ -O2 -std=c++17 -Wall -Isrc -Igk -Iwasmhost -Iwasmhost/wasm3 -I../sdk/test -I$G/skyway/core/src -I$G/grassroots/core/src -I$G/skyway/core/test -I"$NJ" -I"$SI" -I"$CI" \
    test/gifter_test.cpp src/gifter.cpp wasmhost/wasm_verifier.cpp wasmhost/verifier_store.cpp ../sdk/test/testkit.cpp \
    $G/skyway/core/src/skyway.cpp $G/skyway/core/test/bot.cpp $G/grassroots/core/src/grassroots.cpp $G/grassroots/core/test/bot.cpp \
    gk/record.cpp gk/check.cpp gk/pow.cpp gk/claim.cpp gk/beacon.cpp gk/score.cpp gk/board.cpp $OBJ/*.o \
    -L"$SL" -L"$CL" -lsodium -lcurl -pthread -o "$OUT"
LD_LIBRARY_PATH="$SL:$CL" "$OUT" $G/skyway/verifier/out/skyway-verifier.wasm $G/grassroots/verifier/out/grassroots-verifier.wasm
