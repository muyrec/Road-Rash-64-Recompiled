#!/bin/bash
# Development only (not needed to build the app): turns YOUR Road Rash 64 (USA) ROM into the
# build-time C version of the game code and audio microcode, RecompiledFuncs/*.c and rsp/aspMain.cpp,
# for the checks in tools/livetest/ and RR64_AUDIO_COMPARE (see README). Never share the output.
#   tools/generate.sh /path/to/Road\ Rash\ 64\ \(USA\).z64
set -euo pipefail
cd "$(dirname "$0")/.."
ROM="${1:?Usage: tools/generate.sh your-road-rash-64-usa-rom}"
G=build-gen; rm -rf $G; mkdir -p $G

# the ROM in big-endian (.z64) order, checked against the USA release
python3 - "$ROM" $G/rom.z64 <<'PY'
import sys, hashlib
d = bytearray(open(sys.argv[1], 'rb').read())
m = d[:4]
if m == b'\x37\x80\x40\x12': d[0::2], d[1::2] = d[1::2], d[0::2]                     # .v64
elif m == b'\x40\x12\x37\x80':                                                        # .n64
    for i in range(0, len(d) - 3, 4): d[i:i+4] = d[i:i+4][::-1]
elif m != b'\x80\x37\x12\x40': sys.exit('Not an N64 ROM.')
if hashlib.md5(d).hexdigest() != '28c2373f6d831eec81f6146a809e701b':
    sys.exit('This is not Road Rash 64 (USA). Only that exact release is supported.')
open(sys.argv[2], 'wb').write(d)
PY

# N64Recomp and RSPRecomp (MIT), from the runtime's submodule
R=build-gen-tools
if [ ! -x $R/N64Recomp ] || [ ! -x $R/RSPRecomp ]; then
  cmake -S lib/N64ModernRuntime/N64Recomp -B $R -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null
  ninja -C $R N64Recomp RSPRecomp >/dev/null
fi
cp tools/recomp/rr64.toml tools/recomp/syms.toml tools/recomp/aspMain.toml $G/
(cd $G && mkdir -p out/funcs out/rsp && ../$R/N64Recomp rr64.toml >/dev/null && ../$R/RSPRecomp aspMain.toml >/dev/null)

# the audio command table has one entry written as 0x02B0, the same instruction as 0x12B0
python3 - $G/out/rsp/aspMain.cpp <<'PY'
import sys
p = sys.argv[1]; s = open(p).read()
s = s.replace('        case 0x12B0: goto L_12B0;', '        case 0x12B0: goto L_12B0;\n        case 0x02B0: goto L_12B0;', 1)
open(p, 'w').write(s)
PY
rm -rf RecompiledFuncs; mkdir -p RecompiledFuncs rsp
cp $G/out/funcs/* RecompiledFuncs/; cp $G/out/rsp/aspMain.cpp rsp/
rm -rf $G
echo "Done: $(ls RecompiledFuncs | wc -l) files in RecompiledFuncs/, and rsp/aspMain.cpp."
