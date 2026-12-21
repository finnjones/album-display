# Album display local HTTP API

Base URL: `http://albumdisplay.local` (or the mDNS-resolved IP), port 80. Bodies are JSON, UTF-8.

Every route except `GET /info` needs the header `X-Device-Key: <64 hex>`; otherwise the device
answers `401 {"error":"unauthorized"}`. Bad input gives `400 {"error":"<reason>"}`.

| Method + path | Request | Response |
| --- | --- | --- |
| `GET /info` | - | `200 {"name":"AlbumDisplay-3F2A","firmware":"0.2.0","build":2,"api":1,"setUp":true,"rssi":-71}`. `rssi` (dBm, the smoothed Wi-Fi signal, see `wifi.rssi` below) is left out when the display has no signal figure and by older firmware |
| `GET /state` | - | `200 {"power":{"on":false,"reason":"schedule","manualOnRemainingS":0,"nextChange":"07:00"},"brightness":60,"cover":{"id":"…","title":"…"},"spotify":"linked","clockSynced":true,"lastError":""}`. `reason` is one of `schedule, manual_on, manual_off, clock_not_synced, schedule_disabled`; `nextChange` is `"HH:MM"` or `null`; `cover` is `null` when none; `spotify` is one of `not_linked, linked, needs_relink`. Newer firmware adds `wifi`, `uptimeS`, `lastReset`, `heap` and `poll` (see "Wi-Fi and health fields" below), and `clockShowing` (see "Clock when off" below) |
| `GET /wifi/history` | - | `200 {"minutes":120,"rssiMin":[-70,-71,null,-88],"ok":[true,true,false,null]}`, see "Wi-Fi and health fields" below. Older firmware answers `404` |
| `GET /cover.raw` | - | `200` `application/octet-stream`, 8192 bytes, 64x64 RGB565 little-endian, row-major from top-left; `404` when none |
| `GET /settings` | - | `200 {"brightness":60,"tz":"AEST-10AEDT,M10.1.0,M4.1.0/3","schedule":{"enabled":true,"everyday":{"off":"22:30","on":"07:00"},"weekend":null},"clock":{"enabled":false,"brightness":8,"face":"flip","hour24":false}}`. `clock` is always there from the clock release on (see "Clock when off" below) |
| `PUT /settings` | same shape, all fields required, except `clock`: left out or `null` keeps the stored clock settings; when present all four of its fields are required | `204`; `400` leaves settings unchanged |
| `POST /power` | `{"mode":"on"}` / `"off"` / `"auto"` (cancel override) | `204` |
| `POST /clock/preview` | - | `204`; `409 {"error":"busy"}` or `409 {"error":"clock_not_set"}`, see "Clock when off" below. Older firmware answers `404` |
| `POST /spotify` | `{"clientId":"…","refreshToken":"…"}` | `204` |
| `DELETE /spotify` | - | `204` |
| `POST /reset` | - | `202`, then factory reset and reboot into setup |
| `POST /update` | raw firmware file, see below | `200 {"ok":true,"build":<n>}`, then the display restarts |
| `POST /nowplaying` | `{"state":"playing","album":"…","artist":"…","title":"…"}`, see "Phone link" below | `200 {"cover":"send"}` or `200 {"cover":"no"}` |
| `POST /nowplaying/cover` | the JPEG, headers `X-Album` and `X-Artist`, see "Phone link" below | `204`; refusals in the table below |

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
  (`spotifyLimit` below). While the phone link is live (see "Phone link" below) these checks are only a backup.

## Wi-Fi and health fields

Newer firmware adds these to `GET /state` (all always present there; older firmware has none of them):

```json
"wifi": {"rssi": -71, "quality": "fair", "bssid": "aa:bb:cc:dd:ee:ff", "channel": 6,
         "drops": 2, "rejoins": 1, "lastDrop": "beacon_timeout", "sinceOkS": 3, "probeOk": true},
"uptimeS": 11520, "lastReset": "power_on",
"heap": {"free": 41000, "largest": 30000, "minFree": 21000},
"poll": {"ok": 5123, "failed": 17, "opened": 5140, "reused": 0},
"spotifyLimit": {"mode": "held", "holdS": 17866, "lastReason": "quota", "lastRetryAfterS": 17867, "lastAgoS": 1,
                 "hits": 1, "lastHour": 3, "lastDay": 980},
"phoneLink": {"live": true, "lastS": 12, "messages": 34, "pictures": 1}
```

(`spotifyLimit` from release 10 on, `phoneLink` from the phone link release on; older firmware leaves them out.)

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

- `phoneLink`: what the phone app has told the display, see "Phone link" below.
  `{"live":true,"lastS":12,"messages":34,"pictures":1}`. `live`: the link is live now. `lastS`: whole seconds since
  the last message of any state, `null` before the first one. `messages`: messages received since start (every one
  that parsed, repeats included). `pictures`: phone pictures accepted since start.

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

## Phone link

The Android app follows Spotify's media session on the phone and tells the display when the song changes, so the
display asks Spotify only when the album changes. Both routes need `X-Device-Key`. The design is
`docs/superpowers/specs/2026-12-21-phone-link-design.md`. Spotify's package only, home Wi-Fi only, and off in the app
until switched on.

The app sends only while the phone has a Wi-Fi network (Android's `TRANSPORT_WIFI`), and sends the phone link's
requests over that network even when it is not the default: on Wi-Fi without internet Android may route everything
else over mobile data, and the display is still on the Wi-Fi. A message's `title` is cut to 200 characters (album
and artist are sent whole) so a long podcast or classical title stays inside the 2,048-byte body. Switching the
phone link off sends one `gone` (with the last song's album, artist and title) if any message was sent since it was
switched on, so the display goes back to release 10's schedule at once.

### `POST /nowplaying`

Body (JSON, at most 2,048 bytes): `{"state":"playing","album":"…","artist":"…","title":"…"}`. `state` is one of
`playing`, `paused`, `stopped`, `gone` (`gone`: the phone no longer knows, not "nothing is playing"); the other
fields may be left out. Reply `200 {"cover":"send"}` when the display wants the album picture from the phone, else
`200 {"cover":"no"}`. A body that is not a JSON object, or has another `state`, gets `400 {"error":"invalid body"}`.

- The display records every message and acts on it afterwards (the answer does not wait for Spotify).
- The link is live for 10 minutes after the last `playing` or `paused` message. `stopped`, `gone` or 10 quiet
  minutes end it; then release 10's checking schedule is back at once.
- An album change is judged against the phone's previous message only (not Spotify's text), comparing album and
  artist with case ignored and leading, trailing and repeated spaces collapsed. While the link is live, the same
  album again, including a skip within it or the same metadata sent twice, is nothing once its cover is settled: no
  check, `{"cover":"no"}`. Settled means Spotify's answer was for that album and its cover is up, the checks the
  phone asked for were answered with another album's name four times (two checks, each with its re-check: the names
  simply differ), or the phone's picture was taken. Until then every message for the
  album is decided afresh by the two rules below (release 12), so a refused or lost picture, or a check that ended in
  a 429, is asked for again. A check under way gets 14,000 ms to answer first. A taken picture that could not be shown
  opens the album again. When Spotify's own cover for the album does not download or decode, the display asks for the
  phone's picture even if Spotify could be asked.
  Once the link has ended (10 quiet minutes, `stopped` or `gone`), the next `playing` or `paused` message counts as
  a new album, even for the same album.
- Skipping (release 12): a song change (album, artist or title) less than 15,000 ms after the song change before it.
  A new album then gets `{"cover":"send"}` even when Spotify could be asked, so its cover comes from the phone. The
  first change after a quieter spell is not a skip, and changes within 1,500 ms of a song change count as parts of it.
  After those 15,000 ms a cover still missing falls to the rules below. One Spotify check 20,000 ms after the last
  skip (within the limits, as always; with the same one re-check as below) puts Spotify's original up. For
  15,000 ms after such a change, a Spotify answer for another album than the phone's is not shown.
- A different album, and a Spotify check can go out within 5 s (the earliest allowed moment, counting a hold, an
  error backoff and the limit keeper's floor, is at most 5 s away): the display checks Spotify as soon as that is
  allowed, and answers `{"cover":"no"}`. The cover comes from Spotify as usual. Such a check is counted by the limit
  keeper like any other. The phone often sees the change before Spotify's Web API does: if that check's answer
  is for another album than the phone's (by name, compared as above), the display makes one re-check 3,000 ms after that check's request went out (never
  during a hold, never sooner than the limit keeper's floor allows; at most one per check the phone asked for).
  While a check is under way the display answers as if that request had already gone out, so the floor counts
  from it.
- A different album, and Spotify cannot be asked within 5 s (a hold, an error backoff, or the one-a-minute spells
  after a hold, while slow or capped): the display answers `{"cover":"send"}` and sends no Spotify request. During
  a hold the earliest moment is the hold's end, or one minute after the last request if that is later (the ramp
  after a hold allows one check a minute). A burst
  of messages during a hold (skipping through a playlist) never causes a Spotify request.
- With the panel off the message is still recorded (the album and the live window stay right) but nothing is
  fetched, and the answer is `{"cover":"no"}`; no picture is wanted either (an upload for that album gets `409`).

### `POST /nowplaying/cover`

The picture for the album last answered with `{"cover":"send"}`. Headers: `X-Device-Key`, `Content-Length` (exact;
needed), `X-Album` and `X-Artist` (the album and artist from the message, URL-encoded UTF-8). Body: a baseline JPEG
(`application/octet-stream`). The phone sends the media session's album art, longer side at most 128 px (never
scaled up; twice the panel, so the display halves it exactly), quality 92 stepping down by 6 to no lower than 74 until
it fits 8,192 bytes, then 64 px at 92 to 74 (release 11's app sent up to 300 px and 20,480 bytes, which often did not
fit in the display's largest free block);
if it still does not fit, nothing is sent. Reply `204` (no body) when taken. The display decodes it and shows it
through the same path as Spotify's covers (one clean swap, saved to flash). Its cover id is `phone:` plus 8
lower-case hex digits (FNV-1a 32 of the album, a newline and the artist, each normalised as above). The next
Spotify check that goes out replaces it with Spotify's original, even for the same album. A picture the display
cannot decode keeps the old cover and is only written to the log.

The app sends the picture only while the media session still shows the album of the message the display answered
`send` for (its art may otherwise still be the previous album's). When the art is not there yet, the app remembers
the album and sends the picture once when the session's art for that album arrives; it forgets it when it sends a
message for another album, when the phone link is switched off, or after 10 minutes.

| Status | `error` | Meaning |
| --- | --- | --- |
| `204` | - | Taken |
| `400` | `invalid body` | `Content-Length` missing, not a number or 0 |
| `401` | `unauthorized` | Wrong or missing `X-Device-Key` |
| `408` | `too slow` | The whole upload took longer than 5,000 ms |
| `409` | `not wanted` | The link is not live, or the display did not ask for this album (it is not the one last answered with `send`, the phone has moved on, its picture was already taken, or Spotify's cover came first). A second upload for the same album gets this |
| `413` | `too large` | `Content-Length` over 20,480 bytes |
| `415` | `not a baseline jpeg` | Not a baseline JPEG: the width is read from the file's own header (SOF0 only; progressive and anything else is refused), or the body is not the declared length |
| `503` | `busy` | The largest free 8-bit block is smaller than the body plus 8,192 bytes, or the buffer could not be reserved |

A refused upload is still read to its declared length before the answer goes out, and a refusal changes nothing on
the display. If the phone stops sending for 5 s or goes away, there is no answer to read.

The app follows up its newest message by sending it again (and the picture, if the answer is `send`), until something
newer replaces it or the phone link is switched off:

- The message got no answer or a refusal other than `400` or `401`, or the picture was refused or not there yet: after
  5, 15, 30, 60 and 120 s. A picture the display still wants while the song plays goes on every 120 s.
- The message of a new album went through: 15 s later and 45 s after that, because a `no` can mean "about to ask
  Spotify" and that check can fail. Later songs of that album are not followed up.

### Checking schedule while the link is live

Release 10's checks become a backup: one every 120,000 ms while the phone's last message said `playing`, every
300,000 ms while it said `paused`, counted from the last Spotify request (a check the phone asked for included).
No song-end checks, re-checks or follow-ups (only the one re-check after a check the phone asked for, see
`POST /nowplaying`). When the link ends, the usual schedule (see "How often it checks")
is back at once; a long pause therefore lapses the link after 10 minutes, and pressing play makes it live again.
Spotify's answer always wins over the phone's. The limits (`spotifyLimit`) apply unchanged: the phone can never
cause a request during a hold.

## Clock when off

From the clock release on, the display can show a clock while it is off (schedule or by hand). Settings, in
`GET /settings` and `PUT /settings`:

```json
"clock": {"enabled": false, "brightness": 8, "face": "flip", "hour24": false}
```

- `enabled`: show the clock while the display is off. Off by default: then off is dark, as before.
- `brightness`: 1–100, the same scale as `brightness` (before the 50 % ceiling).
- `face`: one of `flip`, `record`, `tape`, `hifi`, `sunset`.
- `hour24`: `true` for 24-hour time, `false` for 12-hour.
- In `PUT /settings`, `clock` left out or `null` keeps the stored clock settings, so an older app does not wipe
  them. A bad value is `400` and nothing changes. A change shows on the next frame while the clock is showing.

The clock shows while `enabled` is on, the display is off and knows the time, and the panel is not needed for
the setup code, the setup show or an update. It fades in over 0.8 s and out over 0.4 s when the display comes on.
The display still counts as off: `power.on` stays `false`, Spotify is not checked and phone pictures are not
wanted. `GET /state` has `"clockShowing": true` while the clock is on the panel (preview included), else
`false`.

`POST /clock/preview` (no body) shows the saved clock settings for 10 s, whether the display is on or off and
whether or not `enabled` is on; each call starts the 10 s again. Afterwards the panel goes back to the cover, to
dark or to the clock itself. A new cover during a preview with the display on ends the preview at once.

| Status | `error` | When |
| --- | --- | --- |
| `204` | - | The preview started |
| `409` | `busy` | The setup hotspot is up, the setup show (or its replay) is running, or an update is in progress |
| `409` | `clock_not_set` | The display does not know the time yet |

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

## Development builds only: `POST /dev/hold`

> **Development builds only.** Like `/log`, this route exists only in firmware built with `-DDEV_LOG_KEY`.
> Release builds answer `404`. It is not part of the app contract.

Acts as if Spotify had answered `429` with `Retry-After: N`, so the phone link can be tried during a hold without
waiting for a real one. Body `{"s":N}`, N a whole number from 1 to 3600. The Spotify task applies it through the
limit keeper (saved in flash, shown as a hold in `spotifyLimit`, and it ends like a real one, ramp included). It is
not a real hold: it never counts toward the "429 within 2 h after an earlier hold" rule, neither for itself nor for a
real 429 after it (no 1 h minimum, no 24 h slow spell); a real 429 is judged against the last real hold only. After a
restart a saved development hold can no longer be told apart and counts as a real one.

| Request | Response |
|---|---|
| `POST /dev/hold` `{"s":120}` | `204` (no body). Needs `X-Device-Key` like every other route (`401` otherwise). |

| Status | `error` | When |
|---|---|---|
| `400` | `s must be 1 to 3600` | `s` missing, not a whole number, or out of range. A missing or oversized body gives `invalid body` |

## Development builds only: ArduinoOTA

Development builds (`-e esp32dev`) also run ArduinoOTA for bench flashing over the network. Release
builds do not include it; they are updated only through `POST /update`.
