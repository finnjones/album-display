# Album display local HTTP API

Base URL: `http://albumdisplay.local` (or the mDNS-resolved IP), port 80. Bodies are JSON, UTF-8.

Every route except `GET /info` needs the header `X-Device-Key: <64 hex>`; otherwise the device
answers `401 {"error":"unauthorized"}`. Bad input gives `400 {"error":"<reason>"}`.

| Method + path | Request | Response |
| --- | --- | --- |
| `GET /info` | - | `200 {"name":"AlbumDisplay-3F2A","firmware":"0.2.0","build":2,"api":1,"setUp":true,"rssi":-71}`. `rssi` (dBm, the smoothed Wi-Fi signal, see `wifi.rssi` below) is left out when the display has no signal figure and by older firmware |
| `GET /state` | - | `200 {"power":{"on":false,"reason":"schedule","manualOnRemainingS":0,"nextChange":"07:00"},"brightness":60,"cover":{"id":"…","title":"…"},"spotify":"linked","clockSynced":true,"lastError":""}`. `reason` is one of `schedule, manual_on, manual_off, clock_not_synced, schedule_disabled`; `nextChange` is `"HH:MM"` or `null`; `cover` is `null` when none; `spotify` is one of `not_linked, linked, needs_relink`. Newer firmware adds `wifi`, `uptimeS`, `lastReset`, `heap` and `poll` (see "Wi-Fi and health fields" below) |
| `GET /wifi/history` | - | `200 {"minutes":120,"rssiMin":[-70,-71,null,-88],"ok":[true,true,false,null]}`, see "Wi-Fi and health fields" below. Older firmware answers `404` |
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
  - `spotify_rate_limited`: Spotify answered 429. Nothing is sent to Spotify until its wait is over (release 10 on:
    the wait survives a restart; `spotifyLimit` below says which limit and how long is left). It clears at the next
    successful check.
  - `cover_download_failed`, `cover_decode_failed`: the new album's image could not be fetched or
    decoded; the previous cover stays. A decode failure is not retried for that album.
  - `cover_save_failed`: the cover is showing but could not be saved to flash (it will not come
    back after a power cut).
  - `out_of_memory`: a poll ran out of RAM; the cover stays and polling backs off.
- `cover.title` is `""` for a cover restored from flash at boot until the first Spotify poll.
- While the panel is off (schedule or manual), the display does not poll Spotify; it polls once
  as soon as it is on again.
- How often it checks (release 10 on, `firmware/src/core/poll_schedule.h`): every 15 s while music plays, plus a
  check 1 s after the song should end; every 30 s for the first 10 min paused, then every 60 s; every 30 s for the
  first 5 min with nothing playing, every 60 s until 30 min, then every 120 s. Spotify's limits slow this further
  (`spotifyLimit` below).

## Wi-Fi and health fields

Newer firmware adds these to `GET /state` (all always present there; older firmware has none of them):

```json
"wifi": {"rssi": -71, "quality": "fair", "bssid": "aa:bb:cc:dd:ee:ff", "channel": 6,
         "drops": 2, "rejoins": 1, "lastDrop": "beacon_timeout", "sinceOkS": 3, "probeOk": true},
"uptimeS": 11520, "lastReset": "power_on",
"heap": {"free": 41000, "largest": 30000, "minFree": 21000},
"poll": {"ok": 5123, "failed": 17, "opened": 5140, "reused": 0},
"spotifyLimit": {"mode": "held", "holdS": 17866, "lastReason": "quota", "lastRetryAfterS": 17867, "lastAgoS": 1,
                 "hits": 1, "lastHour": 3, "lastDay": 980}
```

(`spotifyLimit` from release 10 on; older firmware leaves it out.)

- `wifi.rssi`: the Wi-Fi signal in dBm, the median of the last five samples taken every 5 s while joined;
  `null` while not joined.
- `wifi.quality`: `good` (-65 or better), `fair` (-66 to -75), `weak` (-76 to -85), `very_weak` (below -85),
  or `""` when `rssi` is `null`.
- `wifi.bssid`, `wifi.channel`: the access point the display is joined to (lower-case address) and its
  channel; `""` and `0` while not joined.
- `wifi.drops`: losses of the access point link since power-on. A loss counts once however long it lasts,
  and a re-join the display started itself is not a drop. `wifi.lastDrop` is the reason of the most recent
  one as a short lower-case name (for example `beacon_timeout`, `auth_expire`, `assoc_leave`; an unlisted
  code reads `reason_<number>`), `""` when there has been none.
- `wifi.rejoins`: times the display left the network and joined it again by itself, because nothing had got
  through for 2 minutes while attempts kept failing, or because it got no address after the previous re-join.
- `wifi.sinceOkS`: seconds since anything last got through (an outbound request got an HTTP status, a local
  API request was answered, or the router answered a probe); `null` until the first time.
- `wifi.probeOk`: whether the router has ever answered the display's probe (an ICMP echo sent after 30 s
  with nothing getting through). Some routers never answer; then probe failures are not held against the
  link.
- `uptimeS`: seconds since the display started. `lastReset`: why it last started, one of `power_on`,
  `brownout`, `panic`, `watchdog`, `software` (a restart the firmware asked for, for example after an
  update), `other`.
- `heap`: 8-bit heap in bytes: free now, its largest free block now, and the lowest free figure seen since
  start.
- `poll`: requests to the Spotify API since start (each "what is playing" and "recently played" request,
  including the one repeated after a refused token; not the token refresh or cover downloads). `ok`: a whole
  reply came back, whatever its status (a 429 or 5xx counts here); `failed`: no whole reply (the connection, TLS
  or a time limit failed, or a reply's body could not be read to its end). `opened`: the request went out on a
  connection opened for it, counted even when opening that connection failed; `reused`: it went out on one kept
  open from the request before (only with the kept-open connection switched on). So `ok + failed` and
  `opened + reused` are the same total.
- `spotifyLimit` (release 10 on, `firmware/src/core/spotify_limit.h`): how the display keeps inside Spotify's
  limits, which Spotify does not publish.
  - `mode`: `normal`; `held` (Spotify answered 429 and nothing may be sent until `holdS` seconds have passed);
    `ramp` (the 30 minutes after a hold: at most one check a minute for 10 minutes, then every 30 s); `slow` (a 429
    came within 2 h after an earlier hold ended: one check a minute for 24 h after that hold); `capped` (450
    requests in the last hour or 4,000 in the last day: one check a minute until the count falls). The one-a-minute
    pace also holds for the checks made at once when the panel wakes or Wi-Fi comes back.
  - `lastReason`: `quota` (Spotify's body said `QUOTA_EXCEEDED`: the developer account's quota is spent; the wait
    is exactly its `Retry-After`, 1 h if none), `rate` (a short-term rate limit: `Retry-After` + 1 s, 30 s if none),
    or `""` before any 429. A 429 within 2 h after an earlier hold ended waits at least 1 h. No wait is longer
    than 48 h.
  - `lastRetryAfterS`: the wait Spotify asked for at the last 429, as sent. `lastAgoS`: seconds since it, `null`
    when not known (before the clock is set after a restart).
  - `hits`: 429s since start. `lastHour`, `lastDay`: requests to the Spotify API (as for `poll`) in the last hour
    and day, counted in 10-minute steps since start.
  - A hold, a slow spell and the last 429 are saved in flash and survive a restart. Before the clock is set
    after a restart, a saved hold runs for its full length from the restart.

`GET /wifi/history` (needs `X-Device-Key`) returns the last two hours, one entry per minute, oldest first:

```json
{"minutes": 120, "rssiMin": [-70, -71, null, -88], "ok": [true, true, false, null]}
```

- `minutes` is always 120, the length of the window. The arrays hold one entry per minute the display has
  been up, at most 120, so they are shorter for the first two hours after a start. The history is kept in
  RAM and starts empty at every start.
- `rssiMin`: the weakest signal sampled in that minute, in dBm; `null` means the display was not joined in
  that minute.
- `ok`: `true` when anything got through in that minute, `false` when something was tried and nothing got
  through (a minute spent off the network counts as `false`), `null` when nothing was tried (for example an
  idle display whose router does not answer probes). Only `false` minutes count as a gap.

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
