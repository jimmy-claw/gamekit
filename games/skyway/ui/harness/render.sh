#!/usr/bin/env bash
# Usage: render.sh "step1;;step2;;..."  (QML expressions on the root item, STEP_MS apart; a screenshot each)
# Env: SEED (64 hex), HUMAN=1 (the view steers), RECKLESS=1 (flat out), STEP_MS, WIN_W.
set -euo pipefail
QB=${QB:-/nix/store/dkfr32yi7p8cdxsnll05q1kax19fl7ay-qtbase-6.9.2}
QDECL=${QDECL:-/nix/store/agvpq5n8vcqwnkmn8bp8rlczy3fdxm6n-qtdeclarative-6.9.2}
DS=${DS:-/nix/store/w9ra12n0yabd275v33m8x7lqnnrcgb9f-logos-design-system-1.0.0/lib}
NJ=${NJ:-/nix/store/r82wggrhgs0v2kkp0f2g9jplc4mfh2gq-nlohmann_json-3.11.3/include}
HERE="$(cd "$(dirname "$0")" && pwd)"; cd "$HERE"
CORE=../../core
if [ ! -x harness ] || [ harness.cpp -nt harness ] || [ $CORE/src/skyway.cpp -nt harness ]; then
  "$QB/libexec/moc" harness.cpp -o harness.moc
  g++ -O2 -std=c++17 -fPIC harness.cpp $CORE/src/skyway.cpp $CORE/gk/record.cpp -o harness -I$CORE/src -I$CORE/gk -I"$NJ" \
    -I"$QB/include" -I"$QB/include/QtCore" -I"$QB/include/QtGui" -I"$QDECL/include" -I"$QDECL/include/QtQml" -I"$QDECL/include/QtQuick" \
    -L"$QB/lib" -L"$QDECL/lib" -lQt6Core -lQt6Gui -lQt6Qml -lQt6Quick
fi
mkdir -p shots; rm -f shots/*.png
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Basic
export QML2_IMPORT_PATH="$QDECL/lib/qt-6/qml:$DS" QML_IMPORT_PATH="$QDECL/lib/qt-6/qml:$DS"
export LD_LIBRARY_PATH="$QB/lib:$QDECL/lib"
./harness "$HERE/../qml/Main.qml" "$HERE/shots" "$1"
