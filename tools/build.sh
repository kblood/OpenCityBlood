#!/usr/bin/env bash
# Builds the whole game: opencity.exe in the repository folder.
cd "$(dirname "$0")/.." || exit 1
export PATH="$PATH:/c/Program Files/LLVM/bin"
export BLOOD_CC="${BLOOD_CC:-C:/Program Files/LLVM/bin/clang.exe}"
"${BLOOD:-/c/Users/Caldor/AppData/Local/Programs/Blood/bin/blood.exe}" build -o opencity.exe < /dev/null
