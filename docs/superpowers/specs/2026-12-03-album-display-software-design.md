# Album display: software design

Date: 2026-12-03
Status: approved by the owner, 2026-12-03

## Intent

A 64×64 LED panel sits in a room as an ambient display. It shows the cover of
the album most recently played on the owner's Spotify account, and keeps
showing it after the music stops. It goes dark at night on a schedule so it
never lights the room while people sleep. An Android app is the remote
control: first-time setup, Spotify sign-in, brightness, the schedule, and
turning it on or off by hand.

The hardware already exists (see "Hardware this runs on"). This document
covers only the software: ESP32 firmware and the Android app.

## Goals

1. The panel shows the current or most recently played album cover from one
   Spotify account, within about 5 seconds of the track changing.
2. It does this whatever device is playing (phone, laptop, speaker). The
   phone does not need to be on or running the app.
3. The panel turns itself off and on at times set from the phone. This
   works with the phone switched off and after a power cut.
4. From the phone, on the home Wi-Fi: brightness, schedule, turn on/off now,
   see what is showing, re-link Spotify.
5. First-time setup from the phone: join the display to Wi-Fi, sign in to
   Spotify, done. No PC needed for setup.
6. Firmware can be updated over Wi-Fi (the pod closes over the ESP32, so USB
   is only available for the very first flash).

## Non-goals

- Home Assistant or ESPHome (explicitly dropped).
- Control from outside the home Wi-Fi; no cloud server of our own.
- Playback control (play/pause/skip) from the app or the display.
- More than one Spotify account per display, or more than one display per app
  (the app should not make a second display impossible later, but it is not
  built or tested).
- iOS app, Play Store release. The app is sideloaded for personal use.
- Showing track text, clocks, animations or anything other than the cover.

## Anti-goals (would count as failure even if everything else works)

- The panel lights up at night: after a power cut, a Wi-Fi outage, a crash
  or reboot, or a Spotify error. Fail dark, never fail bright.
- The panel exceeds the 50% brightness cap the power supply was sized for.
- The display stops updating silently and permanently because a Spotify
  login key expired or rotated and wasn't saved.

## Hardware this runs on (fixed, from the hardware notes)

- Panel: 64×64 P3, 192 mm, HUB75E (16-pin, needs the E address line).
- ESP32 dev board, USB-C, 54 × 28 mm. From its spec sheet: classic ESP32
  (Bluetooth 4.2 BR/EDR + BLE, so not an S2/S3/C3), 32 Mbit = **4 MB flash**,
  and no PSRAM listed. The owner reports it is sold as the "N4xx" model:
  N4 = 4 MB flash; PSRAM variants carry an R code (e.g. N4R8), so this
  agrees with no PSRAM. Plan for 520 KB internal RAM and no PSRAM; if
  `ESP.getPsramSize()` reports any, that is a bonus, not a dependency.
  Pin-by-pin wiring is in the owner's hardware notes; the
  firmware takes the pin map from that table as one config block. The
  notes also record that red and blue are swapped on this panel; the
  firmware has a colour-order setting for it.
- Shared 5 V from a USB-C board feeding panel and ESP32. Brightness is capped
  at 50% in firmware to stay inside the supply.
- Enclosure: the pod closes over the ESP32. Assume no reachable button.
  Everything after the first USB flash goes over Wi-Fi.

## Approaches considered

1. **Home Wi-Fi only (chosen).** The ESP32 does all the real work: it holds
   the Spotify login key, checks Spotify itself, fetches and draws the cover,
   keeps time from the internet and runs the schedule. The Android app finds
   the display on the local network and is a remote control plus setup tool.
   Nothing to host or pay for. Settings can only be changed while on the home
   Wi-Fi.
2. **Cloud relay.** A small server holds the key and settings; phone and
   display both talk to it. Allows control from anywhere, but adds a server to
   run, secure and keep alive, for little gain on a one-room display.
3. **No app; ESP32 serves a settings web page.** Dropped: the owner wants an
   Android app, and Spotify's sign-in rules (redirects must be HTTPS or
   loopback) make sign-in from a page served by the ESP32 awkward.

The owner picked approach 1.

## Decided by the owner

- Custom firmware plus a custom Android app; no Home Assistant.
- The ESP32 holds the long-lived Spotify login key and polls Spotify itself.
- Use the 64×64 cover image Spotify already provides, rather than
  downscaling a larger one.
- Keep showing the last album when nothing is playing.
- Schedule-driven night off, and brightness control, from the phone.
- Turning the panel on by hand at night lasts one hour, then it goes dark.

## Design

### Overall shape

```
 Spotify accounts service ◄──(one-time sign-in, PKCE)── Android app
          │                                                  │
          │ refresh login key                                │ local HTTP API
          ▼                                                  ▼   (home Wi-Fi)
 Spotify Web API ◄──(poll currently playing)── ESP32 firmware ──► HUB75 panel
 Spotify image CDN ◄──(fetch 64×64 JPEG)──────┘
```

### Spotify access

- One Spotify developer app, registered by the owner (free). It stays in
  development mode; only allow-listed Spotify accounts can sign in, which is
  fine for one household.
- Sign-in uses Authorization Code with PKCE, so no client secret exists
  anywhere: not in the app, not on the ESP32.
- Scopes: `user-read-currently-playing`, `user-read-recently-played`.
- The app runs the sign-in in a browser tab (Custom Tabs, e.g. via the
  AppAuth library), receives the code on a custom-scheme redirect
  (e.g. `albumdisplay://spotify-callback`), exchanges it for tokens, and sends
  the refresh token, client ID and token endpoint to the ESP32. The app then
  discards the refresh token; the ESP32 is its only holder.
- The ESP32 refreshes the access token itself (`POST /api/token`,
  `grant_type=refresh_token`, client ID, no secret). Spotify may return a
  new refresh token on refresh; the firmware must save it to flash before
  using the new access token. Losing a rotated refresh token breaks the
  display until re-link, which is an anti-goal.
- If refresh fails with `invalid_grant`, the display marks itself
  "Spotify needs re-linking", keeps showing the last cover, and the app shows
  a re-link prompt.

**Day-one check (before building anything else):** Spotify has changed the
rules for development-mode apps several times. Register the app, do one PKCE
sign-in by hand, and confirm that `GET /v1/me/player/currently-playing`
returns album images and that refresh works without a secret. If the rules
have shifted (account type, user limits, endpoint access), stop and revisit
this section.

### What the display shows

- Poll `GET /v1/me/player/currently-playing`:
  - every 5 s while something is playing;
  - every 30 s while paused or nothing is playing;
  - not at all while the schedule has the panel off. On waking, do one poll
    immediately.
- Respect `429 Retry-After`. Back off on network errors (30 s, doubling to
  5 min).
- Pick the album: for tracks, `item.album`; for podcast episodes, the show's
  image. Local files and anything with no image leave the current cover in
  place.
- Track "what's showing" by album ID (or show ID). Only fetch a new image
  when that ID changes.
- From the item's `images` array, take the 64×64 entry. If none is exactly
  64 px wide, take the smallest and scale it to 64×64 on the device.
- On boot, and when `currently-playing` returns nothing, ask
  `GET /v1/me/player/recently-played?limit=1` once, so a freshly powered
  display shows the last album rather than a blank or stale one.
  *2026-12-21, firmware 0.4.3: that answer now replaces a cover only if it was played after the cover on the panel
  was last seen playing (`firmware/src/core/cover_recency.h`). The history lists only music played for a while and
  can lag, so it used to put back an older album, after a restart or once Spotify stopped reporting a player.*
- The last cover's raw pixels (64×64×RGB565, 8 KB) and its album ID are saved
  to flash, so after a power cut the last cover is back immediately, before
  Wi-Fi is up.
- Nothing played yet (fresh setup): show a simple dim placeholder pattern so
  the owner can see the panel works. Not text.

### Image pipeline on the ESP32

1. Download the JPEG over HTTPS into RAM (a 64×64 JPEG is a few KB).
2. Decode with a small JPEG decoder (e.g. TJpg_Decoder / TJpgDec). If decode
   fails (e.g. a progressive JPEG), keep the previous cover and log it.
3. Convert to the panel's colour format with gamma correction, so dark
   colours aren't washed out. Apply the red/blue swap setting.
4. Write into the back buffer and swap, so a cover change is one clean frame,
   not a visible redraw.

### Panel driver and brightness

- Driver: ESP32-HUB75-MatrixPanel-DMA, configured for 64×64 with the E line
  and the pin map from the hardware notes.
- Brightness setting is 0–100% in the app and maps to 0–50% of the panel's
  real maximum. The 50% ceiling is a compile-time constant, not a setting.
- "Off" means the panel is blanked (brightness 0 and a black frame), not that
  the ESP32 sleeps; it must keep Wi-Fi up to stay controllable and to wake on
  schedule.

### Time and schedule

- Time from NTP. The app sends the phone's time zone as a POSIX TZ string
  (Android gives the IANA ID; the app converts it), so daylight saving is
  handled on the device.
- Schedule (owner's request; exact shape is the designer's call): one "off"
  time and one "on" time that apply every day, plus an optional "different
  times at the weekend" pair. Default: off at 22:30, on at 07:00, every day,
  weekend pair unset. The schedule can be disabled as a whole (panel then
  follows manual on/off only); a pair cannot be half-set.
- Which pair applies: a night belongs to the evening it starts. Friday and
  Saturday nights use the weekend "off" time; Saturday and Sunday mornings
  use the weekend "on" time. All other nights and mornings use the everyday
  pair. If the weekend pair is unset, the everyday pair applies on all days.
- Manual on/off from the app is an override:
  - **Manual "on" while the schedule has the panel off** (owner's decision)
    lasts one hour, or until the scheduled on-time if that comes sooner,
    then the panel goes dark again. The hour is timed from the ESP32's own
    uptime, so it works even if the clock isn't synced.
  - **Manual "off" while the schedule has the panel on** lasts until the next
    scheduled on-time (normally the next morning).
  - The app shows which is in effect ("On until 23:41", "Off until 07:00")
    and lets the owner cancel the override.
- **Fail dark:** after a reboot the panel stays off until the clock has been
  set from NTP and the schedule says it should be on. If NTP never
  succeeds, the panel stays off. A manual "on" from the app still works
  without the clock.

### Local network API (ESP32 ⇄ app)

- The ESP32 advertises itself with mDNS as `_albumdisplay._tcp` and the
  hostname `albumdisplay.local`. The app finds it with Android's NsdManager.
- Plain HTTP with JSON on port 80. Every request except `GET /info` needs a
  device key in a header. The device key is a random secret the ESP32
  generates on first setup and hands to the app over the setup channel
  (see below). This stops anything else on the Wi-Fi from changing settings
  or reading state. (No HTTPS on the LAN; accepted for a home network.)
- Endpoints (shapes are the builder's to finalise):
  - `GET /info`: name, firmware version, whether it's set up. No key needed.
  - `GET /state`: on/off and why (schedule/manual), brightness, current
    album name and ID, Spotify link status, last error, clock synced or not.
  - `GET /cover.raw` (or PNG): the 64×64 image currently showing, for the
    app's preview.
  - `PUT /settings`: brightness, schedule, time zone.
  - `POST /power`: manual on/off override.
  - `POST /spotify`: hand over client ID + refresh token. Write-only; there is
    no endpoint that returns the refresh token.
  - `DELETE /spotify`: forget the Spotify link.
  - `POST /reset`: forget Wi-Fi, Spotify and device key; return to setup.
- Settings are stored in ESP32 flash (NVS) and survive reboots.

### First-time setup

1. Owner flashes the firmware once over USB, before closing the pod.
2. With no saved Wi-Fi, the ESP32 starts Espressif's Wi-Fi provisioning over
   its own temporary hotspot (SoftAP scheme: Arduino `WiFiProv`; Android
   side, Espressif's `esp-idf-provisioning-android` library). It shows a
   "setup" pattern on the panel, dim.
   *Designer's call:* SoftAP, not Bluetooth. On a 4 MB, no-PSRAM ESP32 the
   Bluetooth stack costs several hundred KB of flash and a large slice of RAM
   that the panel buffers and TLS need. The cost is one extra tap: Android
   asks the owner to let the app join the display's hotspot during setup.
3. In the app: "Add display", which joins the display's hotspot, picks the
   home Wi-Fi and sends the password. Provisioning uses a
   proof-of-possession code printed in the firmware config (and on a label
   on the pod).
4. The ESP32 joins the home Wi-Fi, closes its hotspot, generates the device
   key, and returns it to the app over the provisioning channel's custom
   data endpoint. The phone drops back to the home Wi-Fi.
5. The app finds the display over mDNS and goes straight to "Sign in to
   Spotify", then sends the refresh token to the display.
6. The app asks for the schedule (pre-filled with the default) and time zone.
   Done; the cover appears.

**Hotspot fallback** (owner confirmed; no reachable button). Whenever the
ESP32 can't get onto Wi-Fi it opens its own hotspot, so the owner can
connect from the app and give it the right network:

- No Wi-Fi saved yet (first setup): hotspot is up from power-on.
- Wrong network or password entered during setup: the ESP32 reports the
  failure to the app, keeps the hotspot open, and the owner retries without
  a restart.
- Saved Wi-Fi stops working (new router, changed password): it keeps
  retrying the old network; after 5 minutes of failures from boot the
  hotspot reopens alongside the retries. Whichever succeeds first wins. The
  5-minute wait stops a power cut from triggering setup mode while the
  router is still rebooting.
- The hotspot is named after the display (e.g. `AlbumDisplay-3F2A`, from the
  chip ID) and has a password, printed with the proof-of-possession code on
  the pod's label (designer's call).
- During first setup the panel shows the dim setup pattern. In recovery it
  follows the normal fail-dark rules, so it never lights up at night just
  because Wi-Fi is down.

### Firmware updates

- ArduinoOTA (password-protected) from PlatformIO on the owner's PC, over
  Wi-Fi. That is enough for a personal device; no in-app updates.
- Use a partition layout with two app slots so a failed update falls back.
  On 4 MB flash that means the `min_spiffs` layout: two ~1.9 MB app slots,
  NVS for settings and the Spotify key, and a small (~128 KB) LittleFS area
  for the saved cover. This is fixed by the first USB flash, so get it right
  before the pod is closed.
  A new image marks itself good only after it has joined Wi-Fi and started
  the OTA listener; otherwise the next reboot rolls back to the old slot.
- Last-resort recovery is USB: the pod lid presses on (per the mount design),
  so it can be opened to re-flash. No separate safe mode is built.

### Android app

- Kotlin, Jetpack Compose, Material 3. Min Android 10. Sideloaded APK.
- Libraries: AppAuth (Spotify sign-in), Espressif provisioning library
  (hotspot setup), OkHttp or Ktor client (local API), NsdManager (mDNS),
  DataStore (stores the display's address and device key).
- Screens:
  - **Home:** cover preview, on/off switch with "until 07:00" status,
    brightness slider (applies live while dragging, debounced), Spotify
    status, and a warning banner if re-link is needed or the display is
    unreachable.
  - **Schedule:** weekday and weekend on/off times; time zone shown, taken
    from the phone.
  - **Settings:** re-link Spotify, display info and firmware version,
    "Reset display", "Forget this display".
  - **Setup flow:** the steps in "First-time setup".
- The app holds no background service; it only talks to the display while
  open.

### Firmware stack

- C++, Arduino framework on PlatformIO (the panel library and JPEG decoder
  are mature there).
- Main pieces: panel driver; Spotify client (token refresh + polling);
  image fetch/decode; scheduler + clock; local HTTP server
  (ESPAsyncWebServer or the built-in WebServer); mDNS; provisioning; OTA;
  settings store.
- Memory: HTTPS (TLS) and the panel's DMA buffers both need a lot of RAM on
  this ESP32 (no PSRAM). Use single or modest colour depth if needed,
  keep only one TLS connection open at a time, and check free heap during
  the day-one spike.

## Left to the builder

- Exact API paths, JSON shapes, and error codes.
- Poll intervals within the bounds above; mDNS service name.
- Placeholder and setup patterns on the panel (dim, no text).
- Library choices where two are named.
- Colour depth vs memory trade-off on the panel driver.
- App visual design beyond the screens listed.
- Code structure, tests, and how to stub Spotify for testing.
