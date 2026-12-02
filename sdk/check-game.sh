#!/usr/bin/env bash
# Everything a game must pass before it's allowlisted, in one go:
#   1. its tests (core/test/run.sh: the bot, replay, tamper, claim, module surface);
#   2. the vendored SDK is current (sdk/vendor.sh --check);
#   3. its verifier builds to wasm32 with no imports (verifier/build.sh);
#   4. the wasm and native verifiers agree on recorded games, tampered ones and junk
#      (sdk/wasm/compare.js; on a difference it names the first tick where they part ways).
# usage: sdk/check-game.sh games/NAME [games to play, default 6]
set -euo pipefail
GAME="$(cd "$1" && pwd)"; NAME="$(basename "$GAME")"; N="${2:-6}"
SDK="$(cd "$(dirname "$0")" && pwd)"
TMP="$(mktemp -d)"; trap 'rm -rf "$TMP"' EXIT
echo "== $NAME: SDK copy"
"$SDK/vendor.sh" "$GAME/core" --check
if [ -f "$GAME/ui/qml/GameShell.qml" ]; then "$SDK/vendor.sh" "$GAME/ui" --check; fi   # a view may have its own screens
echo "== $NAME: tests"
WRITE_VECTORS="$TMP/vectors.json" "$GAME/core/test/run.sh" "$N"
echo "== $NAME: verifier"
OUT="$TMP/out" "$GAME/verifier/build.sh" | tail -1
echo "== $NAME: native vs wasm"
node "$SDK/wasm/compare.js" "$TMP/out/$NAME-verifier.wasm" "$TMP/out/$NAME-verify-native" "$TMP/vectors.json"
if [ -f "$GAME/verifier/vectors.json" ]; then
  echo "== $NAME: native vs wasm (committed vectors)"
  node "$SDK/wasm/compare.js" "$TMP/out/$NAME-verifier.wasm" "$TMP/out/$NAME-verify-native" "$GAME/verifier/vectors.json" | tail -1
fi
echo "== $NAME: all checks passed"
