#!/bin/sh
# USF4Access bauen: dinput8.dll (32 Bit, MinGW-w64 i686), USF4AccessSpeech.exe (Go 386, SAPI),
# USF4AccessSpeech64.exe (Go amd64, Prism fuer OneCore und Screenreader).
# Umgebungsvariablen: OUT (Ausgabe, Standard ./build), CXX (Standard i686-w64-mingw32-g++), GO (Standard go)
set -e
ROOT="$(cd "$(dirname "$0")" && pwd)"
OUT="${OUT:-$ROOT/build}"
CXX="${CXX:-i686-w64-mingw32-g++}"
GO="${GO:-go}"
SRC="$ROOT/src/dll"
mkdir -p "$OUT/obj"
FLAGS="-std=c++17 -O2 -fno-exceptions -fno-rtti -fno-asynchronous-unwind-tables -Wall -Wno-unused-function -Wno-unused-variable -Wno-missing-braces -Wno-class-memaccess -Wno-format"
OBJS=""
for f in rt core input speech duck menu hook msg text battle game; do
  $CXX $FLAGS -c "$SRC/$f.cpp" -o "$OUT/obj/$f.o"
  OBJS="$OBJS $OUT/obj/$f.o"
done
$CXX -shared -o "$OUT/dinput8.dll" $OBJS "$SRC/dinput8.def" -static -static-libgcc -static-libstdc++ \
  -Wl,--enable-stdcall-fixup -Wl,-Map,"$OUT/dinput8.map" -Wl,--kill-at \
  -lole32 -luser32 -lshell32 -lkernel32 -ladvapi32 -luuid
( cd "$ROOT/src/speech" && GOOS=windows GOARCH=386 CGO_ENABLED=0 "$GO" build -trimpath -ldflags "-s -w -H windowsgui" -o "$OUT/USF4AccessSpeech.exe" . )
( cd "$ROOT/src/speech" && GOOS=windows GOARCH=amd64 CGO_ENABLED=0 "$GO" build -trimpath -ldflags "-s -w -H windowsgui" -o "$OUT/USF4AccessSpeech64.exe" . )
echo "Fertig: $OUT"
