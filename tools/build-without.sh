#!/usr/bin/env bash
# Builds the game in a private copy with the named systems replaced by their empty stubs
# (for when they are being written):   tools/build-without.sh traffic police
cd "$(dirname "$0")/.." || exit 1
ROOT="$(pwd -W 2>/dev/null || pwd)"
export PATH="$PATH:/c/Program Files/LLVM/bin"
export BLOOD_CC="${BLOOD_CC:-C:/Program Files/LLVM/bin/clang.exe}"
W="${TMPDIR:-/tmp}/oc-blood-build"
rm -rf "$W"; mkdir -p "$W"
cp -r src native package.blood "$W/"
for s in "$@"; do
  rm -rf "$W/src/$s"; mkdir -p "$W/src/$s"
  git show "83265c0:src/$s/system.blood" > "$W/src/$s/system.blood"
done
cd "$W" && "${BLOOD:-/c/Users/Caldor/AppData/Local/Programs/Blood/bin/blood.exe}" build -o "$ROOT/opencity.exe" < /dev/null
