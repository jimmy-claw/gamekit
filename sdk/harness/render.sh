#!/usr/bin/env bash
# Screenshots of a game's view against its real module surface (in-process; see harness.cpp).
# usage: sdk/harness/render.sh games/NAME "step;;step;;..."   (QML expressions on the view's root,
#        STEP_MS apart, default 2500; a screenshot before each and after the last)
# env: BOT=1 (the game's bot plays), STEP_MS, WIN_W, WIN_H, OUT (default $TMPDIR/gk-shots-NAME),
#      NET (JSON: the Delivery light to show), GAME_PARAMS etc. as the game's env overrides (e.g. SKYWAY_POW_BITS=4).
# The game needs core/src/NAME_host.{h,cpp} (NAME::makeHost) and core/test/bot.{h,cpp} (NAME::bot).
set -euo pipefail
GAME="$(cd "$1" && pwd)"; NAME="$(basename "$GAME")"
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/../test/deps.sh"
QB=${QB:-/nix/store/dkfr32yi7p8cdxsnll05q1kax19fl7ay-qtbase-6.9.2}
QDECL=${QDECL:-/nix/store/agvpq5n8vcqwnkmn8bp8rlczy3fdxm6n-qtdeclarative-6.9.2}
DS=${DS:-/nix/store/w9ra12n0yabd275v33m8x7lqnnrcgb9f-logos-design-system-1.0.0/lib}
C="$GAME/core"
BIN="${TMPDIR:-/tmp}/gk-harness-$NAME"
SRC="$HERE/harness.cpp $C/src/$NAME.cpp $C/src/${NAME}_host.cpp $C/test/bot.cpp $C/gk/record.cpp $C/gk/check.cpp $C/gk/pow.cpp $C/gk/claim.cpp $C/gk/beacon.cpp $C/gk/session.cpp $C/gk/host.cpp $C/gk/score.cpp $C/gk/board.cpp"
if [ ! -x "$BIN" ] || [ -n "$(find $SRC -newer "$BIN" 2>/dev/null)" ]; then
  "$QB/libexec/moc" "$HERE/harness.cpp" -o "$HERE/harness.moc"
  g++ -O2 -std=c++17 -fPIC $SRC -o "$BIN" -I"$HERE" -I"$C/src" -I"$C/gk" -I"$C/test" -I"$NJ" -I"$SI" -I"$CI" \
    -DGK_HOST_INCLUDE="\"${NAME}_host.h\"" -DGK_MAKE_HOST="$NAME::makeHost" -DGK_BOT="$NAME::bot" \
    -I"$QB/include" -I"$QB/include/QtCore" -I"$QB/include/QtGui" -I"$QDECL/include" -I"$QDECL/include/QtQml" -I"$QDECL/include/QtQuick" \
    -L"$QB/lib" -L"$QDECL/lib" -L"$SL" -L"$CL" -lQt6Core -lQt6Gui -lQt6Qml -lQt6Quick -lsodium -lcurl -pthread
  rm -f "$HERE/harness.moc"
fi
OUTDIR="${OUT:-${TMPDIR:-/tmp}/gk-shots-$NAME}"
mkdir -p "$OUTDIR"; rm -f "$OUTDIR"/*.png
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Basic
export QML2_IMPORT_PATH="$QDECL/lib/qt-6/qml:$DS" QML_IMPORT_PATH="$QDECL/lib/qt-6/qml:$DS"
export LD_LIBRARY_PATH="$QB/lib:$QDECL/lib:$SL:$CL"
"$BIN" "$GAME/ui/qml/Main.qml" "$OUTDIR" "$2"
