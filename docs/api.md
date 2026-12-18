# Album display local HTTP API

Base URL: `http://albumdisplay.local` (or the mDNS-resolved IP), port 80. Bodies are JSON, UTF-8.

Every route except `GET /info` needs the header `X-Device-Key: <64 hex>`; otherwise the device
answers `401 {"error":"unauthorized"}`. Bad input gives `400 {"error":"<reason>"}`.

| Method + path | Request | Response |
| --- | --- | --- |
| `GET /info` | - | `200 {"name":"AlbumDisplay-3F2A","firmware":"0.2.0","build":2,"api":1,"setUp":true}` |
| `GET /state` | - | `200 {"power":{"on":false,"reason":"schedule","manualOnRemainingS":0,"nextChange":"07:00"},"brightness":60,"cover":{"id":"…","title":"…"},"spotify":"linked","clockSynced":true,"lastError":""}`. `reason` is one of `schedule, manual_on, manual_off, clock_not_synced, schedule_disabled`; `nextChange` is `"HH:MM"` or `null`; `cover` is `null` when none; `spotify` is one of `not_linked, linked, needs_relink` |
| `GET /cover.raw` | - | `200` `application/octet-stream`, 8192 bytes, 64x64 RGB565 little-endian, row-major from top-left; `404` when none |
| `GET /settings` | - | `200 {"brightness":60,"tz":"AEST-10AEDT,M10.1.0,M4.1.0/3","schedule":{"enabled":true,"everyday":{"off":"22:30","on":"07:00"},"weekend":null}}` |
| `PUT /settings` | same shape, all fields required | `204`; `400` leaves settings unchanged |
| `POST /power` | `{"mode":"on"}` / `"off"` / `"auto"` (cancel override) | `204` |
| `POST /spotify` | `{"clientId":"…","refreshToken":"…"}` | `204` |
| `DELETE /spotify` | - | `204` |
| `POST /reset` | - | `202`, then factory reset and reboot into setup |
| `POST /update` | raw firmware file, see below | `200 {"ok":true,"build":<n>}`, then the display restarts |

## Notes

- `build` in `GET /info` is an integer that rises with every firmware release.
- `POST /spotify` and `DELETE /spotify` return `204` once the request is accepted; the device
  applies it shortly after, so poll `GET /state` and watch `spotify`.
- The refresh token is never returned by any route.
- `POST /reset` answers first, then resets about half a second later.
- `lastError` is `""` or the most recent unresolved problem; each code clears itself once the same
  step succeeds again:
  - `spotify_link_save_failed`: `POST /spotify` was accepted but the token could not be saved to
    flash, so the display is not linked (`spotify` is `not_linked`); send it again.
  - `spotify_unreachable`: the last Spotify call failed (network, TLS or a 5xx); retrying with
    back-off (30 s doubling to 5 min).
  - `spotify_rate_limited`: Spotify answered 429; waiting for its `Retry-After`.
  - `cover_download_failed`, `cover_decode_failed`: the new album's image could not be fetched or
    decoded; the previous cover stays. A decode failure is not retried for that album.
  - `cover_save_failed`: the cover is showing but could not be saved to flash (it will not come
    back after a power cut).
  - `out_of_memory`: a poll ran out of RAM; the cover stays and polling backs off.
- `cover.title` is `""` for a cover restored from flash at boot until the first Spotify poll.
- While the panel is off (schedule or manual), the display does not poll Spotify; it polls once
  as soon as it is on again.

## `POST /update`

Installs a new display firmware. Headers (all required):

- `X-Device-Key: <64 hex>` as for every route.
- `Content-Type: application/octet-stream` (anything but `multipart/*`).
- `Content-Length: <bytes>`: the exact size of the file. Chunked bodies are refused.
- `X-Update-Signature: <88 characters>`: standard base64 with padding of the 64-byte raw `r||s`
  ECDSA P-256 signature over the SHA-256 of the whole file. No spaces or line breaks.

The body is the raw firmware file. The display writes it to the spare slot as it arrives, checks the
byte count and then the signature (against a public key built into the display) and only then makes
the new image the one it boots. A bad file never replaces the running one.

| Status | `error` | Meaning |
| --- | --- | --- |
| `200` | - | Installed: `{"ok":true,"build":<n>}`, where `build` is the build that answered (the old one); the new build shows in `/info` after the restart. The display restarts about half a second later. |
| `400` | `bad_request` | `Content-Length` missing, not a number, or the signature header is missing or malformed |
| `401` | `unauthorized` | Wrong or missing `X-Device-Key` |
| `409` | `busy` | The setup hotspot is up, or another update is running or about to restart |
| `413` | `too_large` | The file is empty or larger than the spare slot (1,966,080 bytes) |
| `422` | `bad_signature` | The signature does not match the file |
| `500` | `write_failed` | Flash write failed, or the written image was rejected |

If no body data arrives for 15 s, or the connection drops before the whole file is in, the display
drops the connection after 15 s without data and discards the partial file; there is no HTTP answer
to read, so send again.

After any non-`200` result the running firmware is untouched and the display is back to normal
(Spotify polling resumes, the picture is redrawn); a new `POST /update` is accepted at once. While
an update is running Spotify polling pauses and the panel shows a progress bar (not shown while the
panel is off). After `200`, poll `GET /info` until it answers again and compare `build`: a new
image that does not come online within two minutes is rolled back by the display, and `build`
stays at the old number.

## Development builds only: `GET /log`

> **Development builds only.** `/log` exists only in firmware built with `-DDEV_LOG_KEY` (the
> current dev build in `platformio.ini`). Release builds do not have it and answer `404`. It is not
> part of the app contract; the app must not use it.

| Request | Response |
|---|---|
| `GET /log` | `200 text/plain`, the last 4 KB of the device's serial log, oldest first, each line prefixed `[millis] `. Needs `X-Device-Key` like every other route (`401` otherwise). Sent chunked. |
| `GET /log?clear=1` | Same, then empties the log. |

The key line printed at boot (`prov: device key ...`) is written to the hardware serial only and
never appears in `/log`.

## Development builds only: `POST /dev/show`

> **Development builds only.** Like `/log`, this route exists only in firmware built with
> `-DDEV_LOG_KEY`. Release builds answer `404`. It is not part of the app contract.

Plays the setup show (the record-player animation) on a display that is already set up, so it can
be watched repeatedly. It shows the setup code for 2 s, then runs scripted events: the swirl, a
successful Wi-Fi join, the Spotify link, and the saved cover slides in at the end. The real Wi-Fi
and Spotify state is ignored while it runs. Nothing is saved, but when it ends the saved cover is drawn
again through the normal path, which republishes it and clears the title until the next Spotify poll;
with no saved cover the display publishes "no cover".

| Request | Response |
|---|---|
| `POST /dev/show` | `204` (no body) when the replay started. Needs `X-Device-Key` like every other route (`401` otherwise). |
| `POST /dev/show?fail=1` | Same, but the Wi-Fi join fails: the record winds down and stops, then the normal picture comes back. |

| Status | `error` | When |
|---|---|---|
| `409` | `busy` | A show or replay is already running, the setup hotspot is up, or an update is in progress |

## Development builds only: ArduinoOTA

Development builds (`-e esp32dev`) also run ArduinoOTA for bench flashing over the network. Release
builds do not include it; they are updated only through `POST /update`.
