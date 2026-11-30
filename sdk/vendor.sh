#!/usr/bin/env bash
# Copy the SDK's sources into a game core (DEST/gk), so its Nix build is self-contained.
# usage: sdk/vendor.sh path/to/game/core [--check]   (--check: fail if the copy differs)
set -euo pipefail
SDK="$(cd "$(dirname "$0")" && pwd)/gk"
DEST="$1/gk"
if [ "${2:-}" = "--check" ]; then diff -r "$SDK" "$DEST" && echo "gk up to date in $1"; exit; fi
mkdir -p "$DEST"
rm -f "$DEST"/*.h "$DEST"/*.cpp
cp "$SDK"/*.h "$SDK"/*.cpp "$DEST"/
echo "vendored $(ls "$DEST" | wc -l) files into $DEST"
