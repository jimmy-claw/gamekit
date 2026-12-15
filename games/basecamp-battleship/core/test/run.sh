#!/usr/bin/env bash
# Basecamp Battleship's rules and protocol tests: pure fleet rules, then signed messages between
# simulated players. No Qt, no Logos SDK, no network.
set -euo pipefail
cd "$(dirname "$0")/.."
source ../../../sdk/test/deps.sh
OUT=${TMPDIR:-/tmp}/basecamp_battleship_test
mkdir -p "$OUT"
g++ -O2 -std=c++17 -Wall -Wextra -Isrc -I"$NJ" test/rules_test.cpp src/bb.cpp -o "$OUT/rules_test"
"$OUT/rules_test"
g++ -O2 -std=c++17 -Wall -Wextra -Isrc -I"$NJ" -I"$SI" test/proto_test.cpp src/bb.cpp src/bb_proto.cpp \
    -L"$SL" -lsodium -o "$OUT/proto_test"
LD_LIBRARY_PATH="$SL" "$OUT/proto_test"
# The room layer uses gk::ScoreTransport + gk::loopback (the same interface Delivery implements).
g++ -O2 -std=c++17 -Wall -Wextra -Isrc -Igk -I"$NJ" -I"$SI" -I"$CI" \
    test/room_test.cpp src/bb.cpp src/bb_proto.cpp src/bb_room.cpp src/bb_tables.cpp \
    gk/record.cpp gk/check.cpp gk/pow.cpp gk/claim.cpp gk/beacon.cpp gk/score.cpp gk/board.cpp \
    -L"$SL" -L"$CL" -lsodium -lcurl -pthread -o "$OUT/room_test"
LD_LIBRARY_PATH="$SL:$CL" "$OUT/room_test"
