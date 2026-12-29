#!/usr/bin/env bash
# Tests the contract together with the named system folders only, in a private copy,
# so that a half-written file in another folder does not stop your run.
#   tools/test.sh               the contract alone
#   tools/test.sh fuel          contract + src/fuel
#   tools/test.sh city foot     contract + src/city + src/foot
# At most 4 runs at once on this PC: the script waits for a free slot.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BLOOD="${BLOOD:-/c/Users/Caldor/AppData/Local/Programs/Blood/bin/blood.exe}"
export PATH="$PATH:/c/Program Files/LLVM/bin"
export BLOOD_CC="${BLOOD_CC:-C:/Program Files/LLVM/bin/clang.exe}"
BASE="${TMPDIR:-/tmp}/oc-blood-test"
export OC_ROOT="$(cd "$ROOT" && pwd -W 2>/dev/null || pwd)"
mkdir -p "$BASE"
slot=""
for try in $(seq 1 90); do
  for n in 1 2 3 4; do
    d="$BASE/slot$n"
    # A slot older than 15 minutes belongs to a run that died.
    if [ -d "$d" ] && [ -n "$(find "$d" -maxdepth 0 -mmin +15 2>/dev/null)" ]; then rmdir "$d" 2>/dev/null; fi
    if mkdir "$d" 2>/dev/null; then slot="$d"; break; fi
  done
  [ -n "$slot" ] && break
  sleep 10
done
[ -n "$slot" ] || { echo "test.sh: no free slot after 15 minutes" >&2; exit 3; }
name="t-$(echo "contract $*" | tr ' /' '--')"
work="$BASE/$name"
trap 'rmdir "$slot" 2>/dev/null' EXIT
rm -rf "$work"
mkdir -p "$work/src"
cp -r "$ROOT/src/contract" "$work/src/"
for s in "$@"; do
  [ -d "$ROOT/src/$s" ] || { echo "test.sh: no folder src/$s" >&2; exit 2; }
  cp -r "$ROOT/src/$s" "$work/src/"
done
printf 'Package {\n    name: "opencity"\n    version: "0.1.0"\n}\n' > "$work/package.blood"
cd "$work" || exit 1
# check compiles everything; test only compiles what the tests reach.
timeout 600 "$BLOOD" check < /dev/null 2>&1 && timeout 600 "$BLOOD" test < /dev/null 2>&1
