#!/usr/bin/env bash
# Baut die Linux-Host-Tests. beide brauchen die SDK-IID-Quellen (sonst:
# "undefinierter Verweis auf Steinberg::...::iid") und -pthread.
# Verwendung:
#   bash tests/build_tests.sh                      -> build/host_linux, build/view_linux
#   build/host_linux build/linux/Akkordfinder.vst3/Contents/x86_64-linux/Akkordfinder.so
#   Xephyr -screen 1100x760 -ac :99 &              # verschränkter Test-X-Server
#   DISPLAY=:99 build/view_linux <Modul.so> out.ppm
# WICHTIG: view_linux NIEMALS auf dem Live-Display der xrdp-Sitzung laufen
# lassen (GUI-Bugs koennen den ganzen Xorg/Remote-Desktop mit abstuerzen lassen).
set -e
cd "$(dirname "$0")/.."
SDK=vst3sdk
IIDSRC="$SDK/public.sdk/source/vst/vstinitiids.cpp $SDK/public.sdk/source/common/commoniids.cpp $SDK/base/source/fstring.cpp $SDK/base/source/fdebug.cpp $SDK/base/source/fobject.cpp $SDK/base/thread/source/flock.cpp $SDK/pluginterfaces/base/funknown.cpp $SDK/pluginterfaces/base/coreiids.cpp $SDK/base/source/baseiids.cpp"
BASE="-std=c++17 -O1 -g -DRELEASE=1 -DNDEBUG -I. -I$SDK -Wno-deprecated-declarations"
g++ $BASE tests/host_linux.cpp $IIDSRC -ldl -pthread -o build/host_linux
g++ $BASE tests/view_linux.cpp $IIDSRC "$SDK/public.sdk/source/common/pluginview.cpp" -ldl -lX11 -pthread -o build/view_linux
# Xdnd-Testpartner (Sendeseite wird im Xephyr gegen diese Werkzeuge getestet):
g++ $BASE tests/xdnd_sink.cpp -lX11 -o build/xdnd_sink                         # mini Xdnd-Ziel, Exit 0 = URI erhalten
g++ $BASE tests/xdnd_push.cpp $IIDSRC -ldl -lX11 -pthread -o build/xdnd_push  # spielt dem Plugin einen Dateizug vor (Empfangs-Regression)
g++ $BASE tests/drag_linux.cpp $IIDSRC -ldl -lX11 -lXtst -pthread -o build/drag_linux  # XTEST-Zug aus dem Plugin zum Sink
# CLAP-Editor-Ansicht im Xephyr (rauchtestet clap-linux inkl. Teardown-Zyklus):
g++ $BASE -Iclap/include tests/clap_view_linux.cpp -ldl -lX11 -pthread -o build/clap_view_linux
echo "ok: build/host_linux build/view_linux build/xdnd_sink build/xdnd_push build/drag_linux build/clap_view_linux"
