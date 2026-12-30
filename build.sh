#!/bin/bash
# Baut Akkordfinder als VST3, Audio Unit oder CLAP.
#   ./build.sh mac   Universal-Bundle fuer Apple Silicon und Intel   -> build/mac
#   ./build.sh au    Audio Unit (AUv2) fuer beide Mac-Architekturen -> build/au
#   ./build.sh win   64-Bit-Windows (nur unter Linux/macOS mit Zig)  -> build/win
#   ./build.sh linux 64-Bit-Linux, nativ (X11- und Cairo-Entwicklerpakete) -> build/linux
#   ./build.sh clap-mac, clap-win, clap-linux   dasselbe als CLAP     -> build/clap-mac, build/clap-win, build/clap-linux
# Mac:   braucht die Xcode Command Line Tools (xcode-select --install)
# Linux: braucht Zig (pip install ziglang); fuer die Mac-Pakete zusaetzlich LLVM (lld, lipo) und rcodesign (RCODESIGN=/pfad)
# Das VST3-SDK (MIT-Lizenz) wird bei Bedarf geladen oder ueber VST3SDK=/pfad angegeben, ebenso die CLAP-Header (MIT-Lizenz) ueber CLAP=/pfad.
set -euo pipefail
cd "$(dirname "$0")"
WHAT=${1:-mac}
SDK=${VST3SDK:-$PWD/vst3sdk}
if [ ! -d "$SDK/pluginterfaces/base" ]; then
	git clone --depth 1 https://github.com/steinbergmedia/vst3sdk "$SDK"
	git -C "$SDK" submodule update --init --depth 1 base pluginterfaces public.sdk
fi
CLAP=${CLAP:-$PWD/clap}
if [[ $WHAT == clap-* && ! -d $CLAP/include/clap ]]; then
	git clone --depth 1 --branch 1.2.9 https://github.com/free-audio/clap "$CLAP"
fi
case $WHAT in
	mac) SRC=(src/{plugin,platform_mac}.cpp); MAIN=macmain; PLIST=Info.plist; EXT=vst3; EXPORT=(GetPluginFactory bundleEntry bundleExit) ;;
	au) SRC=(src/{au,au_view,platform_mac}.cpp); PLIST=Info-AU.plist; EXT=component; EXPORT=(AkkordfinderAUFactory) ;;
	win) SRC=(src/{plugin,platform_win}.cpp); MAIN=dllmain; EXT=vst3 ;;
	linux) SRC=(src/{plugin,platform_linux}.cpp); MAIN=linuxmain; EXT=vst3 ;;
	clap-mac) SRC=(src/{clap_plugin,platform_mac}.cpp); PLIST=Info-CLAP.plist; EXT=clap; EXPORT=(clap_entry) ;;
	clap-win) SRC=(src/{clap_plugin,platform_win}.cpp); EXT=clap ;;
	clap-linux) SRC=(src/{clap_plugin,platform_linux}.cpp); EXT=clap ;;
	*) echo "Aufruf: ./build.sh mac|au|win|linux|clap-mac|clap-win|clap-linux"; exit 1 ;;
esac
SRC+=(src/{song,chords,edits,model,ui}.cpp)
for f in base/source/{baseiids,fbuffer,fdebug,fobject,fstreamer,fstring,timer,updatehandler}.cpp base/thread/source/flock.cpp \
	pluginterfaces/base/{conststringtable,coreiids,funknown,ustring}.cpp \
	public.sdk/source/common/{commoniids,pluginview,memorystream}.cpp; do SRC+=("$SDK/$f"); done
if [ $EXT = vst3 ]; then
	for f in main/{$MAIN,moduleinit,pluginfactory}.cpp vst/{vstbus,vstcomponentbase,vstinitiids,vstparameters,vstsinglecomponenteffect}.cpp; do SRC+=("$SDK/public.sdk/source/$f"); done
fi
export ZIG_GLOBAL_CACHE_DIR=${ZIG_GLOBAL_CACHE_DIR:-$PWD/build/zig}
B=build/$WHAT; OUT=$B/Akkordfinder.$EXT
rm -rf $B; mkdir -p $B
FLAGS=(-std=c++17 -O2 -DRELEASE=1 -DNDEBUG -fvisibility=hidden -I"$SDK" -I. -Wno-deprecated-declarations -Wno-multichar)
[ $EXT = clap ] && FLAGS+=(-I"$CLAP/include")

compile() { # Objektordner, Compiler...
	local dir=$1 i=0; shift; mkdir -p $dir; OBJ=()
	for f in "${SRC[@]}"; do local o=$dir/$((i++)).o; OBJ+=($o); "$@" "${FLAGS[@]}" -c "$f" -o $o; done
}

if [[ $WHAT == *win ]]; then
	CXX=(python3 -m ziglang c++ -target x86_64-windows-gnu)
	FLAGS+=(-DUNICODE -D_UNICODE)
	compile $B/obj "${CXX[@]}" -gcodeview
	"${CXX[@]}" -shared -gcodeview -o $B/Akkordfinder.dll "${OBJ[@]}" -lgdiplus -lgdi32 -luser32 -lole32 -loleaut32 -luuid -lshell32 -lcomdlg32 -ladvapi32
	if [ $EXT = clap ]; then # unter Windows eine einzelne Datei
		mv $B/Akkordfinder.dll $B/Akkordfinder.clap
		cp "$SDK/LICENSE.txt" $B/LICENSE-VST3-SDK.txt; cp "$CLAP/LICENSE" $B/LICENSE-CLAP.txt
		echo "Fertig: $PWD/$B/Akkordfinder.clap"; exit
	fi
	# PDB bleibt als $B/Akkordfinder.pdb liegen (Modul referenziert genau diesen Namen); nicht ins Bundle kopieren
	mkdir -p $OUT/Contents/{x86_64-win,Resources}
	cp "$SDK/LICENSE.txt" $OUT/Contents/Resources/LICENSE-VST3-SDK.txt
	mv $B/Akkordfinder.dll $OUT/Contents/x86_64-win/Akkordfinder.vst3
	echo "Fertig: $PWD/$OUT"; exit
fi

if [ $WHAT = clap-linux ]; then # unter Linux eine einzelne Datei (kein Bundle), mit Editor-View (X11/XEmbed + Cairo)
	FLAGS+=(-fPIC)
	CXX=(g++)
	compile $B/obj "${CXX[@]}"
	"${CXX[@]}" -shared -o $B/Akkordfinder.clap "${OBJ[@]}" -lX11 -lcairo
	cp "$SDK/LICENSE.txt" $B/LICENSE-VST3-SDK.txt; cp "$CLAP/LICENSE" $B/LICENSE-CLAP.txt
	echo "Fertig: $PWD/$B/Akkordfinder.clap"; exit
fi

if [ $WHAT = linux ]; then
	FLAGS+=(-fPIC)
	CXX=(g++)
	compile $B/obj "${CXX[@]}"
	mkdir -p $OUT/Contents/{x86_64-linux,Resources}
	"${CXX[@]}" -shared -o $B/Akkordfinder.so "${OBJ[@]}" -lX11 -lcairo
	mv $B/Akkordfinder.so $OUT/Contents/x86_64-linux/Akkordfinder.so # ELF-Modul; Reaper findet nur Module MIT Endung (.so wie bei allen funktionierenden Linux-VST3s), ohne Endung landet das Bundle auf der Ignore-Liste
	chmod 755 $OUT/Contents/x86_64-linux/Akkordfinder.so
	cp "$SDK/LICENSE.txt" $OUT/Contents/Resources/LICENSE-VST3-SDK.txt
	echo "Fertig: $PWD/$OUT"; exit
fi

mkdir -p $OUT/Contents/{MacOS,Resources}
BIN=$OUT/Contents/MacOS/Akkordfinder
FLAGS+=(-fblocks)
FW=(-framework CoreFoundation -framework CoreGraphics -framework AppKit)
if [ "$(uname)" = Darwin ]; then
	SLICES=()
	for t in arm64:11.0 x86_64:10.15; do
		CXX=(clang++ -arch ${t%:*} -mmacosx-version-min=${t#*:})
		compile $B/${t%:*} "${CXX[@]}"
		"${CXX[@]}" -bundle -o $B/${t%:*}/bin "${OBJ[@]}" "${FW[@]}" -lobjc; SLICES+=($B/${t%:*}/bin)
	done
	lipo -create "${SLICES[@]}" -output $BIN
else
	# Zig kann keine MH_BUNDLE-Dateien linken: Zig liefert libc++ und libSystem-Stub, lld linkt
	python3 stubs/gen.py libsystem
	EX=(); for e in ${EXPORT[@]}; do EX+=(-exported_symbol _$e); done
	FLAGS+=(-Ishim); LINK=(-Fstubs "${FW[@]}" stubs/libobjc.tbd); SLICES=()
	for t in arm64:aarch64:11.0 x86_64:x86_64:10.15; do
		IFS=: read -r arch zarch min <<< $t
		export ZIG_GLOBAL_CACHE_DIR=$PWD/build/zig-$arch # je Architektur getrennt: hier liegen libc++.a usw.
		CXX=(python3 -m ziglang c++ -target $zarch-macos.$min)
		compile $B/$arch "${CXX[@]}"
		"${CXX[@]}" -shared -o $B/$arch/tmp.dylib "${OBJ[@]}" "${LINK[@]}"
		L=(); for a in libc++.a libc++abi.a libcompiler_rt.a; do L+=("$(find "$ZIG_GLOBAL_CACHE_DIR" -name $a | head -1)"); done
		"${LLD:-ld64.lld-18}" -bundle -arch $arch -platform_version macos $min 14.0 -dead_strip -adhoc_codesign \
			"${EX[@]}" \
			-o $B/$arch/bin "${OBJ[@]}" "${L[@]}" "${LINK[@]}" stubs/libSystem.tbd
		SLICES+=($B/$arch/bin)
	done
	"${LIPO:-llvm-lipo-18}" -create "${SLICES[@]}" -output $BIN
fi
chmod 755 $BIN
cp "$SDK/LICENSE.txt" $OUT/Contents/Resources/LICENSE-VST3-SDK.txt
[ $EXT = clap ] && cp "$CLAP/LICENSE" $OUT/Contents/Resources/LICENSE-CLAP.txt
cp $PLIST $OUT/Contents/Info.plist; printf 'BNDL????' > $OUT/Contents/PkgInfo
if [ "$(uname)" = Darwin ]; then codesign --force --sign - $OUT; else "${RCODESIGN:-rcodesign}" sign $OUT; fi
echo "Fertig: $PWD/$OUT"
