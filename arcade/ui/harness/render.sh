#!/usr/bin/env bash
# Screenshots of the Arcade view against the real engine in-process. usage: render.sh "step;;step..."
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; C="$HERE/../../core"
source "$HERE/../../../sdk/test/deps.sh"
QB=${QB:-/nix/store/dkfr32yi7p8cdxsnll05q1kax19fl7ay-qtbase-6.9.2}
QDECL=${QDECL:-/nix/store/agvpq5n8vcqwnkmn8bp8rlczy3fdxm6n-qtdeclarative-6.9.2}
DS=${DS:-/nix/store/w9ra12n0yabd275v33m8x7lqnnrcgb9f-logos-design-system-1.0.0/lib}
BIN="${TMPDIR:-/tmp}/arcade-harness"; OBJ="${TMPDIR:-/tmp}/arcade_wasm3"; mkdir -p $OBJ
for f in $C/wasmhost/wasm3/m3_*.c; do o=$OBJ/$(basename $f .c).o; [ -f $o ] && [ $o -nt $f ] || gcc -O2 -c -I$C/wasmhost/wasm3 $f -o $o; done
if [ ! -x "$BIN" ] || [ "$HERE/harness.cpp" -nt "$BIN" ] || [ "$C/src/arcade.cpp" -nt "$BIN" ]; then
  "$QB/libexec/moc" "$HERE/harness.cpp" -o "$HERE/harness.moc"
  g++ -O2 -std=c++17 -fPIC "$HERE/harness.cpp" $C/src/arcade.cpp $C/src/lobby.cpp $C/wasmhost/wasm_verifier.cpp $C/wasmhost/verifier_store.cpp \
    $C/gk/record.cpp $C/gk/check.cpp $C/gk/pow.cpp $C/gk/claim.cpp $C/gk/beacon.cpp $C/gk/score.cpp $C/gk/board.cpp $OBJ/*.o -o "$BIN" \
    -I"$HERE" -I$C/src -I$C/gk -I$C/wasmhost -I$C/wasmhost/wasm3 -I"$NJ" -I"$SI" -I"$CI" \
    -I"$QB/include" -I"$QB/include/QtCore" -I"$QB/include/QtGui" -I"$QDECL/include" -I"$QDECL/include/QtQml" -I"$QDECL/include/QtQuick" \
    -L"$QB/lib" -L"$QDECL/lib" -L"$SL" -L"$CL" -lQt6Core -lQt6Gui -lQt6Qml -lQt6Quick -lsodium -lcurl -pthread
  rm -f "$HERE/harness.moc"
fi
OUT=${OUT:-${TMPDIR:-/tmp}/gk-shots-arcade}; mkdir -p "$OUT"; rm -f "$OUT"/*.png
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Basic
export QML2_IMPORT_PATH="$QDECL/lib/qt-6/qml:$DS" LD_LIBRARY_PATH="$QB/lib:$QDECL/lib:$SL:$CL"
"$BIN" "$HERE/../qml/Main.qml" "$OUT" "$1"
