# QR setup — device acceptance

Date: 2026-12-07. Display firmware `7e44619` (master), app `5a8a890` (branch `android-app`).
Design: `docs/superpowers/specs/2026-12-04-qr-setup-and-vinyl-lounge-design.md`.

## Result

**Setup by scanning the QR code works end to end on the real display.** The owner scanned the code,
entered the home Wi-Fi, signed in to Spotify and the first album cover appeared, with no codes typed
and no restart of the display. Owner's words: "ok it is working".

Timeline of the passing run, from the display's own serial log:

| Time | Event |
|---|---|
| 18:34:06 | Wi-Fi details received (QR leaves the panel) |
| 18:34:07 | Display online on the home Wi-Fi |
| 18:34:20 | Setup hotspot closed (13 s after going online); local API listening on port 80 |
| 18:34:34 | Spotify link received from the app |
| 18:34:38 | First cover shown |

QR as shown: version 2 (25×25), scale 2, whole panel lit, `SETUP_BRIGHTNESS_PCT` left at 10 %.
On the display's normal power supply it scanned at the first try. No brightness or refresh change
was needed.

## What it took to get there

This was the first time a full first-time setup had been run on real hardware, and it found faults
that the unit tests (which use a fake provisioner) could not:

1. **QR would not scan: panel not powered.** The ESP32 was on the PC's USB cable only, so the panel
   was back-fed at too low a voltage and showed the code as very dim red (red LEDs light at about
   2 V, green and blue need about 3 V). Not a software fault. On the normal 5 V supply the code is
   white and scans.
2. **Local API dead after a first-time setup until a restart** (pre-existing). The provisioning
   hotspot's own HTTP server holds port 80 at boot, so `WebServer.begin()` failed silently and was
   never retried. Fixed in `8387ae2`: the local API listens only while the setup hotspot is down, and
   provisioning asks for the port before any hotspot start. Proven on the display: `GET /info` and
   `GET /state` answered straight after setup with no restart.
3. **App could never read the display's key** (pre-existing). The Espressif Android library
   (lib-2.4.4) drops the phone's hotspot connection the moment the display reports Wi-Fi connected,
   and on every failure result too. The app read the key *after* success, so the request had nowhere
   to go and setup fell back to the first screen with "Couldn't finish setup with the display".
   Fixed in `ba712d9`: the key is read right after the secure session opens, before Wi-Fi is sent.
4. **Retry after a wrong Wi-Fi password was a dead end** (same library behaviour, found by reading).
   Fixed in `5a8a890`: the app rejoins the hotspot and opens a new session before sending again.
5. **Hotspot lingered 30 s after success** once the key is read early. Fixed in `7e44619`: it closes
   12 s after success when the key was already read (the phone polls status every 5 s).
6. **Empty key request** hardened in `91e5f94` (ESP-IDF `sec1_decrypt` does `malloc(0)`, which fails).
   A real weakness, but not the cause of the failures seen.

## Cover change speed (same day, firmware `33f12ce`)

Right after setup the owner timed about 25 s for a cover to appear and asked for "almost instant".
The serial log showed where it went: a 30 s wait between checks when nothing was playing, a check
every ~5.8 s while playing, and ~2.5 s to fetch each cover (nearly all of it the TLS handshake to
`i.scdn.co`).

Changed, at the owner's request (this overrides the original spec's 5 s poll and TLS-for-covers):

- Spotify is polled about once a second while playing and every two seconds otherwise, measured
  start to start with a 250 ms minimum gap. Error backoff, `Retry-After` and "panel off → no
  polling" are unchanged.
- Covers are fetched from `i.scdn.co` over plain HTTP, with HTTPS as the fallback. Only that exact
  host is ever fetched without TLS, and never with credentials. A cover that fails to download is
  not retried for 15 s.

Measured on the display after the update: polls about 1.0–1.1 s apart; a track change was detected
and the new cover shown within the same second (cover fetch 314 ms, shown 574 ms after detection,
was ~2.7 s). Heap low-water during a cover fetch rose from 3.7 KB to 34 KB. In the first minute:
37 polls, no failures, no rate limiting, no HTTPS fallbacks.

Owner's verdict after skipping tracks: "just tested its perfect".

Not yet known: whether Spotify rate-limits a display polling once a second for hours (the firmware
backs off if it does), and how the 2 s idle cadence feels when starting music from silence.

## Not checked on the device

- Phone model and scanning distance were not recorded.
- The app's new look (Home, Schedule, Settings, setup) in light and dark mode: the owner has not
  given feedback yet.
- Wrong Wi-Fi password followed by a correct one (fix 4) — covered by unit tests only.
- The fallback hotspot / Change Wi-Fi path with the port-80 fix (fix 2, other direction).
- The "connect to device" dialog with Location switched off.

## Follow-ups

- A display that has joined Wi-Fi cannot be put back into setup mode if the app has lost its key:
  there is no button or other local reset. During this test it was reset over HTTP with a key read
  from the dev build's serial log. Worth a proper reset path.
- Over-Wi-Fi firmware updates still drop out intermittently (one of three uploads today failed at
  about 35 % and succeeded on retry).
- The Espressif Android library logs the hotspot name and password with `Log.d`; strip in release.
- A single failed Spotify request still triggers a 30 s backoff, which now stands out against the
  one-second polling (two such stalls were seen on the old firmware in three minutes of playback).
- The design spec still says "poll every 5 s" and "covers over TLS"; it should be brought in line.
- The setup QR is built at boot even when Wi-Fi is already saved (harmless).
