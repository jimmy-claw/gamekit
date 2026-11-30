#!/usr/bin/env bash
# Build a game's verifier natively and to wasm32 (no imports), from the same rules source.
# usage: GAME_SRC="rules.cpp spec_entry.cpp" GAME_INC=dir NAME=mygame ./build.sh
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SDK="$HERE/.."
NJ=${JSON_INCLUDE:-/nix/store/r82wggrhgs0v2kkp0f2g9jplc4mfh2gq-nlohmann_json-3.11.3/include}
WCC=${WASM_CXX:-$(nix build --no-link --print-out-paths nixpkgs#pkgsCross.wasi32.stdenv.cc)/bin/wasm32-unknown-wasip1-clang++}
LLD=${LLD_BIN:-$(nix build --no-link --print-out-paths nixpkgs#lld_21)/bin}
export PATH="$LLD:$PATH"
CXXLIB=${WASM_CXXLIB:-$(nix build --no-link --print-out-paths nixpkgs#pkgsCross.wasi32.llvmPackages_21.libcxx)/lib}
OUT=${OUT:-out}
mkdir -p "$OUT"
SRC="$HERE/verify_json.cpp $SDK/gk/record.cpp $GAME_SRC"
INC="-I$SDK/gk -I$HERE -I$GAME_INC -I$NJ"
g++ -O2 -std=c++17 -Wall $INC $SRC "$HERE/native_main.cpp" -o "$OUT/$NAME-verify-native"
"$WCC" -O2 -std=c++17 -fno-exceptions -DJSON_NOEXCEPTION -DNDEBUG $INC \
    -mexec-model=reactor -L"$CXXLIB" -Wl,--no-entry -Wl,--strip-all -Wl,--initial-memory=1048576 -Wl,--max-memory=67108864 \
    $SRC "$HERE/abi.cpp" -o "$OUT/$NAME-verifier.wasm"
sha256sum "$OUT/$NAME-verifier.wasm"
