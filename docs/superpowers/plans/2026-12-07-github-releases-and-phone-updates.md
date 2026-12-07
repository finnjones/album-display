# GitHub Releases and Phone Updates Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** One public GitHub repo whose Releases carry the app and the display firmware; the app updates itself and pushes firmware to the display over Wi-Fi, each on a tap.

**Architecture:** Releases are built and signed on the owner's PC by `tools/release.sh` and uploaded with `gh`. The app reads `manifest.json` from the latest release, verifies downloads by SHA-256, installs the APK through Android's installer, and streams the firmware to a new `POST /update` route. The display writes the stream to its inactive OTA slot, verifies an ECDSA P-256 signature against a compiled-in public key, then switches slots; the existing rollback rule stays.

**Tech Stack:** ESP32 (no PSRAM), Arduino-ESP32 3.3.13 via pioarduino, ESP-IDF 5.5 `esp_ota_*`, mbedTLS; Kotlin 2.2 / Compose M3 / OkHttp 4.12 / kotlinx.serialization / Paparazzi; Git Bash, Python 3 (stdlib only), openssl, keytool, GitHub CLI.

**Spec:** `docs/superpowers/specs/2026-12-07-github-releases-and-phone-updates-design.md` (approved by the owner 2026-12-07). Existing API contract: `docs/api.md`.

## Global Constraints

- Repo: `finnjones/album-display`, public. Work happens on `master` in the main checkout `C:\Users\finnw\Claude Code\Album cover project` (shared with other sessions): commit only files you changed; never push, stash, reset or switch branches; leave `docs/superpowers/specs/2026-12-04-esp32-panel-carrier-pcb-design.md` (untracked, another session's) alone.
- Never open, print, grep or commit `firmware/include/secrets.h`, `android/local.properties`, or anything under `C:\Users\finnw\album-display-keys\`. Never print a password, token, key or the device key. Scripts that must read those files do so without echoing values.
- Published files must contain no secret: release firmware includes no `secrets.h`, no `DEV_LOG_KEY` code, no ArduinoOTA.
- Normal operation must not get slower or use more heap at rest: no new always-on tasks, buffers or TLS sessions on the display. Picture quality and cover-change speed are untouched.
- Firmware `core/` is pure C++17 (no Arduino/ESP-IDF headers) and test-first with Unity; `hw/` has no host tests.
- App: errors are values (`ApiResult`), user-facing text is inline Kotlin constants in the existing plain style ("Couldn't reach the display. Check that it is on and on the same Wi-Fi."), stateless `*Content` composables are snapshot-tested.
- Nothing installs or flashes without a tap by the owner.
- Versions for release 1: app `versionCode = 2`, `versionName = "0.2.0"`; firmware `FIRMWARE_VERSION = "0.2.0"`, `FIRMWARE_BUILD = 2`.
- Signature format everywhere: ECDSA P-256 over SHA-256 of the whole firmware file, **raw `r||s` (64 bytes), standard base64 with padding (88 characters)**. Public key in firmware: uncompressed point, 65 bytes (`0x04||X||Y`).
- Commands. Firmware tests, from `firmware/`: `"/c/Users/finnw/.platformio/penv/Scripts/pio.exe" test -e native`. Device build (minutes; run in background): `MSYS_NO_PATHCONV=1 wsl -d Debian -- bash "/mnt/c/Users/finnw/Claude Code/Album cover project/tools/wsl_build.sh" [run -e <env>]`. App, from `android/`: `JAVA_HOME="/c/Program Files/Android/Android Studio/jbr" ./gradlew :app:testDebugUnitTest :app:verifyPaparazziDebug :app:assembleDebug`. Do **not** flash, upload or OTA anything; the controller does device work with the owner.
- Commit messages follow the repo's style (`feat(fw): …`, `feat(app): …`, `chore: …`, `docs: …`) and end with the implementing model's `Co-Authored-By` line. Implementers do not dispatch subagents.

## Review Focus

1. **Upload cut off mid-file** (phone leaves Wi-Fi, app killed): the display returns to covers without a restart, and the *next* `POST /update` is accepted (no leaked OTA handle, `busy` cleared). → Task 6 tests the state machine; Task 13 checks it on the device.
2. **The release page answers with something that is not the manifest** (no release yet → 404 HTML, truncated JSON, unknown `manifest` number, missing field): the app reports "Couldn't check for updates." or "too old", never crashes, never offers an update. → Task 8.
3. **A download that is short or corrupt, or a stale partial file in the cache**: never installed or sent; the bad file is deleted and the next attempt downloads again. → Task 9.
4. **The display does not come back on the new build** (rolled back, or silent for 90 s): the app ends with a distinct message for each and leaves the buttons usable. → Task 10 and Task 11.
5. **Stored setup codes are missing or damaged** (existing displays have none; wrong length or characters in NVS): both are regenerated together and the QR still fits version 2. → Task 2.

## File Map

| Path | Responsibility |
|---|---|
| `firmware/src/core/setup_secrets.{h,cpp}` | make/load the per-display setup code and hotspot password |
| `firmware/src/core/update_policy.{h,cpp}` | pure rules for `POST /update`: admission, signature decoding, finish reasons |
| `firmware/src/hw/update_receiver.{h,cpp}` | stream to OTA slot, hash, verify signature, commit or abort |
| `firmware/include/update_pubkey.h` | the firmware-signing public key (generated) |
| `tools/make_keys.sh`, `tools/sign_firmware.py`, `tools/pubkey_header.py` | create keys outside the repo; sign; emit the header |
| `tools/leak_check.py`, `tools/release.sh`, `tools/test_release_tools.py` | build, check, sign, write manifest, publish |
| `android/app/src/main/java/com/albumdisplay/app/update/` | `ReleaseManifest`, `UpdateChecker`, `UpdateStore`, `Downloader`, `ApkInstaller`, `UpdateStatus` |
| `android/.../settings/UpdatesViewModel.kt`, `UpdatesCard.kt` | the Updates section's state and UI |

---

### Task 1: One branch, clean tree for publishing

Controller task (git merge in the shared checkout; owner approved the merge).

**Files:** Modify `.gitignore`, `docs/superpowers/plans/2026-12-04-qr-setup-and-vinyl-lounge.md`, `docs/superpowers/specs/2026-12-04-qr-setup-and-vinyl-lounge-design.md`.

- [ ] **Step 1:** On `master`: `git merge --no-ff android-app -m "merge: bring the Android app into master"` (dry run was conflict-free). Root now has `firmware/ android/ docs/ tools/`.
- [ ] **Step 2:** Copy `C:\Users\finnw\album-android\android\local.properties` to `android/local.properties` without displaying it; confirm `git status` does not list it.
- [ ] **Step 3:** `.gitignore`: add `apk/`, `.superpowers/`, `*.jks`, `*.keystore`, `keystore.properties`, `release-out/`.
- [ ] **Step 4:** In the two docs above replace every Windows home path with placeholders: the repo path → `<repo>`, the `album-android` worktree path → `<worktree>`, `/c/Users/<name>/.platformio/...` → `~/.platformio/...`, `/mnt/c/Users/<name>/...` → `/mnt/c/<repo>/...`. Verify: `git grep -n -i "users[\\/]" -- docs` returns nothing that names a person.
- [ ] **Step 5:** Run the app command from `android/` in the main checkout (path with spaces). Expected: 223 tests pass, snapshots verify, APK assembles. If Gradle or Paparazzi cannot work from this path, record it in the ledger and keep building the app from a space-free clean copy made by `git worktree add --detach`.
- [ ] **Step 6:** Firmware native tests still pass (116). Commit: `chore: ignore release artefacts and remove local paths from docs`.

### Task 2: Per-display setup code and hotspot password

**Files:** Create `firmware/src/core/setup_secrets.{h,cpp}`, `firmware/test/test_setup_secrets/test_main.cpp`. Modify `firmware/src/hw/provisioning.{h,cpp}`, `firmware/src/hw/setup_qr_hw.cpp`, `firmware/include/secrets.example.h`, `firmware/test/test_setup_qr/test_main.cpp`.

**Interfaces — Produces:**
```cpp
namespace setup_secrets {
constexpr size_t CODE_LEN = 8;
constexpr size_t AP_PASS_LEN = 10;
constexpr char ALPHABET[] = "abcdefghjkmnpqrstuvwxyz23456789";  // 31 symbols: no i l o 0 1, no ';'
constexpr size_t QR_V2_L_BYTES = 32;                              // byte-mode capacity, version 2, ECC L
using RandomFn = void (*)(uint8_t* out, size_t n);
struct Secrets { std::string setupCode; std::string apPassword; };
bool valid(const std::string& s, size_t len);                    // exact length, alphabet only
Secrets loadOrCreate(KeyValueStore& store, RandomFn random);     // NVS keys "setup_code", "ap_pass"
}
namespace prov { const std::string& setupCode(); const std::string& apPassword(); }
```

- [ ] **Step 1: Failing tests** (`FakeStore` copied locally as in `test_spotify_service`; a deterministic `RandomFn` that counts up):
  - `test_creates_valid_secrets_and_stores_both`: empty store → `valid(code, 8)`, `valid(pass, 10)`, both keys present in the store.
  - `test_reuses_stored_secrets`: second call with a different random source returns the same pair and writes nothing.
  - `test_regenerates_both_when_one_is_missing_or_invalid`: cases — only one key present; code of length 7; password containing `;`; uppercase letter. Each → a new valid pair, both keys rewritten.
  - `test_no_modulo_bias_path`: a random source that returns only bytes ≥ 248 for the first 40 bytes then counts up still terminates with a valid pair (rejection sampling: accept byte `b < 248`, symbol `ALPHABET[b % 31]`).
  - `test_longest_payload_fits_qr_version_2`: `setup_qr::payload("AlbumDisplay-4F2A", std::string(8,'z'), std::string(10,'z')).size() <= QR_V2_L_BYTES` (it is 28).
- [ ] **Step 2:** Run native tests; the new suite fails to compile/link.
- [ ] **Step 3:** Implement `setup_secrets`. A failed store write still returns the generated pair (same policy as the device key).
- [ ] **Step 4:** `provisioning.cpp`: in `begin()` after `loadOrCreateKey()` call `setup_secrets::loadOrCreate(store, esp_fill_random-adapter)` into file-scope `gSecrets`; add the two accessors; `startHotspot` passes `gSecrets.setupCode.c_str()` / `gSecrets.apPassword.c_str()`; remove `#include "secrets.h"`. `setup_qr_hw.cpp`: use `prov::setupCode()` / `prov::apPassword()`, remove `#include "secrets.h"`. `factoryReset()` already clears namespace `album`, so new codes appear after a reset — add a comment saying so. Never log either value.
- [ ] **Step 5:** `secrets.example.h`: delete `PROV_POP` and `PROV_AP_PASS` and say in a comment that the display makes its own. `test_setup_qr`: rename the real-looking name `AlbumDisplay-4254` to `AlbumDisplay-4F2A` throughout (expected payload `AD1;4F2A;code1234;pass567890`).
- [ ] **Step 6:** Native tests pass; device build `run -e esp32dev` succeeds (report RAM/Flash lines). Commit: `feat(fw): each display makes its own setup code and hotspot password`.

### Task 3: Build number, release environment, rollback rule without ArduinoOTA

**Files:** Modify `firmware/include/config.h`, `firmware/src/core/api_json.cpp`, `firmware/test/test_api_json/test_main.cpp`, `firmware/platformio.ini`, `firmware/src/hw/ota.{h,cpp}`, `firmware/src/hw/web_api.{h,cpp}`, `tools/wsl_build.sh`, `docs/api.md`.

**Interfaces — Produces:** `constexpr int FIRMWARE_BUILD = 2;` (config.h); `/info` JSON gains `"build":2`; `bool web_api::listening();`; `void ota::setUploading(bool on);` (sets the existing `gUploading` flag that the Spotify task already obeys); PlatformIO env `release` defining `RELEASE_BUILD`.

- [ ] **Step 1: Failing test** in `test_api_json`: `infoToJson("AlbumDisplay-3F2A", true)` equals `{"name":"AlbumDisplay-3F2A","firmware":"0.2.0","build":2,"api":1,"setUp":true}` (keep the existing key order, `build` after `firmware`). Run: fails.
- [ ] **Step 2:** `config.h`: `FIRMWARE_VERSION = "0.2.0"`, add `FIRMWARE_BUILD = 2`. `infoToJson` emits `build`. Test passes.
- [ ] **Step 3:** `platformio.ini`: add
  ```ini
  ; Published builds: no secrets.h, no key logging, no ArduinoOTA. Updates arrive by POST /update.
  [env:release]
  extends = env:esp32dev
  build_flags = -std=gnu++17 -DRELEASE_BUILD
  build_src_flags =
  ```
  and replace the "dev only - remove before release" comment with a pointer to this env. `custom_sdkconfig` is inherited unchanged (do not reword it).
- [ ] **Step 4:** `ota.cpp`: wrap `#include <ArduinoOTA.h>`, `#include "secrets.h"` and every ArduinoOTA call in `#ifndef RELEASE_BUILD`. Add `setUploading`. In `markGoodIfReady`, "ready" becomes: dev `online && otaListening` (unchanged); release `online && web_api::listening()` — the meaning stays "a later update can still be pushed". `uploading()` keeps working in both builds. Update the comments in `ota.h` and `core/ota_policy.h` that mention ArduinoOTA.
- [ ] **Step 5:** `web_api`: add `listening()` returning the existing `gListening`.
- [ ] **Step 6:** `tools/wsl_build.sh`: the "built:" loop lists `esp32dev release`.
- [ ] **Step 7:** `docs/api.md`: `/info` example gains `"build":2` and `"firmware":"0.2.0"`; one line: `build` is an integer that rises with every firmware release.
- [ ] **Step 8:** Native tests pass. Build both: `run -e esp32dev` and `run -e release` (the first release build rebuilds the IDF libraries, ~15 min; background). Then prove the release image is clean: `strings` of `~/.pio-build/album-display/release/firmware.bin` (inside WSL) contains neither `prov: device key` nor `ArduinoOTA`/`Arduino OTA` markers; report the two grep counts (expect 0 and 0) and both images' sizes. Commit: `feat(fw): build number in /info and a release build without secrets or ArduinoOTA`.

### Task 4: Signing keys and tools

**Files:** Create `tools/make_keys.sh`, `tools/sign_firmware.py`, `tools/pubkey_header.py`, `tools/test_release_tools.py`. (`firmware/include/update_pubkey.h` is generated by the controller in Step 5.)

**Interfaces — Produces:**
- `tools/make_keys.sh <dir>`: creates, refusing to overwrite anything that exists: `<dir>/firmware-signing-key.pem` (`openssl ecparam -name prime256v1 -genkey -noout`), `<dir>/albumdisplay-release.jks` (keytool: alias `albumdisplay`, RSA 4096, validity 10000 days, `-dname "CN=Album Display"`), `<dir>/keystore.properties` with `storeFile` (forward-slash absolute path), `storePassword`, `keyAlias`, `keyPassword` (one random 32-character password from `openssl rand -hex 16` used for both). Prints file names only, never a password. keytool is at `/c/Program Files/Android/Android Studio/jbr/bin/keytool.exe`; a PKCS12 keystore needs store and key passwords equal.
- `python tools/sign_firmware.py <firmware.bin> <key.pem>` → prints the 88-character base64 raw `r||s` signature. Uses `openssl dgst -sha256 -sign` and converts DER to raw with stdlib code (left-pad each integer to 32 bytes).
- `python tools/sign_firmware.py --verify <firmware.bin> <key.pem> <sig>` → exit 0/1.
- `python tools/pubkey_header.py <key.pem>` → prints a header defining `constexpr uint8_t UPDATE_PUBKEY[65] = {0x04, …};` with a comment "public key; safe to publish".
- Pure functions importable for tests: `der_to_raw(der: bytes) -> bytes`, `raw_to_der(raw: bytes) -> bytes`.

- [ ] **Step 1: Failing tests** (`python -m unittest tools/test_release_tools.py`, temp dir, real openssl): `der_to_raw` pads a 31-byte `r` and strips a leading `0x00`; `raw_to_der(der_to_raw(x))` verifies with `openssl dgst -verify`; sign → `--verify` passes; flipping one byte of the file fails verification; the header output parses to 65 bytes starting `0x04` and equals `openssl ec -pubout` DER's last 65 bytes.
- [ ] **Step 2:** Run: fails. **Step 3:** Implement. **Step 4:** Tests pass. `bash -n tools/make_keys.sh` passes; run `make_keys.sh` against a **temp** directory to prove it creates three files, prints no password, and refuses a second run.
- [ ] **Step 5 (controller, not the implementer):** run `tools/make_keys.sh "C:/Users/finnw/album-display-keys"`, generate `firmware/include/update_pubkey.h`, add `RELEASE_KEYSTORE_PROPS=C:/Users/finnw/album-display-keys/keystore.properties` to `android/local.properties`.
- [ ] **Step 6:** Commit: `feat(tools): make signing keys outside the repo and sign firmware`.

### Task 5: Update rules (pure)

**Files:** Create `firmware/src/core/update_policy.{h,cpp}`, `firmware/test/test_update_policy/test_main.cpp`.

**Interfaces — Produces:**
```cpp
namespace update_policy {
constexpr size_t SIG_LEN = 64;
constexpr uint32_t STALL_MS = 15000;
struct Request { bool keyOk; bool hasLength; uint32_t contentLength; std::string signatureB64;
                 bool hotspotUp; bool updateRunning; };
struct Verdict { int status; const char* reason; };   // status 0 = accept (reason "")
Verdict admit(const Request& r, uint32_t slotBytes);
bool decodeSignature(const std::string& b64, uint8_t out[SIG_LEN]);
enum class Finish { Ok, SizeMismatch, BadSignature, WriteFailed, Timeout };
Verdict verdict(Finish f);
bool stalled(uint32_t lastByteMs, uint32_t nowMs);     // wrap-safe, true at >= STALL_MS
int percent(uint32_t done, uint32_t total);            // 0..100, total 0 -> 0
}
```
`admit` checks in this order and returns the first hit: `!keyOk` → `{401,"unauthorized"}`; `hotspotUp || updateRunning` → `{409,"busy"}`; `!hasLength` or a signature that does not decode → `{400,"bad_request"}`; `contentLength == 0 || contentLength > slotBytes` → `{413,"too_large"}`. `verdict`: Ok `{200,""}`, SizeMismatch `{400,"size_mismatch"}`, BadSignature `{422,"bad_signature"}`, WriteFailed `{500,"write_failed"}`, Timeout `{408,"timeout"}`.

- [ ] **Step 1: Failing tests:** one per `admit` branch plus the ordering (wrong key *and* oversized → 401; busy *and* bad signature → 409); accept at `contentLength == slotBytes`, reject at `slotBytes + 1`; `decodeSignature`: a valid 88-char string → the 64 bytes; 87 chars, 89 chars, a 64-byte value in URL-safe alphabet, missing padding, embedded space, and base64 of 63 or 65 bytes all → false; every `Finish` value's status and reason; `stalled` at 14999 / 15000 and across the 32-bit wrap; `percent` 0, 50, 100 and clamped when `done > total`.
- [ ] **Step 2:** Fails. **Step 3:** Implement (own base64 decoder; no library). **Step 4:** Native tests pass. **Step 5:** Commit: `feat(fw): rules for accepting a firmware update`.

### Task 6: Receive, verify and commit an update on the display

**Files:** Create `firmware/src/hw/update_receiver.{h,cpp}`. Modify `firmware/src/hw/web_api.cpp`, `firmware/src/hw/panel.{h,cpp}`, `firmware/src/main.cpp`, `docs/api.md`. Add tests to `firmware/test/test_update_policy/test_main.cpp` only if new pure logic appears.

**Interfaces — Consumes:** `update_policy::*` (Task 5), `UPDATE_PUBKEY` (Task 4), `ota::setUploading` and `web_api::listening` (Task 3). **Produces:**
```cpp
namespace update_receiver {
bool active();                                   // true from accept until commit or abort
update_policy::Verdict begin(uint32_t size, const uint8_t sig[update_policy::SIG_LEN]);  // status 0 = started
bool write(const uint8_t* data, size_t n);       // false after a failure; later calls are ignored
update_policy::Verdict finish();                 // verifies and commits; on Ok the boot slot is switched
void abort();                                    // safe to call at any time, any number of times
}
namespace panel { void showUpdateProgress(int pct); }   // plain bar; no-op while the panel is powered off
```
Route `POST /update` as in the spec §4.

- [ ] **Step 1:** Read the framework's raw-body support before writing anything: `C:\Users\finnw\.platformio\packages\framework-arduinoespressif32\libraries\WebServer\src\` (`WebServer.h`, `Parsing.cpp`: `HTTPRaw`, `RAW_START/RAW_WRITE/RAW_END/RAW_ABORTED`, `clientContentLength()`, how `on(uri, method, fn, ufn)` routes a non-form body). If a raw body cannot reach an upload callback for `Content-Type: application/octet-stream`, stop and report NEEDS_CONTEXT with what the source shows.
- [ ] **Step 2:** `update_receiver`: `esp_ota_get_next_update_partition` → `esp_ota_begin` with `OTA_WITH_SEQUENTIAL_WRITES` (no multi-second erase before the first byte), `mbedtls_sha256` running hash, `esp_ota_write` per chunk. `finish()`: byte count must equal `size` (`SizeMismatch`); verify the signature over the digest with mbedTLS ECDSA on SECP256R1 using `UPDATE_PUBKEY` (`BadSignature`) **before** `esp_ota_end` + `esp_ota_set_boot_partition`; any ESP error → `WriteFailed`. Every non-Ok path calls `esp_ota_abort`, frees contexts and leaves `active() == false`. No buffer larger than the incoming chunk is allocated.
- [ ] **Step 3:** `web_api.cpp`: collect `X-Update-Signature` alongside `X-Device-Key`. Register `/update` with a completion handler and a raw handler. At `RAW_START` build `update_policy::Request` (`keyOk` via the existing constant-time `keyMatches`, **not** `authorized()`, which sends a response) and call `admit`; if rejected remember the verdict and discard the body; if accepted call `update_receiver::begin`, then `ota::setUploading(true)` and `panel::showUpdateProgress(0)`. `RAW_WRITE` → `write` and redraw when `update_policy::percent` changes. `RAW_ABORTED` → `abort()`. The completion handler sends the remembered verdict, or `finish()`'s: `200 {"ok":true,"build":<FIRMWARE_BUILD of the running image>}` then a restart 500 ms later using the same deferred pattern as `/reset`; otherwise `sendError(status, reason)`. On every non-Ok ending: `ota::setUploading(false)` and let the normal `tick()` repaint. In `web_api::loop()`, if `active()` and `update_policy::stalled(lastByteMs, millis())` → `abort()` and clean up the same way.
- [ ] **Step 4:** `panel.cpp`: `showUpdateProgress(pct)` — black frame, a 48×6 px outlined bar centred at y≈29 filled left to right in white at the current brightness; takes `panel::Lock`. `main.cpp` `tick()`: return before the panel-content decision while `update_receiver::active()`; power-off still wins (bar is not drawn while off).
- [ ] **Step 5:** `docs/api.md`: add the route (request headers, the exact status/reason table from Task 5, "the display restarts about half a second after `200`", "poll `GET /info` and compare `build`"), and note that ArduinoOTA exists in development builds only.
- [ ] **Step 6:** Native tests pass; `run -e esp32dev` and `run -e release` both build; report sizes and the free-heap-relevant facts you can state from code (largest allocation during an update). Commit: `feat(fw): POST /update streams a signed firmware image to the spare slot`.

### Task 7: App build types, version, install permission, installer

**Files:** Modify `android/app/build.gradle.kts`, `android/app/src/main/AndroidManifest.xml`, `android/app/src/test/java/com/albumdisplay/app/SanityTest.kt`. Create `android/app/src/main/res/xml/file_paths.xml`, `android/app/src/main/java/com/albumdisplay/app/update/ApkInstaller.kt`.

**Interfaces — Produces:** `BuildConfig.UPDATE_REPO == "finnjones/album-display"`; `BuildConfig.VERSION_CODE == 2`; `interface ApkInstaller { fun install(apk: File) }`; `class AndroidApkInstaller(context: Context) : ApkInstaller` (FileProvider authority `${applicationId}.files`, `ACTION_VIEW` with type `application/vnd.android.package-archive`, `FLAG_GRANT_READ_URI_PERMISSION | FLAG_ACTIVITY_NEW_TASK`); cache sub-folder `updates/` exposed by `file_paths.xml`.

- [ ] **Step 1:** `build.gradle.kts`: `versionCode = 2`, `versionName = "0.2.0"`, `buildConfigField("String","UPDATE_REPO","\"finnjones/album-display\"")`. `signingConfigs.create("release")` filled from the properties file named by `local.properties` key `RELEASE_KEYSTORE_PROPS` (or env `ALBUM_KEYSTORE_PROPS`); when neither is set the release type stays unsigned and **debug builds and tests still work**. `buildTypes { debug { applicationIdSuffix = ".debug" }; release { isMinifyEnabled = false; signingConfig = … } }`.
- [ ] **Step 2:** Manifest: `<uses-permission android:name="android.permission.REQUEST_INSTALL_PACKAGES" />`; `<provider androidx.core.content.FileProvider … android:authorities="${applicationId}.files" exported=false grantUriPermissions=true>` with `@xml/file_paths` (`<cache-path name="updates" path="updates/" />`).
- [ ] **Step 3:** `SanityTest`: expect `com.albumdisplay.app.debug` for the debug variant and `BuildConfig.UPDATE_REPO == "finnjones/album-display"`.
- [ ] **Step 4:** `ApkInstaller.kt` as above (no unit test: it only builds an intent).
- [ ] **Step 5:** App command passes (snapshots unchanged). With keys present (after Task 4 Step 5) also run `./gradlew :app:assembleRelease` and report the APK path and that `apksigner`/`keytool -printcert -jarfile` shows the `CN=Album Display` certificate. Commit: `feat(app): signed release build, 0.2.0, and permission to install its own updates`.

### Task 8: Read the release manifest and decide what is available

**Files:** Create `android/.../update/ReleaseManifest.kt`, `UpdateStore.kt`, `UpdateChecker.kt`, `UpdateStatus.kt`; tests `android/app/src/test/java/com/albumdisplay/app/update/UpdateCheckerTest.kt`, `UpdateStatusTest.kt`. Modify `api/ApiModels.kt` (`Info` gains `val build: Int? = null`), `api/ApiModelsTest.kt`.

**Interfaces — Produces:**
```kotlin
@Serializable data class AppEntry(val versionCode: Int, val versionName: String, val file: String, val size: Long, val sha256: String)
@Serializable data class FirmwareEntry(val build: Int, val version: String, val file: String, val size: Long, val sha256: String, val signature: String)
@Serializable data class ReleaseManifest(val manifest: Int, val tag: String, val app: AppEntry, val firmware: FirmwareEntry)
const val SUPPORTED_MANIFEST = 1

interface UpdateStore { suspend fun load(): Pair<Long, String>?; suspend fun save(checkedAtMs: Long, json: String) }  // DataStore file "updates"; survives DeviceStore.clear()
sealed interface CheckResult { data class Ready(val manifest: ReleaseManifest, val checkedAtMs: Long) : CheckResult
                               data class TooNew(val checkedAtMs: Long) : CheckResult; data object Failed : CheckResult }
class UpdateChecker(client: OkHttpClient, base: HttpUrl /* https://github.com/ */, repo: String, store: UpdateStore, now: () -> Long) {
    suspend fun check(force: Boolean): CheckResult      // network at most every 6 h unless force; otherwise the stored manifest
    fun assetUrl(tag: String, file: String): HttpUrl    // <base><repo>/releases/download/<tag>/<file>
}
enum class AppUpdate { UpToDate, Available }
enum class DisplayUpdate { Unknown, UpToDate, Available, NeedsCable }
fun appUpdate(currentVersionCode: Int, m: ReleaseManifest): AppUpdate
fun displayUpdate(info: Info?, m: ReleaseManifest): DisplayUpdate   // null info -> Unknown; info.build == null -> NeedsCable
```
Manifest URL: `<base><repo>/releases/latest/download/manifest.json` (redirects followed).

- [ ] **Step 1: Failing tests** (MockWebServer as `base`, in-memory `UpdateStore`, injected clock): a good manifest (use the spec's example values) → `Ready`, request path `/finnjones/album-display/releases/latest/download/manifest.json`; second `check(false)` within 6 h makes **no** request and returns the stored manifest; after 6 h + 1 ms it requests again; `check(true)` always requests; **404 with an HTML body → `Failed`**; **truncated JSON → `Failed`**; **JSON missing `firmware.signature` → `Failed`**; **`"manifest": 2` → `TooNew`**; a 302 to another MockWebServer path is followed; a network failure with a stored manifest → `Failed` (not the stale one) when `force`, stored one when not forced; file names containing `/` or `..` in the manifest → `Failed`; `assetUrl("r2","AlbumDisplay.apk")` path. `UpdateStatus`: versionCode 2 vs 2 → UpToDate, 2 vs 3 → Available, 3 vs 2 → UpToDate; info null / `build=null` / build 2 vs 2 / 2 vs 3. `ApiModelsTest`: `/info` JSON with and without `build` both parse.
- [ ] **Step 2:** Fails. **Step 3:** Implement (`ApiJson` for parsing; a `DataStoreUpdateStore(context)`). **Step 4:** App command passes. **Step 5:** Commit: `feat(app): read the release manifest and work out what can be updated`.

### Task 9: Download and verify a release file

**Files:** Create `android/.../update/Downloader.kt`; test `update/DownloaderTest.kt`.

**Interfaces — Produces:**
```kotlin
sealed interface DownloadResult { data class Ok(val file: File) : DownloadResult
                                  data object Corrupt : DownloadResult; data object Failed : DownloadResult }
class Downloader(client: OkHttpClient, private val dir: File /* cacheDir/updates */) {
    suspend fun fetch(url: HttpUrl, name: String, size: Long, sha256: String, onProgress: (Float) -> Unit): DownloadResult
}
fun sha256Hex(file: File): String
```
Behaviour: if `dir/name` exists with the right size and hash, return it without a request. Otherwise download to `name.part`, hash while writing, and only on a size and hash match rename to `name`. Any mismatch → delete the part file → `Corrupt`. IO error or non-200 → delete the part file → `Failed`. Other files in `dir` are deleted before a new download (one APK and one firmware at most are kept: delete only files whose names differ from the two current ones passed in).

- [ ] **Step 1: Failing tests** (MockWebServer, `TemporaryFolder`): happy path writes the file and reports progress ending at `1f`; **body one byte short → `Corrupt` and no file or `.part` left**; **right size, wrong content → `Corrupt`**; **a stale `name` with wrong hash is replaced**; **a leftover `.part` is overwritten**; cached good file → zero requests; HTTP 500 → `Failed`; connection dropped mid-body (`SocketPolicy.DISCONNECT_DURING_RESPONSE_BODY`) → `Failed` and nothing left; `sha256Hex` of `"abc"` is `ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad`.
- [ ] **Step 2:** Fails. **Step 3:** Implement on `Dispatchers.IO`, 64 KB buffer. **Step 4:** Passes. **Step 5:** Commit: `feat(app): download release files and refuse corrupt ones`.

### Task 10: Send firmware to the display and wait for it to come back

**Files:** Modify `android/.../api/DisplayApi.kt`, `api/DisplayApiTest.kt`. Create `android/.../update/AwaitBuild.kt`, test `update/AwaitBuildTest.kt`.

**Interfaces — Produces:**
```kotlin
// ApiResult gains:  data class Refused(val code: Int, val reason: String) : ApiResult<Nothing>
suspend fun DisplayApi.updateFirmware(file: File, signature: String, onProgress: (Float) -> Unit): ApiResult<Unit>
enum class UpdateOutcome { Updated, RolledBack, NoAnswer }
suspend fun awaitBuild(poll: suspend () -> ApiResult<Info>, target: Int, previous: Int,
                       timeoutMs: Long = 90_000, intervalMs: Long = 2_000, graceMs: Long = 10_000): UpdateOutcome
```
`updateFirmware`: `POST update`, headers `X-Device-Key`, `X-Update-Signature`, `Content-Type: application/octet-stream`, fixed `Content-Length`; a streaming `RequestBody` that reports progress; its own client limits (`callTimeout` none, `writeTimeout` 30 s, `readTimeout` 60 s) — other calls keep 5 s/10 s. `200` → `Ok(Unit)`; `401` → `Unauthorized`; any other status with a JSON `{"error":…}` body → `Refused(code, reason)`; without one → `UnexpectedStatus`; IO failure → `Unreachable`. `awaitBuild`: `Updated` as soon as `build == target`; `RolledBack` when the display answers with `build == previous` after `graceMs` has passed (it may answer with the old build briefly before restarting); `NoAnswer` at the timeout.

- [ ] **Step 1: Failing tests.** `DisplayApiTest`: request has both headers, the right `Content-Length`, body bytes equal the file; progress reaches `1f`; `422 {"error":"bad_signature"}` → `Refused(422,"bad_signature")`; `409 {"error":"busy"}` → `Refused(409,"busy")`; `401` → `Unauthorized`; `500` with no body → `UnexpectedStatus(500)`; server closes mid-upload → `Unreachable`; a 12 s server delay before the response does **not** time out (proves the separate limits) while `state()` still times out at ~10 s. `AwaitBuildTest` (virtual time): unreachable ×3 then build 3 → `Updated`; old build at 2 s then new at 8 s → `Updated`; old build still at 12 s → `RolledBack`; never reachable → `NoAnswer` at 90 s; `Info.build == null` answers count as "old".
- [ ] **Step 2:** Fails. **Step 3:** Implement. **Step 4:** App command passes. **Step 5:** Commit: `feat(app): send a firmware file to the display and confirm the new build`.

### Task 11: Updates state

**Files:** Create `android/.../settings/UpdatesViewModel.kt`; test `settings/UpdatesViewModelTest.kt`. Modify `AppGraph.kt`.

**Interfaces — Consumes:** Tasks 7–10. **Produces:**
```kotlin
object UpdateMessages {  // exact copy
    const val CHECK_FAILED = "Couldn't check for updates."
    const val TOO_OLD = "This version of the app is too old to read the latest release. Update the app first."
    const val DOWNLOAD_FAILED = "Couldn't download the update. Check your internet connection and try again."
    const val DOWNLOAD_CORRUPT = "The download was damaged. Try again."
    const val INSTALL_HANDED_OVER = "Follow Android's steps to finish installing."
    const val DISPLAY_UNREACHABLE = "Couldn't reach the display. Check that it is on and on the same Wi-Fi."
    const val DISPLAY_UPDATED = "The display is up to date."
    const val DISPLAY_ROLLED_BACK = "The new version didn't start properly, so the display went back to the previous one."
    const val DISPLAY_NO_ANSWER = "The display hasn't come back yet. Check that it is on, then check again."
    const val DISPLAY_REFUSED = "The display refused the update"   // + " (<reason>)."
    const val SEND_FAILED = "Sending the update was interrupted. Try again."
    const val NEEDS_CABLE = "This display needs its first update by cable."
}
sealed interface UpdatePhase { data object Idle; data object Checking
    data class Downloading(val what: String, val fraction: Float); data class Sending(val fraction: Float); data object Restarting }
data class UpdatesUi(val appVersion: String, val latestApp: String? = null, val app: AppUpdate? = null,
                     val displayVersion: String? = null, val latestDisplay: String? = null, val display: DisplayUpdate = DisplayUpdate.Unknown,
                     val checkedAtMs: Long? = null, val phase: UpdatePhase = UpdatePhase.Idle,
                     val message: String? = null, val error: String? = null) { val busy get() = phase != UpdatePhase.Idle }
class UpdatesViewModel(checker, downloader, installer, apiProvider: suspend () -> DisplayApi?, appVersionCode: Int, appVersionName: String,
                       dispatcher = Dispatchers.Main.immediate, await = ::awaitBuild, sendRetries: Int = 2) : ViewModel() {
    val ui: StateFlow<UpdatesUi>; fun refresh(force: Boolean = false); fun updateApp(); fun updateDisplay()
}
```
`AppGraph` gains `updateChecker`, `downloader`, `apkInstaller` and a shared `suspend fun updateAvailable(): Boolean` (stored manifest only, no network beyond the 6 h rule; true when the app or the display has one).

- [ ] **Step 1: Failing tests** (same style as `SettingsViewModelTest`: real `DisplayApi` against MockWebServer, fakes for checker/downloader/installer): refresh fills versions and both statuses; `TooNew` → `TOO_OLD` and only the app update offered; check failure on `refresh(true)` → `CHECK_FAILED`, silent on `refresh(false)`; `updateApp` → Downloading → installer called once with the file → `INSTALL_HANDED_OVER`; `Corrupt` → `DOWNLOAD_CORRUPT`, installer not called; `updateDisplay` happy path passes through Downloading, Sending, Restarting and ends `DISPLAY_UPDATED` with `display == UpToDate`; **`Refused(422,"bad_signature")` → "The display refused the update (bad_signature)." and no retry**; **`Unreachable` during send is retried twice then `SEND_FAILED`** (three POSTs seen); **`RolledBack` → `DISPLAY_ROLLED_BACK`; `NoAnswer` → `DISPLAY_NO_ANSWER`**; no saved display → `DISPLAY_UNREACHABLE`; `NeedsCable` → `updateDisplay()` does nothing; any call while `busy` is ignored; after every ending `phase == Idle`.
- [ ] **Step 2:** Fails. **Step 3:** Implement. **Step 4:** App command passes. **Step 5:** Commit: `feat(app): update state for the app and the display`.

### Task 12: Updates on screen

**Files:** Create `android/.../settings/UpdatesCard.kt`; modify `settings/SettingsScreen.kt`, `settings/SettingsSnapshotTest.kt`, `home/HomeViewModel.kt`, `home/HomeScreen.kt`, `home/HomeSnapshotTest.kt`, `home/HomeViewModelTest.kt`, `nav/AppNav.kt`, `MainActivity.kt`.

**Interfaces — Consumes:** `UpdatesUi`, `UpdatesViewModel`, `AppGraph.updateAvailable`. **Produces:** `@Composable fun UpdatesCard(ui: UpdatesUi, nowMs: Long, onUpdateApp: () -> Unit, onUpdateDisplay: () -> Unit, onCheck: () -> Unit)`; `HomeUi.updateAvailable: Boolean`; `HomeContent(…, onUpdate: () -> Unit)`.

Layout of `UpdatesCard` (a `VinylCard`, placed in `SettingsContent` after the display card and before the error/notice lines):

```
Updates                                   (titleMedium)
App       0.2.0    0.2.1 available         [ Update app ]      PrimaryPill
Display   0.2.0    Up to date
Checked 2 minutes ago                      [ Check now ]       OutlinePill
```
Right-hand status text per state — app: "Up to date" / "`<versionName>` available"; display: "Up to date" / "`<version>` available" / "Not connected" (Unknown) / `NEEDS_CABLE`. `Update display` is a `PrimaryPill` shown only for `Available`. While busy: all pills disabled and a `LinearProgressIndicator` (teal) under a line "Downloading the app… 43%" / "Downloading the display update… 43%" / "Sending to the display… 43%" / "The display is restarting…" (indeterminate) / "Checking…". `message` in plain bodyLarge, `error` in `colorScheme.error`. "Checked" text: "just now" (< 1 min), "N minutes ago", "N hours ago", "Not checked yet". Home: a teal `NoticeCard("An update is available.", action = "Open Settings")` after the relink card.

- [ ] **Step 1:** Snapshot tests first (light and dark for the idle-with-updates state; light only for: up to date, downloading 43 %, sending 43 %, restarting, error, needs cable, not connected) in `SettingsSnapshotTest`; `HomeSnapshotTest` gains `updateLight`/`updateDark`. `HomeViewModelTest`: `updateAvailable` is read once on `start()` and reflected in `HomeUi`. Run `verifyPaparazziDebug`: the new tests fail for missing goldens.
- [ ] **Step 2:** Implement the card, wire `SettingsScreen` (own `UpdatesViewModel` from `AppNav`'s `viewModel { }`; `refresh()` in the existing `LaunchedEffect`), the Home note (`onUpdate = { nav.navigate(Routes.settings()) }`), and keep the screen awake while `ui.busy` (`DisposableEffect` adding/clearing `FLAG_KEEP_SCREEN_ON` on the activity window).
- [ ] **Step 3:** `./gradlew :app:recordPaparazziDebug`, look at each new PNG (text not clipped at Pixel 5 width, contrast in dark), then the full app command passes with existing goldens unchanged except `Settings*` and the new files.
- [ ] **Step 4:** Commit: `feat(app): Updates section in Settings and an update note on Home`.

### Task 13: Release script, leak check, README

**Files:** Create `tools/leak_check.py`, `tools/release.sh`, `README.md`, `THIRD_PARTY_NOTICES.md`; extend `tools/test_release_tools.py`.

**Interfaces — Consumes:** `sign_firmware.py` (Task 4), env `release` (Task 3), `:app:assembleRelease` (Task 7). **Produces:**
- `python tools/leak_check.py <firmware.bin> <secrets.h>` → exit 0 clean; exit 1 and the **names** (never values) of macros whose values were found; exit 2 if `secrets.h` is missing, has no string macros, or a value is shorter than 6 characters; also exit 1 if the bytes `prov: device key` occur. Importable `find_leaks(blob: bytes, header_text: str) -> list[str]`.
- `tools/release.sh build` → clean-tree check (`git status --porcelain` empty apart from untracked files it does not own is **not** enough: tracked changes fail it), firmware native tests, app unit tests, `run -e release`, copy the image out of WSL, leak check, sign, `:app:assembleRelease`, then write `release-out/AlbumDisplay.apk`, `release-out/albumdisplay-firmware.bin`, `release-out/manifest.json` (shape and field names exactly as spec §5; `tag` = `r<N>`, N = one more than the highest existing `r*` tag, first is `r1`) and print a summary: tag, both versions, sizes, hashes, leak-check result. Refuses if neither `versionCode` nor `FIRMWARE_BUILD` is higher than in the previous release's manifest (fetched with `gh release download <prev> -p manifest.json`; skipped for `r1`).
- `tools/release.sh publish` → requires a `release-out/manifest.json` built from the current `HEAD`, then `git push origin master`, `git tag <tag>`, `git push origin <tag>`, `gh release create <tag> release-out/* --title … --notes …`. It asks "Publish <tag> to finnjones/album-display? [y/N]" and does nothing without `y`.
- `README.md` (short, plain): what it is; that Releases are for the owner's own display; how updating works from the app; **Recovery** (lost phone/app → USB cable to the PC, erase and reflash; lost app key → uninstall and set up again; lost firmware key → cable reflash); where the keys live and that they must be backed up. No build guide. `THIRD_PARTY_NOTICES.md`: each library compiled into the published files with its licence (firmware: arduino-esp32/ESP-IDF, ESP32-HUB75-MatrixPanel-DMA, Adafruit GFX, ArduinoJson, TJpg_Decoder; app: read `android/gradle/libs.versions.toml`), and a line that the full source is in this repo.

- [ ] **Step 1: Failing tests** for `find_leaks`: a blob containing one macro's value → that macro's name; none → `[]`; a 5-character value → raises the "cannot check" error; header with `#define X "a\"b"` escapes handled; numeric and non-string macros ignored; `prov: device key` flagged. Manifest writer (a small Python helper inside the script's directory, `tools/write_manifest.py`) produces JSON that round-trips to the spec's field set with correct size and SHA-256 for two temp files.
- [ ] **Step 2:** Fails. **Step 3:** Implement. **Step 4:** `python -m unittest tools/test_release_tools.py` passes; `bash -n tools/release.sh`; `tools/release.sh build` is **not** run by the implementer (the controller runs it).
- [ ] **Step 5:** Commit: `feat(tools): build, check and publish a release; README and notices`.

### Task 14: Device checks, publishing and the changeover (controller with the owner)

Not for a subagent. Nothing here is marked done without the owner.

- [ ] Dev build with `POST /update` onto the display by the old route; with the key held for bench work: wrong key → `401`; wrong signature → `422 bad_signature`; cut-off upload → display back to covers with no restart and the next upload accepted; a correctly signed dev image → restart into it, `build` reported, cover speed unchanged.
- [ ] `tools/release.sh build`; show the owner the contents list (`git ls-files` summary, the five public items from the spec, the three release files).
- [ ] With the owner's yes: `winget install GitHub.cli`; the owner runs `gh auth login`; `gh repo create finnjones/album-display --public --source . --remote origin`; `tools/release.sh publish` (r1).
- [ ] Changeover exactly as spec §9 (reset from the old app → cable-flash release firmware → set up with the **old** app → reset → uninstall → install the new app from the release page → set up).
- [ ] Bump both versions (0.2.1, code 3 / build 3) with one visible change, publish r2, and the owner taps **Update app** and **Update display**.
- [ ] Record results in `docs/acceptance-updates.md`; remind the owner to back up `C:\Users\finnw\album-display-keys\`.
