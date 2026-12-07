#!/bin/bash
# Build and publish a release of the app and the display firmware.
#   tools/release.sh build     check, build, sign, write release-out/ and print a summary. Uploads nothing.
#   tools/release.sh publish   push master, tag, and create the GitHub Release (asks first).
# Keys live in the key folder on the build PC: env ALBUM_KEYS_DIR, default $USERPROFILE/album-display-keys.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TOOLS="$ROOT/tools"
OUT="$ROOT/release-out"
REPO="finnjones/album-display"
PY="${PYTHON:-python}"
KEYS_DIR="${ALBUM_KEYS_DIR:-$USERPROFILE/album-display-keys}"
GRADLE_FILE="$ROOT/android/app/build.gradle.kts"
CONFIG_FILE="$ROOT/firmware/include/config.h"
APK_BUILT="$ROOT/android/app/build/outputs/apk/release/app-release.apk"
APK_UNSIGNED="$ROOT/android/app/build/outputs/apk/release/app-release-unsigned.apk"

die() { echo "release: $*" >&2; exit 1; }

# /c/Users/x/y -> /mnt/c/Users/x/y (for WSL)
wsl_path() { echo "/mnt/$(echo "$1" | sed 's#^/\(.\)/#\1/#')"; }

build() {
  cd "$ROOT"
  git diff --quiet && git diff --cached --quiet || die "tracked files have uncommitted changes; commit them first"
  local head; head="$(git rev-parse HEAD)"

  local tag; tag="$("$PY" "$TOOLS/release_info.py" next-tag $( { git tag --list 'r*'; git ls-remote --tags --refs origin 2>/dev/null | sed 's#.*refs/tags/##'; } | sort -u ))"
  echo "Building $tag from ${head:0:10}"

  [ -f "$KEYS_DIR/firmware-signing-key.pem" ] || die "firmware-signing-key.pem not found in the key folder (set ALBUM_KEYS_DIR)"
  [ -f "$ROOT/firmware/include/secrets.h" ] || die "firmware/include/secrets.h is needed for the leak check"

  if [ "$tag" != "r1" ]; then
    local prev="r$(( ${tag#r} - 1 ))" tmp; tmp="$(mktemp -d)"
    gh release download "$prev" --repo "$REPO" -p manifest.json -D "$tmp" || die "could not fetch manifest.json of $prev"
    "$PY" "$TOOLS/release_info.py" check-rising "$GRADLE_FILE" "$CONFIG_FILE" "$tmp/manifest.json" \
      || die "raise the app versionCode or FIRMWARE_BUILD before releasing"
    rm -rf "$tmp"
  fi

  echo "== firmware tests"
  (cd "$ROOT/firmware" && "$USERPROFILE/.platformio/penv/Scripts/pio.exe" test -e native)
  echo "== app tests"
  export JAVA_HOME="${JAVA_HOME:-/c/Program Files/Android/Android Studio/jbr}"
  (cd "$ROOT/android" && ./gradlew :app:testDebugUnitTest)

  rm -rf "$OUT"; mkdir -p "$OUT"
  echo "== release firmware (WSL)"
  MSYS_NO_PATHCONV=1 wsl -d Debian -- bash "$(wsl_path "$ROOT")/tools/wsl_build.sh" run -e release
  MSYS_NO_PATHCONV=1 wsl -d Debian -- bash -c 'cp "$HOME/.pio-build/album-display/release/firmware.bin" "$1"' _ \
    "$(wsl_path "$OUT")/albumdisplay-firmware.bin"
  [ -s "$OUT/albumdisplay-firmware.bin" ] || die "release firmware image was not copied out"

  echo "== leak check"
  "$PY" "$TOOLS/leak_check.py" "$OUT/albumdisplay-firmware.bin" "$ROOT/firmware/include/secrets.h" \
    || die "leak check failed; nothing was published"

  echo "== sign firmware"
  local sig; sig="$("$PY" "$TOOLS/sign_firmware.py" "$OUT/albumdisplay-firmware.bin" "$(cygpath -m "$KEYS_DIR")/firmware-signing-key.pem")"
  "$PY" "$TOOLS/sign_firmware.py" --verify "$OUT/albumdisplay-firmware.bin" "$(cygpath -m "$KEYS_DIR")/firmware-signing-key.pem" "$sig" >/dev/null \
    || die "signature did not verify"

  echo "== signed app"
  local apksigner; apksigner="$("$PY" "$TOOLS/verify_release.py" find-apksigner)"     || die "apksigner not found in the Android SDK build-tools (set ANDROID_HOME)"
  rm -f "$APK_BUILT" "$APK_UNSIGNED"
  (cd "$ROOT/android" && ./gradlew :app:assembleRelease)
  [ ! -e "$APK_UNSIGNED" ] || die "the app came out unsigned (keystore.properties not configured?)"
  [ -s "$APK_BUILT" ] || die "release APK not found at $APK_BUILT"
  "$apksigner" verify --print-certs "$APK_BUILT" | "$PY" "$TOOLS/verify_release.py" signer-ok     || die "the APK is not signed by CN=Album Display"
  cp "$APK_BUILT" "$OUT/AlbumDisplay.apk"

  "$PY" "$TOOLS/write_manifest.py" "$tag" "$GRADLE_FILE" "$CONFIG_FILE" "$OUT/AlbumDisplay.apk" \
    "$OUT/albumdisplay-firmware.bin" "$sig" "$OUT/manifest.json"
  [ "$(git rev-parse HEAD)" = "$head" ] || die "HEAD moved during the build; build again"
  git diff --quiet && git diff --cached --quiet || die "tracked files changed during the build; build again"
  printf '%s\n' "$head" > "$OUT/BUILD_COMMIT"

  echo
  "$PY" "$TOOLS/release_info.py" summary "$OUT/manifest.json"
  echo "commit:    $head"
  echo "leak check: clean"
  echo "Built in release-out/. Nothing has been uploaded; run 'tools/release.sh publish' to publish."
}

publish() {
  cd "$ROOT"
  [ -f "$OUT/manifest.json" ] && [ -f "$OUT/BUILD_COMMIT" ] || die "no build in release-out/; run 'tools/release.sh build' first"
  [ "$(cat "$OUT/BUILD_COMMIT")" = "$(git rev-parse HEAD)" ] || die "release-out/ was built from a different commit than HEAD; build again"
  git diff --quiet && git diff --cached --quiet || die "tracked files have uncommitted changes"
  [ "$(git branch --show-current)" = master ] || die "publish only from the master branch"
  [ -f "$KEYS_DIR/firmware-signing-key.pem" ] || die "firmware-signing-key.pem not found in the key folder (set ALBUM_KEYS_DIR)"
  "$PY" "$TOOLS/verify_release.py" files "$(cygpath -m "$OUT")" "$(cygpath -m "$KEYS_DIR")/firmware-signing-key.pem"     || die "the files in release-out/ no longer match manifest.json; build again"
  local tag; tag="$("$PY" "$TOOLS/release_info.py" field "$OUT/manifest.json" tag)"
  local notes; notes="$("$PY" "$TOOLS/release_info.py" notes "$OUT/manifest.json")"

  read -r -p "Publish $tag to $REPO? [y/N] " answer
  [ "$answer" = "y" ] || { echo "Nothing published."; exit 1; }

  git push origin master
  git tag "$tag"
  git push origin "$tag"
  gh release create "$tag" "$OUT/AlbumDisplay.apk" "$OUT/albumdisplay-firmware.bin" "$OUT/manifest.json" \
    --repo "$REPO" --title "$tag" --notes "$notes"
}

case "${1:-}" in
  build) build ;;
  publish) publish ;;
  *) echo "usage: tools/release.sh build|publish" >&2; exit 2 ;;
esac
