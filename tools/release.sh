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
FIRMWARE=(albumdisplay-firmware.bin albumdisplay-firmware-esp32-s3.bin)  # classic ESP32, ESP32-S3: the order write_manifest.py takes
PY="${PYTHON:-python}"
KEYS_DIR="${ALBUM_KEYS_DIR:-$USERPROFILE/album-display-keys}"
GRADLE_FILE="$ROOT/android/app/build.gradle.kts"
CONFIG_FILE="$ROOT/firmware/include/config.h"
APK_BUILT="$ROOT/android/app/build/outputs/apk/release/app-release.apk"
APK_UNSIGNED="$ROOT/android/app/build/outputs/apk/release/app-release-unsigned.apk"

die() { echo "release: $*" >&2; exit 1; }

# The committed public key in the firmware must be the half of the signing key; otherwise every display refuses the update.
check_key_matches_firmware() {
  [ -f "$KEYS_DIR/firmware-signing-key.pem" ] || die "firmware-signing-key.pem not found in the key folder (set ALBUM_KEYS_DIR)"
  [ "$("$PY" "$TOOLS/pubkey_header.py" "$(cygpath -m "$KEYS_DIR")/firmware-signing-key.pem" | tr -d '\r')" \
    = "$(tr -d '\r' < "$ROOT/firmware/include/update_pubkey.h")" ] \
    || die "the signing key in the key folder does not match firmware/include/update_pubkey.h; displays would refuse the update (wrong key folder?)"
}

# /c/Users/x/y -> /mnt/c/Users/x/y (for WSL)
wsl_path() { echo "/mnt/$(echo "$1" | sed 's#^/\(.\)/#\1/#')"; }

build() {
  cd "$ROOT"
  git diff --quiet && git diff --cached --quiet || die "tracked files have uncommitted changes; commit them first"
  [ -z "${PLATFORMIO_BUILD_FLAGS:-}" ] || die "PLATFORMIO_BUILD_FLAGS is set in the environment and would be compiled into the release; unset it"
  [ -z "$(git status --porcelain --untracked-files=all -- firmware/src firmware/include firmware/lib android/app/src)" ] \
    || die "untracked files in firmware/src, firmware/include, firmware/lib or android/app/src would be built into the release; commit, ignore or remove them"
  local head; head="$(git rev-parse HEAD)"

  local tag; tag="$("$PY" "$TOOLS/release_info.py" next-tag $( { git tag --list 'r*'; git ls-remote --tags --refs origin 2>/dev/null | sed 's#.*refs/tags/##'; } | sort -u ))"
  echo "Building $tag from ${head:0:10}"

  check_key_matches_firmware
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
  # One at a time, each copied out at once: preparing the framework for one chip empties the build folder, so building
  # both in one pio run leaves only the last image (and still reports success).
  local i envs=(release release_s3)
  for i in 0 1; do
    MSYS_NO_PATHCONV=1 wsl -d Debian -- bash "$(wsl_path "$ROOT")/tools/wsl_build.sh" run -e "${envs[$i]}"
    MSYS_NO_PATHCONV=1 wsl -d Debian -- bash -c \
      "cp ~/.pio-build/album-display/${envs[$i]}/firmware.bin '$(wsl_path "$OUT")/${FIRMWARE[$i]}'"
  done
  local fw sigs=()
  for fw in "${FIRMWARE[@]}"; do [ -s "$OUT/$fw" ] || die "$fw was not copied out"; done

  echo "== leak check"
  for fw in "${FIRMWARE[@]}"; do
    "$PY" "$TOOLS/leak_check.py" "$OUT/$fw" "$ROOT/firmware/include/secrets.h" \
      || die "leak check failed for $fw; nothing was published"
  done

  echo "== sign firmware"
  local sig
  for fw in "${FIRMWARE[@]}"; do
    sig="$("$PY" "$TOOLS/sign_firmware.py" "$OUT/$fw" "$(cygpath -m "$KEYS_DIR")/firmware-signing-key.pem")"
    "$PY" "$TOOLS/sign_firmware.py" --verify "$OUT/$fw" "$(cygpath -m "$KEYS_DIR")/firmware-signing-key.pem" "$sig" >/dev/null \
      || die "signature of $fw did not verify"
    sigs+=("$sig")
  done

  echo "== signed app"
  local apksigner; apksigner="$("$PY" "$TOOLS/verify_release.py" find-apksigner)"     || die "apksigner not found in the Android SDK build-tools (set ANDROID_HOME)"
  rm -f "$APK_BUILT" "$APK_UNSIGNED"
  (cd "$ROOT/android" && ./gradlew :app:assembleRelease)
  [ ! -e "$APK_UNSIGNED" ] || die "the app came out unsigned (keystore.properties not configured?)"
  [ -s "$APK_BUILT" ] || die "release APK not found at $APK_BUILT"
  "$apksigner" verify --print-certs "$APK_BUILT" | "$PY" "$TOOLS/verify_release.py" signer-ok     || die "the APK is not signed by exactly one signer, CN=Album Display, with the certificate pinned in tools/release-cert.sha256"
  "$PY" "$TOOLS/leak_check.py" --apk "$APK_BUILT" || die "the app contains a build-machine path; nothing was published"
  cp "$APK_BUILT" "$OUT/AlbumDisplay.apk"

  "$PY" "$TOOLS/write_manifest.py" "$tag" "$GRADLE_FILE" "$CONFIG_FILE" "$OUT/AlbumDisplay.apk" \
    "$OUT/${FIRMWARE[0]}" "${sigs[0]}" "$OUT/${FIRMWARE[1]}" "${sigs[1]}" "$OUT/manifest.json"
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
  check_key_matches_firmware
  "$PY" "$TOOLS/verify_release.py" files "$(cygpath -m "$OUT")" "$(cygpath -m "$KEYS_DIR")/firmware-signing-key.pem"     || die "the files in release-out/ no longer match manifest.json; build again"
  local tag; tag="$("$PY" "$TOOLS/release_info.py" field "$OUT/manifest.json" tag)"
  local notes; notes="$("$PY" "$TOOLS/release_info.py" notes "$OUT/manifest.json")"

  # Everything up to the prompt only reads. Check that every later step can work, so a failure cannot leave a half-published state.
  command -v gh >/dev/null 2>&1 || die "the GitHub CLI (gh) is not installed"
  gh auth status >/dev/null 2>&1 || die "gh is not signed in; run 'gh auth login'"
  local url; url="$(git remote get-url origin 2>/dev/null)" || die "this repository has no 'origin' remote"
  url="${url%.git}"
  case "$url" in
    "https://github.com/$REPO"|"git@github.com:$REPO"|"ssh://git@github.com/$REPO") ;;
    *) die "origin is not the $REPO repository" ;;
  esac
  local head; head="$(git rev-parse HEAD)"
  local local_tag="" remote_tag="" remote_out
  local_tag="$(git rev-parse -q --verify "refs/tags/$tag^{commit}" || true)"
  remote_out="$(git ls-remote --tags origin "refs/tags/$tag" "refs/tags/$tag^{}")" || die "could not read the tags on origin"
  remote_tag="$(echo "$remote_out" | tail -n 1 | cut -f1)"
  # A tag already at HEAD is a publish that got as far as the tag: the tag steps are skipped, the release is still made.
  [ -z "$local_tag" ] || [ "$local_tag" = "$head" ] || die "tag $tag already exists and does not point at HEAD"
  [ -z "$remote_tag" ] || [ "$remote_tag" = "$head" ] || die "tag $tag already exists on origin and does not point at HEAD"
  if gh release view "$tag" --repo "$REPO" >/dev/null 2>&1; then die "the GitHub release $tag already exists"; fi

  read -r -p "Publish $tag to $REPO? [y/N] " answer
  [ "$answer" = "y" ] || { echo "Nothing published."; exit 1; }

  git push origin master
  [ -n "$local_tag" ] || git tag "$tag"
  [ -n "$remote_tag" ] || git push origin "$tag"
  printf '%s\n' "$notes" > "$OUT/release-notes.txt"
  if ! gh release create "$tag" "$OUT/AlbumDisplay.apk" "${FIRMWARE[@]/#/$OUT/}" "$OUT/manifest.json" \
      --repo "$REPO" --title "$tag" --notes-file "$OUT/release-notes.txt"; then
    echo "release: creating the GitHub release failed. master and tag $tag are already pushed; nothing else needs redoing." >&2
    echo "Finish by hand with:" >&2
    echo "  (cd \"$OUT\" && gh release create $tag AlbumDisplay.apk ${FIRMWARE[*]} manifest.json --repo $REPO --title $tag --notes-file release-notes.txt)" >&2
    exit 1
  fi
}

case "${1:-}" in
  build) build ;;
  publish) publish ;;
  *) echo "usage: tools/release.sh build|publish" >&2; exit 2 ;;
esac
