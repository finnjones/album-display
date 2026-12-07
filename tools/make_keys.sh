#!/bin/bash
# Make the release signing keys, outside the repo. Run once:
#   tools/make_keys.sh <dir>
# Creates in <dir> (and refuses to run if any of them already exists):
#   firmware-signing-key.pem    ECDSA P-256 private key that signs firmware
#   albumdisplay-release.jks    Android release keystore (alias albumdisplay)
#   keystore.properties         what Gradle reads to sign the app
# Prints file names only, never a password. Keep <dir> private and backed up:
# losing either key means the display or phones can no longer be updated.
set -e

[ $# -eq 1 ] || { echo "usage: $0 <dir>"; exit 2; }
DIR="$1"
PEM="$DIR/firmware-signing-key.pem"
JKS="$DIR/albumdisplay-release.jks"
PROPS="$DIR/keystore.properties"

for f in "$PEM" "$JKS" "$PROPS"; do
  [ -e "$f" ] && { echo "refusing to overwrite existing $(basename "$f")"; exit 1; }
done

# From here until the success message, any failure, Ctrl-C or kill removes the three files
# this run may have made (the check above proved none existed before), so a half-finished
# run never blocks the next one. The directory itself is left alone.
cleanup() { rm -f "$PEM" "$JKS" "$PROPS"; }
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

KEYTOOL=""
if [ -n "$JAVA_HOME" ] && [ -x "$JAVA_HOME/bin/keytool.exe" ]; then KEYTOOL="$JAVA_HOME/bin/keytool.exe"
elif [ -n "$JAVA_HOME" ] && [ -x "$JAVA_HOME/bin/keytool" ]; then KEYTOOL="$JAVA_HOME/bin/keytool"
elif [ -x "/c/Program Files/Android/Android Studio/jbr/bin/keytool.exe" ]; then
  KEYTOOL="/c/Program Files/Android/Android Studio/jbr/bin/keytool.exe"
elif command -v keytool >/dev/null 2>&1; then KEYTOOL="$(command -v keytool)"
else echo "keytool not found (set JAVA_HOME)"; exit 1
fi

mkdir -p "$DIR"
ABS_DIR="$(cd "$DIR" && pwd)"
if command -v cygpath >/dev/null 2>&1; then ABS_DIR="$(cygpath -m "$ABS_DIR")"; fi

openssl ecparam -name prime256v1 -genkey -noout -out "$PEM"

# One random password for store and key (a PKCS12 keystore needs them equal).
# It goes to keytool through the environment so it never shows in a process list.
KS_PASS="$(openssl rand -hex 16)"
export KS_PASS
"$KEYTOOL" -genkeypair -keystore "$JKS" -storetype PKCS12 -alias albumdisplay \
  -keyalg RSA -keysize 4096 -validity 10000 -dname "CN=Album Display" \
  -storepass:env KS_PASS -keypass:env KS_PASS >/dev/null 2>&1 \
  || { echo "keytool failed"; exit 1; }

umask 077
{
  echo "storeFile=$ABS_DIR/albumdisplay-release.jks"
  echo "storePassword=$KS_PASS"
  echo "keyAlias=albumdisplay"
  echo "keyPassword=$KS_PASS"
} > "$PROPS"
unset KS_PASS

trap - EXIT INT TERM   # finished: keep the files
echo "created:"
echo "  firmware-signing-key.pem"
echo "  albumdisplay-release.jks"
echo "  keystore.properties"
