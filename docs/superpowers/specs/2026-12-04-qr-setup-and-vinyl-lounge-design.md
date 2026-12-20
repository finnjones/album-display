# QR setup and the Vinyl lounge look — design

Date: 2026-12-04. Builds on `2026-12-03-album-display-software-design.md` (firmware on `master`, Android app on
branch `android-app`, worktree `<worktree>`).

## Intent

The owner's words: "instead of all this sign in stuff, let's just have a QR code show up on the display, and then I
can scan the QR code and that will send over ... all of the relevant information for me to connect automatically."
And: "make the ui really nice ... come up with a really groovy app for this."

First-time setup made the owner type two codes and depended on the phone finding the display's hotspot (which failed
once on Android 13+ because of location rules). A QR code on the panel removes the typing and the search. The app
itself works but looks like a bare Material template; the owner wants it to feel fun and personal. From three mockups
(After hours, Vinyl lounge, Pixel pop) the owner picked **Vinyl lounge**: warm 70s cream, orange and mustard, the
cover shown in a record sleeve.

The owner said "lets do it" to the QR idea and handed the look to us ("use your design skills"), so the calls below
are ours unless marked as the owner's.

## Goals

- While the display waits for first-time setup, its panel shows a QR code.
- The app's setup screen leads with "Scan the code on the display". One scan fills in the display's network name,
  the display Wi-Fi password and the setup code, then setup carries on exactly as today (choose home Wi-Fi, Spotify
  sign-in, schedule).
- With a scanned code the phone never needs to search for the display's network, so the Location toggle is not
  required for that step.
- Typing the codes stays available as a backup.
- Every app screen gets the Vinyl lounge look (light, plus a dark "late-night" variant that follows the phone).

## Non-goals

- A QR code for joining an already-set-up display from a new phone (no reset). Follow-up.
- A QR code while the fallback hotspot is up (saved Wi-Fi unreachable for 5 minutes). Today that hotspot shows the
  cover or placeholder, not the setup pattern; unchanged. Follow-up. (Done in firmware 0.4.2: see "Found during the
  build" in `2026-12-20-wifi-resilience-design.md`.)
- Replacing the home Wi-Fi password entry or the Spotify sign-in (Android cannot share saved Wi-Fi passwords;
  Spotify requires the person to grant access).
- Any change to the provisioning protocol, security level or codes.

## Anti-goals (failure even if it "works")

- A QR code a phone can't read from about 30–60 cm in a normal room.
- The setup codes appearing in any log (serial, Wi-Fi dev log, Android logcat).
- A theme that is hard to read: body text must meet 4.5:1 contrast, large text and controls 3:1.
- Breaking the typed-codes path or any existing test.

## Approaches considered

**QR contents.**
1. Espressif's standard provisioning JSON (`{"ver":"v1","name":...,"pop":...,"transport":"softap",...}`), about
   120 bytes. Needs QR version 6 (41×41): only 1 LED per module on a 64×64 panel.
2. A compact payload of our own, about 28 bytes. Fits QR version 2 (25×25), drawn 2 LEDs per module with a
   3.5-module quiet zone. **Chosen**: bigger modules scan far more reliably off an LED panel, and only our app reads
   it.

**Phone-side scanner.**
1. Google Play services code scanner. Google's own scanning screen, no camera permission, tiny dependency.
   **Chosen.**
2. ML Kit + CameraX inside the app. Our own scanner screen, but a camera permission and much more code.
3. The Espressif library's built-in scanner. Ties us to its JSON format (approach 1 above) and an old zxing UI.

**Look.** Three directions were mocked up; the owner chose Vinyl lounge.

## Part A — firmware: the setup QR

**Payload** (ASCII, byte mode): `AD1;<suffix>;<setup code>;<display Wi-Fi password>`

- `AD1` — format tag and version.
- `<suffix>` — the 4 hex characters after `AlbumDisplay-` in the device name (e.g. `4254`). The app rebuilds the full
  name. This saves 13 bytes, which is what keeps the code at version 2.
- `<setup code>` = `PROV_POP`, `<display Wi-Fi password>` = `PROV_AP_PASS` from `secrets.h`.
- No field may contain `;`. If one does, the firmware logs `panel: setup QR unavailable` and shows the existing
  setup pattern instead.

**Encoding.** The `espressif__qrcode` component that ships with Arduino-ESP32 3.3.13
(`esp_qrcode_generate`, `esp_qrcode_get_size`, `esp_qrcode_get_module`), error correction LOW, smallest version that
fits, maximum version 10. The component's default display function prints the code to the console: we must always
pass our own display function, which copies the modules into a bit buffer and prints nothing. The payload is never
logged; the log line is `panel: setup QR version <v> scale <s>`.

**Layout (pure, native-tested, in `src/core/`).** Given the module count `n`:

- scale `s = max(1, 64 / (n + 4))` (integer division; at least a 2-module quiet zone fits);
- the code is centred: origin `o = (64 − n·s) / 2` on both axes;
- a lit quiet-zone square of side `q = min(64, (n + 8)·s)`, centred, lies behind it; pixels outside that square are
  black;
- a light module is lit, a dark module is unlit (normal QR polarity: dark modules on a light field).

For the expected payload (`n = 25`): `s = 2`, the code is 50 px at offset 7, and the whole panel is lit apart from
the dark modules.

**Colour and brightness.** Lit pixels are white. Brightness stays `SETUP_BRIGHTNESS_PCT` (10%) unless the device check
shows phones struggle, in which case the device check may raise it (one constant, recorded in the acceptance notes).

**When it shows.** Exactly where the setup pattern shows today: `PanelContent::Setup` (hotspot up and no saved
Wi-Fi). The module bits are built once at boot (name and codes never change at run time) and kept (at most
57×57 bits, about 410 bytes). Drawing goes straight into the panel driver pixel by pixel — no 8 KB frame copy (the
heap has no room for one). The panel API gains a QR variant of the setup pattern; `Shown::Setup` stays the state
it reports.

## Part B — app: scanning the code

- The first setup step (`EnterLabel`) leads with a primary button **Scan the code on the display** and a line
  "It's on the display's screen while it waits to be set up." Below it, a text button **Type the codes instead**
  shows today's fields (display Wi-Fi password, setup code, and the name field when it is shown today).
- Scanning uses the Google Play services code scanner (`com.google.android.gms:play-services-code-scanner`),
  QR format only.
- Outcomes:
  - a valid code → setup carries on as if the person had typed the two codes and the name `AlbumDisplay-<suffix>`
    (the existing `submitLabel(hotspotPassword, pop, typedName)` path, which already skips the hotspot search and
    the Location check when a name is given);
  - the person backs out of the scanner → stay on the step, no message;
  - a QR code that isn't ours → "That's not a display setup code. Scan the code on the display's screen.";
  - the scanner can't run (no Play services, module download failed) → "Couldn't open the scanner. Type the codes
    instead." and the typed fields open.
- Parsing is a pure Kotlin function with unit tests: exactly four `;`-separated parts, part 1 is `AD1`, the suffix is
  4 hex characters (either case; the name uses it upper-cased, matching the firmware's `%02X`), the code and password
  are non-empty. Anything else is "not ours". The payload and its fields are never logged.
- Permissions: the scan path asks for the same runtime permissions as today, before joining (they are already
  granted on the owner's phone after last night's setup). The builder checks whether the Espressif library's
  `connectWiFiDevice` really needs location; if it does not, the scan path may skip the location permission and
  ask only for nearby Wi-Fi devices (API 33+). Either way the Location toggle is never required on the scan path.

## Part C — the Vinyl lounge look

**Palette (light).**

| Role | Colour | Notes |
|---|---|---|
| Background | `#F3E6CC` cream | |
| Surface (cards, sheets) | `#FBF3E3` light cream | |
| Text | `#4A2C17` brown ink | |
| Secondary text | `#7A4A22` | |
| Primary (buttons, toggles) | `#B9501F` burnt orange, text `#FFF4E2` | darker than the mockup orange so button text passes 4.5:1 |
| Decorative orange | `#D9622B` | stripes, record label, never behind small text |
| Mustard | `#E0A526` | slider fill, highlights |
| Teal | `#2E5E5A` | secondary accent (chips, links) |
| Track / outline | `#E3CFA8` | slider track, field outlines |
| Error | `#A8321A` brick | |

**Palette (dark, "late night").** Background `#1E1612` record black-brown, surface `#2A1F19`, text `#F3E6CC`,
secondary text `#D9C4A0`, primary `#E07A3F` with text `#1E1612`, mustard and decorative orange unchanged, teal
`#6FB3AA`, track `#4A3A2E`, error `#F08A6E`. Follows the phone's dark mode setting.

All text/background pairs used must meet the contrast rule in the anti-goals; the builder checks each pair it uses.

**Type.** Headings and the track title: Fraunces (soft 70s serif). Everything else: Nunito (rounded sans). Both via
Compose downloadable Google Fonts (no font files in the repo); if the download fails the app falls back to the
system serif and sans and must still look right.

**Shapes.** Pill-shaped buttons and toggles, 20 dp corner cards, 48 dp minimum touch targets.

**Motifs.**
- A three-stripe band (decorative orange, mustard, brown) across the top of every screen.
- On Home the cover sits like a record sleeve with a vinyl record half pulled out to its right (black disc, fine
  groove rings, orange label). The record turns slowly (one turn every 1.8 s, 33⅓ rpm) while the display is on, and
  stops when it's off. No spinning at all when the phone's animations are turned off.
- Busy states show a small spinning record instead of a plain progress circle.
- The cover keeps its exact 64×64 pixels (no smoothing), as today.

**Screens.**
- **Home**: stripe band; heading "Now spinning"; sleeve + record; track title (Fraunces) and the status line;
  a Display On/Off pill toggle; "Back to schedule" chip when an override is active; Brightness label with
  percentage and a chunky mustard slider with a brown thumb; a pill showing the schedule status line; Spotify
  relink and "can't reach the display" states styled as cards in the theme, with their existing buttons.
- **Schedule** and **Settings**: same stripe band, Fraunces headings, controls grouped in cream cards, existing
  behaviour unchanged.
- **Navigation**: keep the existing routes; give Home, Schedule and Settings a themed bottom bar (or keep the current
  navigation pattern if that is what exists, restyled) — builder's call after reading `AppNav.kt`.
- **Setup**: each step gets the stripe band, a Fraunces heading, a short friendly line, and the primary action as a
  full-width pill. The scan step (Part B) is the first thing a new user sees.
- **Launcher icon**: adaptive icon, a vinyl record with an orange label on cream.

**Words.** Plain and warm, sentence case, no exclamation marks, no "please". Existing messages keep their meaning;
the builder may reword for tone without changing what they say.

**Seeing it.** Screenshot tests (Paparazzi, JVM only, no emulator) render Home, Schedule, Settings and each setup step
in light and dark, so the look can be reviewed and shown to the owner. If Paparazzi cannot run with this
AGP/Kotlin version, the builder reports it and we review on the phone instead.

## Constraints

- Firmware: no new heap-hungry buffers; core logic stays Arduino-free and native-tested; device builds via WSL
  (`tools/wsl_build.sh`); `secrets.h` is never committed; codes never printed.
- App: existing 143 JVM tests keep passing; behaviour outside setup unchanged; debug APK only.
- Firmware work commits to `master` in the main checkout; app work commits to `android-app` in
  `<worktree>`. Nothing is pushed or merged without the owner.

## What's left to the builder

Exact Compose structure, file names, icon drawing, the bottom-bar decision, animation implementation, and wording
polish — within the rules above.

## Done means

- Native and JVM tests pass, including new tests for the QR layout, payload and parser.
- On the real display after a reset: the panel shows the QR; the owner scans it with the app and finishes setup
  without typing either code; recorded in the acceptance notes.
- The owner has seen the new look on their phone.
