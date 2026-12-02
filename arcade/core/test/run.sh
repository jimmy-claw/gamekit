#!/usr/bin/env bash
# arcade_core's tests (no Qt, no Logos SDK): the directory, and a score checked by a WASM verifier.
set -euo pipefail
cd "$(dirname "$0")/.."
source ../../sdk/test/deps.sh
G=../../games/skyway
[ -f $G/verifier/out/skyway-verifier.wasm ] || $G/verifier/build.sh >/dev/null
OUT=${TMPDIR:-/tmp}/arcade_test
OBJ=${TMPDIR:-/tmp}/arcade_wasm3; mkdir -p $OBJ
for f in wasmhost/wasm3/m3_*.c; do o=$OBJ/$(basename $f .c).o; [ -f $o ] && [ $o -nt $f ] || gcc -O2 -c -Iwasmhost/wasm3 $f -o $o; done
g++ -O2 -std=c++17 -Wall -Isrc -Igk -Iwasmhost -Iwasmhost/wasm3 -I../../sdk/test -I$G/core/src -I$G/core/test -I"$NJ" -I"$SI" -I"$CI" \
    test/arcade_test.cpp src/arcade.cpp src/lobby.cpp wasmhost/wasm_verifier.cpp wasmhost/verifier_store.cpp ../../sdk/test/testkit.cpp \
    $G/core/src/skyway.cpp $G/core/test/bot.cpp \
    gk/record.cpp gk/check.cpp gk/pow.cpp gk/claim.cpp gk/beacon.cpp gk/score.cpp gk/board.cpp $OBJ/*.o \
    -L"$SL" -L"$CL" -lsodium -lcurl -pthread -o "$OUT"
LD_LIBRARY_PATH="$SL:$CL" "$OUT" $G/verifier/out/skyway-verifier.wasm
# Score checks on several threads at once (wasm3 is not thread-safe: wasm_verifier.cpp's lock).
g++ -O2 -std=c++17 -Wall -Igk -Iwasmhost -Iwasmhost/wasm3 -I"$NJ" -I"$SI" -I"$CI" test/wasm_threads.cpp wasmhost/wasm_verifier.cpp \
    gk/record.cpp gk/claim.cpp gk/beacon.cpp gk/score.cpp gk/check.cpp gk/pow.cpp $OBJ/*.o -L"$SL" -L"$CL" -lsodium -lcurl -pthread -o "${TMPDIR:-/tmp}/wasm_threads"
LD_LIBRARY_PATH="$SL:$CL" "${TMPDIR:-/tmp}/wasm_threads" $G/verifier/out/skyway-verifier.wasm $G/verifier/vectors.json 5
