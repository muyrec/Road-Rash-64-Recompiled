#!/bin/bash
# Builds the Windows (x64) version on Linux with MinGW-w64 -> out/RR64-Recompiled-Windows.zip
# Needs: the generated game code (tools/generate.sh), lib/ from tools/setup-deps.sh, CMake, Ninja,
# and g++-mingw-w64-x86-64-posix.
set -euo pipefail
cd "$(dirname "$0")"
[ -f RecompiledFuncs/lookup.cpp ] || { echo "Run tools/generate.sh with your ROM first."; exit 1; }
HOST=build-host; [ -x $HOST/file_to_c ] || { cmake -S lib/rt64/src/tools/file_to_c -B $HOST -G Ninja >/dev/null && ninja -C $HOST >/dev/null; }
B=build-windows
cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake \
  -DRR64_DIRECTX_HEADERS="$PWD/lib/DirectX-Headers" -DRT64_HOST_FILE_TO_C="$PWD/$HOST/file_to_c" >/dev/null
ninja -C $B RR64Recomp
D=out/RR64-Recompiled-Windows; rm -rf $D; mkdir -p $D
x86_64-w64-mingw32-strip -o $D/RR64Recompiled.exe $B/RR64Recompiled.exe
cp $B/SDL2.dll lib/rt64/src/contrib/dxc/bin/x64/dxcompiler.dll lib/rt64/src/contrib/dxc/bin/x64/dxil.dll $D/
cp README.md COPYING THIRD-PARTY.md $D/
(cd out && rm -f RR64-Recompiled-Windows.zip && zip -qr RR64-Recompiled-Windows.zip RR64-Recompiled-Windows)
ls -l out/RR64-Recompiled-Windows.zip
