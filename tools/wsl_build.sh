#!/bin/bash
# Mirror firmware/ from this repo into ~/album-display/firmware (a space-free path, which pioarduino
# needs) and run pio there. Run inside WSL, or from Git Bash:
#   MSYS_NO_PATHCONV=1 wsl -d Debian -- bash "/mnt/c/.../tools/wsl_build.sh" [pio args...]
# Default: run -e esp32dev. Extra args go to pio; PLATFORMIO_BUILD_FLAGS is passed through.
set -o pipefail
SRC="$(cd "$(dirname "$0")/../firmware" && pwd)/"
DST="$HOME/album-display/firmware/"
mkdir -p "$DST"
rsync -a --delete \
  --exclude .pio --exclude managed_components --exclude .dummy \
  --exclude CMakeLists.txt --exclude dependencies.lock \
  --exclude sdkconfig.defaults --exclude 'sdkconfig.*' \
  "$SRC" "$DST" || { echo "rsync failed"; exit 1; }
export USERPROFILE="$HOME"   # platformio.ini build_dir uses ${sysenv.USERPROFILE}
export PLATFORMIO_BUILD_FLAGS   # no-op if unset; kept explicit so it is passed through
PIO="$HOME/.pio-venv/bin/pio"
[ $# -eq 0 ] && set -- run -e esp32dev
start=$(date +%s)
"$PIO" "$@" -d "$DST"
code=$?
echo "pio exit $code in $(( $(date +%s) - start )) s"
if [ "$1" = run ] && [ $code -eq 0 ]; then
  for e in esp32dev release release_s3; do
    f="$HOME/.pio-build/album-display/$e/firmware.bin"
    [ -f "$f" ] && echo "built: $f ($(stat -c %s "$f") B)"
  done
fi
exit $code
