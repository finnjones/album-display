# Public GitHub repo, app self-update, and display updates from the phone — design

Date: 2026-12-07. Status: **approved by the owner on 2026-12-07** ("Yes, approve"), including: publish as
`finnjones/album-display`; keep the full history; merge `android-app` into `master`; install the
GitHub CLI with the owner signing in themselves.
Builds on: `docs/superpowers/specs/2026-12-04-qr-setup-and-vinyl-lounge-design.md`, `docs/api.md`,
`docs/acceptance-qr-setup.md`.

## Intent and why

The owner's words: "put all my code on a public git repo and then … make the app able to update
from the git repo then from the app i should be able to update the display also from my phone so
the phone pulls down the latest binary from github and then can push it over wifi to the display".
Asked who it is for: **"Just for my updates"**.

Today a new app version means a cable or a file copied by hand, and a new display version means a
PC on the same Wi-Fi running an upload tool that drops out about one time in three. The owner wants
both to be a tap on the phone. The GitHub repo is the delivery channel for that, not a product for
other people.

## Goals

1. All the code is in one public GitHub repository, with nothing private in it or in its history.
2. A release is a numbered GitHub Release holding the app file, the display file and a small
   manifest that describes them.
3. The app shows its own version and the display's version, tells the owner when a newer one
   exists, and updates **the app** on a tap.
4. The app updates **the display** on a tap: the phone downloads the display file from GitHub and
   sends it to the display over the home Wi-Fi.
5. A bad or interrupted display update never leaves the display dead: it keeps running the old
   version, or falls back to it.

## Non-goals

- Making it easy for strangers to build their own (no build guide, no support for other boards).
- Updates that install themselves without a tap. Background downloads.
- The display fetching its own updates from the internet (not enough memory to do it safely, and
  the owner asked for the phone to do it).
- GitHub building the releases (GitHub Actions). Play Store. Shrinking the 67 MB app file.
- A way to reset the display without the app (still a follow-up; see Recovery).

## Anti-goals (would make this a failure even if it "works")

- Any password, token, key or home-network detail in the public repo, its history, or a published
  app or display file.
- A display that needs a cable to recover after an ordinary failed update.
- Anything installing without the owner tapping.
- Slower cover changes or a worse picture in normal use. Pausing the picture *during* an update is
  fine.

## Where things stand (facts the design rests on)

- Two branches: `master` (firmware, 16 commits ahead of the fork point) and `android-app` (app,
  25 ahead), in two worktrees. No git remote. `gh` (GitHub CLI) is not installed; `winget` is.
- All 64 commits are authored `Finn Jones <47406390+finnjones@users.noreply.github.com>`, so the
  likely account is **`finnjones`** (to be confirmed by the owner).
- Privacy audit of both branches and all history (2026-12-07): no secret value, key file, personal
  email or network name was ever committed. What *is* there, none of it a credential:
  1. the Spotify client ID in `docs/spotify-check.md:10` (public by design for PKCE, and it is
     compiled into the published app anyway);
  2. the Windows login name inside file paths in two planning docs, and in about 12 old revisions
     of them;
  3. the display's own hotspot name `AlbumDisplay-4254` used as test data (the last two bytes of
     its hardware address);
  4. the owner's quoted verdicts in `docs/acceptance-qr-setup.md`;
  5. the author name on every commit.
- `firmware/include/secrets.h` (git-ignored) defines `PROV_POP`, `PROV_AP_PASS` and `OTA_PASS`,
  which are **compiled into the display file** (`provisioning.cpp`, `setup_qr_hw.cpp`, `ota.cpp`).
  A published display file built the way it is built today would leak all three.
- The dev firmware is built with `-DDEV_LOG_KEY`, which prints the device key on the serial port
  and adds `GET /log`.
- The device key (64 hex) is already made up by each display at first start and read by the app
  during setup. Every local API route except `GET /info` needs it.
- Display updates today: ArduinoOTA (`espota`, port 3232, password `OTA_PASS`), with rollback
  (`esp_ota_mark_app_valid_cancel_rollback` in `ota.cpp`). Flash layout `min_spiffs.csv`: two app
  slots of 1,966,080 bytes; the current image is 1,499,744 bytes.
- The setup QR holds `AD1;<4-char suffix>;<setupCode>;<apPassword>` and is shown as QR version 2
  at scale 2 — the size proven to scan on the real panel.
- The app is `com.albumdisplay.app`, versionCode 1 / 0.1.0, **debug-signed only**, no release build
  type. Android only installs an update over an app signed with the same key.
- Heap: about 44 KB free at rest; one TLS connection takes about 27 KB.

## Approaches

**A. Build on this PC, publish a GitHub Release, the phone does the rest (chosen).** The release is
built and uploaded from this PC by a script. The app reads a manifest from the latest release,
downloads what it needs, installs the app through Android's own installer and sends the display
file to the display. Signing keys stay on this PC. Least machinery, and it is exactly the flow the
owner described.

**B. GitHub Actions builds and publishes on every tag.** Rejected: the app's signing key and the
firmware signing key would have to be stored at GitHub, the firmware build is slow and awkward to
reproduce there (pioarduino hybrid compile), and one owner gains nothing from it.

**C. The display downloads its own updates from GitHub.** Rejected: a TLS download of 1.5 MB with
redirects on a board with ~44 KB of free memory is where this hardware is weakest, and the owner
asked for the phone to carry the file.

The owner talks about outcomes, not mechanisms, so A was stated as the pick and the choice left
open to objection.

## Design

### 1. The public repository

- `github.com/<account>/<repo>` — proposed `finnjones/album-display`, **public** (the app must be
  able to download releases without signing in). The owner confirms both names and creates nothing
  by hand: see "Tools and sign-in".
- **One line of history.** `android-app` is merged into `master` before the first push, so the
  repo has one branch with firmware, app, docs and tools. *This merge needs the owner's yes* (it
  was reserved to them). Layout at the root afterwards: `firmware/`, `android/`, `docs/`, `tools/`.
  Releases are built from the main checkout on `master`; the separate `album-android` worktree is
  no longer needed and is removed only when the owner agrees. The builder confirms the app builds
  from the main checkout (its path contains spaces) and, if it does not, has the release script
  build from a clean copy outside it.
- **History is published as it is**, after these fixes to the current files:
  - the two planning docs: Windows paths replaced by `<repo>` / `<worktree>` placeholders;
  - `.gitignore` gains `apk/`, `.superpowers/`, `*.jks`, `*.keystore`, `keystore.properties`,
    `release-out/`;
  - a short `README.md` (what it is, a photo-free paragraph, how releases and recovery work) and a
    `THIRD_PARTY_NOTICES.md` listing the libraries the published files contain and their licences.
  - No open-source licence file: with none, the code stays "all rights reserved", which fits
    "just for my updates". Adding one later is a one-file change.
  What stays public as a result: items 1–5 in the audit list above. The alternative is publishing
  a single fresh commit with no history, which also removes the old revisions containing the
  Windows login name. Recommended: keep the history; the name in the paths is the same first name
  already on every commit. **The owner sees this list and says yes before the first push.**
- The untracked `docs/superpowers/specs/2026-12-04-esp32-panel-carrier-pcb-design.md` belongs to
  another session and is not touched or published by this work.

### 2. Nothing secret in a published display file

A new PlatformIO environment, `release`, alongside the dev one:

- no `-DDEV_LOG_KEY`, no `-include hw/dev_log.h` (so no key on serial, no `/log`);
- does not include `secrets.h` at all, and has no ArduinoOTA listener (the new update route
  replaces it; port 3232 is closed in release builds);
- same `custom_sdkconfig` text as the dev environment, so the 15-minute IDF rebuild is not
  triggered twice.

**Setup code and hotspot password become per-display.** Each display makes up its own setup code
and hotspot password with the hardware random source the first time it starts, stores them in NVS
next to the device key, and makes new ones on factory reset. They replace `PROV_POP` and
`PROV_AP_PASS` in **both** builds (one code path); those two macros leave `secrets.h` and
`secrets.example.h`. The app needs no change: it already takes both from the QR.

Constraint: the QR must stay version 2 at scale 2. With the 9-character prefix that leaves room
for an 8-character setup code and a 10-character hotspot password (WPA2 needs at least 8), from an
alphabet without `;` and without look-alike characters. The builder confirms the exact capacity at
the error-correction level in use and adds a test that the longest payload still fits.

`secrets.h` keeps only what the dev build needs (`OTA_PASS`, and the `DEV_*` values the tools use).

**Leak check.** The release script refuses to publish if the built display file contains: the
value of any string macro defined in `secrets.h` (this includes the home Wi-Fi name and password,
`DEV_WIFI_*`), or the dev-only log text `prov: device key` (proof that `DEV_LOG_KEY` code was
compiled in). It reads the values without printing them, and it fails, rather than passes, if
`secrets.h` is missing or a value is shorter than 6 characters and so cannot be searched for safely.

### 3. Version numbers

- App: `versionCode` (integer) and `versionName` in `android/app/build.gradle.kts`, as today.
- Display: a new header with `FW_VERSION` (text, shown to people) and `FW_BUILD` (integer, used for
  comparing). `GET /info` gains `"build": <FW_BUILD>`; `"firmware"` stays the text version.
- Each number is bumped in source when that side changes. A release always contains both files.
  The release script refuses to publish if neither number is higher than in the latest release.

### 4. Display update over the local API

New route, documented in `docs/api.md`:

`POST /update`
- headers: `X-Device-Key`, `Content-Type: application/octet-stream`, `Content-Length` (the file
  size), `X-Update-Signature` (base64 of an ECDSA P-256 signature over the SHA-256 of the file);
- body: the raw display file.

Behaviour:

1. Rejected before any byte is written: `401` without the right key; `400` for a missing or
   malformed header; `413` if the size is zero or larger than the free app slot; `409` while the
   setup hotspot is up or another update is running.
2. On accept, the display **quiets down**: Spotify polling stops and the panel shows a plain
   "updating" screen (a progress bar is enough). This frees memory and removes the activity that
   the dropped uploads coincided with.
3. The body is streamed into the inactive app slot in small chunks, hashed as it arrives. Nothing
   near the size of the file is ever held in memory.
4. At the end the display checks, in order: byte count equals `Content-Length`; the signature
   verifies against a **public key compiled into the firmware**. Only then is the new slot made the
   boot slot, the route answers `200 {"ok":true,"build":<n>}`, and the display restarts half a
   second later.
5. Any failure (stall of 15 s, short body, bad signature, flash write error) aborts the update,
   answers `4xx/5xx {"error":"<reason>"}` where a connection still exists, leaves the running
   version untouched, and returns to normal: picture back, polling resumed. No restart.
6. After the restart the existing rule applies unchanged: the new image must prove itself healthy
   before it is marked valid, otherwise the bootloader returns to the previous one.

Why a signature as well as the device key: the device key proves the *phone* is the owner's; the
signature proves the *file* came from this PC. Without it, anyone who took over the GitHub account
could publish a display file that the app would faithfully deliver. Android already gives the app
file the same protection through its signing key. Cost: one more private key to keep and back up.
Reasons codes worth distinguishing for the app: `bad_signature`, `size_mismatch`, `too_large`,
`busy`, `write_failed`, `timeout`.

Constraints the builder must respect: Arduino's `Update.end()` makes the new slot the boot slot
as it finishes, so the signature has to be checked before that commit (or `esp_ota_*` used
directly); `X-Update-Signature` must be added to the headers the web server collects; and the
web server is a single loop, so "quiet" means the Spotify task is paused and the panel is static
while the body is read.

Testable pure logic (header parsing, size limits, state transitions, reason codes) goes in
`core/` with native tests, as elsewhere in this firmware; the flash writing and signature check
live in `hw/`.

The dev build keeps ArduinoOTA for bench work and also has `POST /update`.

### 5. The release manifest

Each release has three files: `AlbumDisplay.apk`, `albumdisplay-firmware.bin`, `manifest.json`:

```json
{
  "manifest": 1,
  "tag": "r2",
  "app":      { "versionCode": 2, "versionName": "0.2.0", "file": "AlbumDisplay.apk",
                "size": 67136173, "sha256": "…" },
  "firmware": { "build": 2, "version": "0.2.0", "file": "albumdisplay-firmware.bin",
                "size": 1499744, "sha256": "…", "signature": "…base64…" }
}
```

The app reads `https://github.com/<account>/<repo>/releases/latest/download/manifest.json` (no
GitHub sign-in, no API rate limit), then fetches files from
`…/releases/download/<tag>/<file>` so a release published in between cannot mix versions. An
unknown `manifest` number means "this app is too old to understand the release": the app says so
and offers only the app update.

### 6. The app

- **Signing.** A `release` build type signed with one permanent key. The keystore and its
  passwords live outside the repo in `C:\Users\finnw\album-display-keys\` (with the firmware
  signing key); Gradle is pointed at them by a git-ignored setting, and debug builds and tests work
  without them. Debug builds get the application id suffix `.debug` so a test build and the real
  app can sit on one phone without uninstalling either.
- **Keys.** Two private keys are made once on this PC: the app signing key and the firmware
  signing key. Losing the first means one more uninstall-and-setup; losing the second means a cable
  reflash. The plan includes making them, a step where the owner copies the folder somewhere of
  their own, and a note in the README on what each loss costs. No spare-key mechanism.
- **Timeouts.** The existing display client gives up after 5–10 s. Sending the update and waiting
  for the restart use their own, longer limits; the other calls keep theirs.
- **Checking.** On app start, at most once every 6 hours, and on "Check now". A failed automatic
  check is silent; a failed manual one says "Couldn't check for updates".
- **Settings → Updates** (new section):

  ```
  Updates
  App       0.1.0    0.2.0 available    [ Update app ]
  Display   0.1.0    Up to date
  Checked 2 minutes ago                 [ Check now ]
  ```

  Home shows a small "Update available" note that leads here. Nothing else changes on Home.
- **Update app.** Download to the app's cache with a progress bar, check size and SHA-256 against
  the manifest, hand the file to Android's installer. Android asks once for "allow this app to
  install apps" (new permission `REQUEST_INSTALL_PACKAGES`) and shows its own install confirmation
  every time.
- **Update display.** Enabled only when the display is reachable and reports a lower `build`.
  Download (or reuse the cached file), check size and SHA-256, `POST /update` with a progress bar
  ("Sending to the display… 43%"), then "The display is restarting…" while polling `GET /info` for
  up to 90 s. Outcomes, each with its own plain message: updated (new build reported); the display
  went back to the previous version; the display refused the file (with the reason); the upload
  dropped (retried automatically twice, then a Retry button). The screen is kept awake while this
  runs.
- A display whose `/info` has no `build` field is shown as "This display needs its first update by
  cable".
- The repo name is one constant in the app.
- Look and wording follow the existing vinyl-lounge theme; the Paparazzi snapshot set gains the
  new section in its states.

### 7. Publishing a release

`tools/release.sh`, run on this PC from the repo, in order: working tree clean → firmware native
tests and app unit tests pass → release firmware build (WSL) → leak check → sign the firmware →
signed app build → sizes and SHA-256 → write `manifest.json` → print a summary. It **stops there**.
Uploading is a second, explicit step (`tools/release.sh publish`) that pushes `master`, creates the
tag and creates the GitHub Release with all three files in one go. Every publish needs the owner's
go-ahead in the session at the time; the standing "never push" rule is otherwise unchanged.

### 8. Tools and sign-in

- GitHub CLI (`gh`) is installed with `winget` — needs the owner's OK as it is a download.
- The owner signs in themselves with `gh auth login` (it opens their browser). The assistant never
  sees or types the GitHub password or a token.
- The repo is created by `gh repo create` only after the owner has confirmed the names and the
  contents list.

### 9. Moving the owner's display and phone over (once)

The app's signing key changes, so the test-signed app must be uninstalled, which throws away the
display's key. The display has no reset button and release firmware has no serial key or log, so
the release firmware is proven **before** the old app is given up:

1. Publish the repo and release 1.
2. With the old app still installed: Settings → reset the display.
3. Flash the release firmware by USB cable from this PC, panel on its normal power.
4. Still with the **old** app: scan the QR, set up, see covers. This proves the release firmware
   and its self-made codes while the cable is still attached. If it fails, the dev firmware goes
   back on by cable and nothing is lost.
5. Reset the display from the old app again. Uninstall the old app; install the new one from the
   release page in the phone's browser.
6. Scan the QR and set up with the new app.
7. Publish release 2 with a small visible change and use both update buttons.

### Recovery

A release display that has lost its app (phone lost, app uninstalled) cannot be reset over Wi-Fi
and no longer prints its key. Recovery is a cable to this PC: erase and reflash. The README says
so. A reset path on the display itself remains a separate follow-up.

## Acceptance (with the owner; nothing is marked done without them)

1. The owner has seen the contents list and the repo is public under the agreed name.
2. The published display file passes the leak check, and the published repo has no secrets.
3. Setup from the QR works on release firmware with the display's own codes.
4. With release 2 published: the app shows both updates; after "Update app" and Android's own
   install screen, opening the app shows the new version (Android does not reopen an app it has
   just replaced); "Update display" ends with the display back on the new build and showing covers.
5. On the dev build before the move: a file with a wrong signature, a wrong key and a cut-off
   upload are each refused and the display carries on showing covers without a restart.
6. Cover changes are as fast as before and the picture is unchanged.

Not planned to be re-tested: the bootloader's fall-back after a bad image (unchanged code, proven
earlier), unless the builder finds a safe way.

## Left to the builder

- How the Arduino `WebServer` receives a raw body in chunks and rejects early; whether to use
  `Update` or `esp_ota_*` directly.
- Exact alphabet and lengths of the generated codes within the QR constraint.
- Signature encoding details and the mbedTLS calls; where the public key header lives.
- Android install mechanism (`PackageInstaller` session vs. an install intent) and file handling.
- Tag naming, script language details, and how Gradle finds the keystore settings.
- Whether Gradle code shrinking can be turned on safely (default: leave it off).

## Open risks

- Why the old over-Wi-Fi uploads dropped was never root-caused. The design removes the suspected
  load (polling, picture) during an update and retries; if drops persist, that is investigated on
  its own before acceptance rather than papered over with more retries.
- `REQUEST_INSTALL_PACKAGES` and Android's installer screens differ a little between phone makers.
- The app is 67 MB; an update over mobile data is the owner's choice.
