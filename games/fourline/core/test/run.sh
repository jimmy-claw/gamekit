#!/usr/bin/env bash
# Fourline's rules and protocol tests: pure board rules, then signed messages between simulated players.
# No Qt, no Logos SDK, no network.
set -euo pipefail
cd "$(dirname "$0")/.."
source ../../../sdk/test/deps.sh
OUT=${TMPDIR:-/tmp}/fourline_test
mkdir -p "$OUT"
g++ -O2 -std=c++17 -Wall -Wextra -Isrc test/rules_test.cpp src/fourline.cpp -o "$OUT/rules_test"
"$OUT/rules_test"
g++ -O2 -std=c++17 -Wall -Wextra -Isrc -I"$NJ" -I"$SI" test/proto_test.cpp src/fourline.cpp src/fourline_proto.cpp \
    -L"$SL" -lsodium -o "$OUT/proto_test"
LD_LIBRARY_PATH="$SL" "$OUT/proto_test"
# The room layer uses gk::ScoreTransport + gk::loopback (the same interface Delivery implements),
# so the test links the SDK's transport/board code (no Logos SDK, no Qt, no network).
g++ -O2 -std=c++17 -Wall -Wextra -Isrc -Igk -I"$NJ" -I"$SI" -I"$CI" \
    test/room_test.cpp src/fourline.cpp src/fourline_proto.cpp src/fourline_room.cpp src/fourline_tables.cpp \
    gk/record.cpp gk/check.cpp gk/pow.cpp gk/claim.cpp gk/beacon.cpp gk/score.cpp gk/board.cpp \
    -L"$SL" -L"$CL" -lsodium -lcurl -pthread -o "$OUT/room_test"
LD_LIBRARY_PATH="$SL:$CL" "$OUT/room_test"
