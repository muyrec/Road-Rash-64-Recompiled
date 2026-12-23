#!/bin/bash
# Fetches the libraries this project builds on into lib/, at the tested versions, and applies
# this project's small patches to them (see patches/). Run once after cloning.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p lib
get() {  # name url commit
  if [ ! -d lib/$1/.git ]; then git clone -q "$2" lib/$1; fi
  (cd lib/$1 && git fetch -q origin "$3" 2>/dev/null || true; git checkout -q "$3" && git submodule -q update --init --recursive)
}
get N64ModernRuntime https://github.com/N64Recomp/N64ModernRuntime.git e4342ae030a9d94aa97a81aafd3368ed7daa74df
get rt64             https://github.com/rt64/rt64.git                   d9817c68ffd7328cd0af383af124971489366e18
get SDL2             https://github.com/libsdl-org/SDL.git              9c821dc21ccbd69b2bda421fdb35cb4ae2da8f5e
get DirectX-Headers  https://github.com/microsoft/DirectX-Headers.git   656fef2c2310bf41060741887713670718917655
apply() {  # dir patch
  if (cd "$1" && git apply --check "$OLDPWD/$2" 2>/dev/null); then (cd "$1" && git apply "$OLDPWD/$2"); echo "patched $1"
  else echo "already patched: $1"; fi
}
apply lib/N64ModernRuntime patches/N64ModernRuntime.patch
apply lib/N64ModernRuntime/N64Recomp patches/N64Recomp.patch
apply lib/rt64 patches/rt64.patch
apply lib/rt64/src/contrib/plume patches/rt64-plume.patch
apply lib/rt64/src/contrib/zstd patches/rt64-zstd.patch
echo "Dependencies ready in lib/."
