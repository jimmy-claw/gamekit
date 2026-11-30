#!/usr/bin/env bash
# Build and run the Grassroots rules + gamekit SDK tests (no Qt, no Logos SDK needed).
set -euo pipefail
cd "$(dirname "$0")/.."
SDK=../../../sdk/gk
SI=${SODIUM_INCLUDE:-/nix/store/b6h4f5dcyn0dbi8a9b6nk8z6k7isjrvk-libsodium-1.0.20-dev/include}
SL=${SODIUM_LIB:-/nix/store/0ncz9ijx5slwskb2bbbacygs8apnm6rg-libsodium-1.0.20/lib}
NJ=${JSON_INCLUDE:-/nix/store/r82wggrhgs0v2kkp0f2g9jplc4mfh2gq-nlohmann_json-3.11.3/include}
OUT=${TMPDIR:-/tmp}/grassroots_test
g++ -O2 -std=c++17 -Wall -Wextra -Isrc -I$SDK -I"$SI" -I"$NJ" test/game_test.cpp src/grassroots.cpp \
    $SDK/record.cpp $SDK/check.cpp $SDK/pow.cpp $SDK/claim.cpp -L"$SL" -lsodium -o "$OUT"
LD_LIBRARY_PATH="$SL" "$OUT" "$@"
