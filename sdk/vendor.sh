#!/usr/bin/env bash
# Copy the SDK into a game: into a core module (DEST/gk: the C++ library, so its Nix build is
# self-contained) or into a view (DEST/qml/GameShell.qml: the shared view shell).
# usage: sdk/vendor.sh path/to/game/core|ui [--check]   (--check: fail if the copy differs)
set -euo pipefail
SDK="$(cd "$(dirname "$0")" && pwd)"
if grep -q '"type": *"ui_qml"' "$1/metadata.json" 2>/dev/null; then
  SRC="$SDK/qml/GameShell.qml"; DEST="$1/qml/GameShell.qml"
  if [ "${2:-}" = "--check" ]; then diff "$SRC" "$DEST" && echo "GameShell.qml up to date in $1"; exit; fi
  cp "$SRC" "$DEST"; echo "vendored GameShell.qml into $1/qml"; exit
fi
DEST="$1/gk"
if [ "${2:-}" = "--check" ]; then diff -r "$SDK/gk" "$DEST" && echo "gk up to date in $1"; exit; fi
mkdir -p "$DEST"
rm -f "$DEST"/*.h "$DEST"/*.cpp
cp "$SDK/gk"/*.h "$SDK/gk"/*.cpp "$DEST"/
echo "vendored $(ls "$DEST" | wc -l) files into $DEST"
