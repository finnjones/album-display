# Album Display

A 64x64 LED panel run by an ESP32 or ESP32-S3 board that shows the cover of whatever is playing on Spotify, plus the
Android app that sets it up and controls it.

## Releases

The Releases page holds the app (`AlbumDisplay.apk`) and the display firmware
(`albumdisplay-firmware.bin` for the classic ESP32 board, `albumdisplay-firmware-esp32-s3.bin` for the ESP32-S3
board; neither runs on the other) for the owner's own display and phone. Each release also has a
`manifest.json` that the app reads. These files are published so the app can update itself; they
are not a supported product for anyone else.

## How updating works

Open the app. When a newer release exists it says so on the home screen. Updating the app is a
normal Android install. Updating the display is done from the app too: it downloads the new
firmware for that display's board, checks it, sends it over the home network, and the display restarts. The
display only accepts firmware signed with the owner's private key, so a file from anywhere else is
refused.

## Recovery

- **New router, or a changed Wi-Fi name or password:** unplug the display and plug it back in. When it has
  not reached its Wi-Fi for about 5 minutes it shows a code. In the app: Settings, "Change Wi-Fi", scan it.
- **Lost phone, or the app was uninstalled:** a display that has lost its app cannot be reset over
  Wi-Fi. Connect it to the PC with a USB cable, erase it and flash it again.
- **Lost app signing key:** uninstall the app, install one signed with a new key, and set the
  display up again.
- **Lost firmware signing key:** the display will no longer accept updates, so reflash it over the
  USB cable with firmware that carries a new public key.

## Keys

The two signing keys (firmware and app) are kept in the key folder on the build PC, outside this
repository. They must be backed up somewhere safe. They are never committed, and losing either one
means the display or the phone can no longer be updated in place.

## Licences

See `THIRD_PARTY_NOTICES.md` for the libraries used.
