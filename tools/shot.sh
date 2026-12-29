#!/usr/bin/env bash
# Builds nothing: runs opencity.exe hidden and silent for some frames and writes a PNG of the last one.
#   tools/shot.sh out.png [frames] [more options of the game]
set -u
cd "$(dirname "$0")/.." || exit 1
out="$1"; frames="${2:-120}"; shift; [ $# -gt 0 ] && shift
mkdir -p shots
rm -f shots/last.bmp
timeout 300 ./opencity.exe --frames "$frames" --shot shots/last.bmp --hidden --mute --stats "$@" < /dev/null
[ -f shots/last.bmp ] || { echo "shot.sh: no picture" >&2; exit 1; }
powershell -NoProfile -Command "Add-Type -AssemblyName System.Drawing; \$i=[System.Drawing.Image]::FromFile((Resolve-Path 'shots/last.bmp')); \$i.Save((Join-Path (Get-Location) '$out'), [System.Drawing.Imaging.ImageFormat]::Png); \$i.Dispose()"
