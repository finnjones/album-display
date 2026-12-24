# Album display local HTTP API

Base URL: `http://albumdisplay.local` (or the mDNS-resolved IP), port 80. Bodies are JSON, UTF-8.

Every route except `GET /info` needs the header `X-Device-Key: <64 hex>`; otherwise the device
answers `401 {"error":"unauthorized"}`. Bad input gives `400 {"error":"<reason>"}`.

| Method + path | Request | Response |
| --- | --- | --- |
| `GET /info` | - | `200 {"name":"AlbumDisplay-3F2A","firmware":"0.2.0","build":2,"api":1,"setUp":true,"board":"esp32-s3","rssi":-71}`. `board` is `esp32` or `esp32-s3` and decides which firmware file the display can run; older firmware leaves it out and is always `esp32`. `rssi` (dBm, the smoothed Wi-Fi signal, see `wifi.rssi` below) is left out when the display has no signal figure and by older firmware |
| `GET /state` | - | `200 {"power":{"on":false,"reason":"schedule","manualOnRemainingS":0,"nextChange":"07:00"},"brightness":60,"cover":{"id":"…","title":"…"},"spotify":"linked","clockSynced":true,"lastError":""}`. `reason` is one of `schedule, manual_on, manual_off, clock_not_synced, schedule_disabled`; `nextChange` is `"HH:MM"` or `null`; `cover` is `null` when none; `spotify` is one of `not_linked, linked, needs_relink`. Newer firmware adds `wifi`, `uptimeS`, `lastReset`, `heap` and `poll` (see "Wi-Fi and health fields" below), and `clockShowing` (see "Clock when off" below) |
| `GET /wifi/history` | - | `200 {"minutes":120,"rssiMin":[-70,-71,null,-88],"ok":[true,true,false,null]}`, see "Wi-Fi and health fields" below. Older firmware answers `404` |
| `GET /cover.raw` | - | `200` `application/octet-stream`, 8192 bytes, 64x64 RGB565 little-endian, row-major from top-left; `404` when none |
| `GET /settings` | - | `200 {"brightness":60,"tz":"AEST-10AEDT,M10.1.0,M4.1.0/3","schedule":{"enabled":true,"everyday":{"off":"22:30","on":"07:00"},"weekend":null},"clock":{"enabled":false,"brightness":8,"face":"flip","hour24":false,"idle":{"enabled":false,"minutes":5}}}`. `clock` is always there from the clock release on (see "Clock when off" below) |
| `PUT /settings` | same shape, all fields required, except `clock`: left out or `null` keeps the stored clock settings; when present its first four fields are required, and `idle` left out or `null` keeps the stored one | `204`; `400` leaves settings unchanged |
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
  (`spotifyLimit` below). While the phone link is live and trusted (see "Phone link" below) these checks are only a
  backup, one every 2 minutes (every 30 s while the phone's last message is `paused`); a watched or overruled phone leaves the full schedule as it is.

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
"phoneLink": {"live": true, "lastS": 12, "messages": 34, "pictures": 1,
              "standing": "watched", "remote": true, "missedEnds": 2, "overruled": 1}
```

(`spotifyLimit` from release 10 on, `phoneLink` from the phone link release on, its last four fields from the
self-checking release on; older firmware leaves them out.)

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
  that parsed, repeats included). `pictures`: phone pictures accepted since start. `standing`: `"trusted"`,
  `"watched"`, `"overruled"`, or `"off"` when the link is not live (see "Standings" below). `remote`: while live, the
  phone's last message said it plays on another device. `missedEnds`, `overruled`: song ends the phone did not report
  and times Spotify overruled it, since start.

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
cover of a new album comes from the phone first; Spotify confirms it and is the backup (release 13; before that the
display asked Spotify first). Both routes need `X-Device-Key`. The design is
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
fields may be left out. Two more optional fields (the self-checking release; an older app sends neither, an older
display ignores both): `remote` (bool, absent = false): the phone is casting to another device; `leftMs` (integer,
absent = unknown): the time left in the song when the message was sent. Reply `200 {"cover":"send"}` when the
display wants the album picture from the phone, else `200 {"cover":"no"}`. A body that is not a JSON object, or
has another `state`, gets `400 {"error":"invalid body"}`.

- The display records every message and acts on it afterwards (the answer does not wait for Spotify).
- The link is live for 10 minutes after the last `playing` or `paused` message. `stopped`, `gone` or 10 quiet
  minutes end it; then release 10's checking schedule is back at once.
- A repeated message (state, album, artist, title and `remote` all equal to the last message's) renews nothing: not the
  10 minutes, not the song end, and once the link has ended it starts nothing. While the link is live and the cover is
  missing it still gets `{"cover":"send"}`, so the app's follow-ups keep working, unless Spotify has contradicted that
  very message: then it gets `{"cover":"no"}`, and only a new message can ask again, except that when Spotify itself
  then agrees with that message but its cover could not be shown, the message is no longer contradicted and the
  phone's picture is wanted again.
- An album change is judged against the phone's previous message only (not Spotify's text), comparing album and
  artist with case ignored and leading, trailing and repeated spaces collapsed. Once the link has ended (10 quiet
  minutes, `stopped` or `gone`), the next `playing` or `paused` message counts as a new album, even for the same one.
- A new album always gets `{"cover":"send"}`, whether or not Spotify could be asked, and so does every later message
  for it until its cover is settled: the phone's picture was taken, or Spotify's cover for that album is on the panel.
  Then the same album again, including a skip within it, is `{"cover":"no"}`. A taken picture that could not be shown
  opens the album again. An album whose Spotify cover is on the panel already when the message comes (play after a long
  pause) is settled from the start.
- Every album gets one Spotify check. It is due 20,000 ms after the phone's picture was taken (it puts Spotify's
  original up and corrects a phone that sent the previous album's art), or 4,000 ms after the album came if there is no
  picture yet. A new album replaces the check of the one before, so a burst of skips gets one. A backup check that
  finds the album first does for it. The check waits for the limit keeper's floor, never goes out during a hold or cuts
  an error backoff, and one that got no answer is made again. While the limits keep checks to one a minute (slow or
  capped) and the phone's picture is up, no extra check goes out: the next backup check does for it.
- Until that check has been answered, an answer for another album than the phone's (by name, compared as above) is not
  shown: Spotify's Web API is often behind the phone. If the check itself finds another album, the display makes one
  re-check 3,000 ms after that check's request went out (never during a hold, never sooner than the floor), and shows
  its answer, unless that is the album the phone just left: then Spotify is still behind, and it is not shown for
  45,000 ms after the change. If the phone has moved on meanwhile there is no re-check: the new album has its own.
- Messages and pictures never send a request by themselves. A new album only moves the one check (skipping through a
  playlist, during a hold or not, gets one). A pause, a new message while overruled and a missed song end can each bring
  one check (see "Standings"), which obeys the floor, the error backoff and the limit on extras like the others.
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
lower-case hex digits (FNV-1a 32 of the album, a newline and the artist, each normalised as above). The album's
Spotify check replaces it with Spotify's original. A picture the display cannot decode keeps the old cover, is only
written to the log, and makes that check due at once.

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
- The message of a new album went through: 15 s later and 45 s after that, because a `no` can mean that the panel was
  off, and a picture that was taken can still fail to show. Later songs of that album are not followed up.

### Standings

While the link is live the phone has one standing, in `phoneLink.standing`. Only a trusted phone makes the display
check Spotify less. The design is `docs/superpowers/specs/2026-12-22-self-checking-display-design.md`.

- `trusted`: Spotify's last answer agreed with the phone (the same album or song title, and the same play state), the
  phone plays on itself (`remote` false) and no song end was missed. Release 10's checks become a backup: one every
  120,000 ms while the phone's last message is `playing`, 30,000 ms while it is `paused`, counted from the last
  Spotify request, besides the one check per album (see `POST
  /nowplaying`) and the checks below. No song-end checks, re-checks or follow-ups of the usual schedule.
- `watched`: everything between: a new link, playing on another device, a missed song end, a play state that differs.
  The display keeps release 10's full schedule as if there were no phone; the phone's pictures are used as when trusted.
- `overruled`: Spotify named another album and that answer was allowed to stand. Full schedule, Spotify's covers only: a
  new message gets `{"cover":"no"}` and a check 2,000 ms later instead of a picture (a newer message moves it), until
  Spotify agrees again or cannot be asked.
- `off`: the link is not live: the usual schedule (see "How often it checks"), at once.

A new message never resets what Spotify last said, so ordinary skips while trusted stay trusted. When the panel comes
back on or the display can check again after a break, the phone earns trust afresh.

Extra checks, besides the album's:
- A song end the phone did not report (5,000 ms after it should have ended, from `leftMs` or else from an agreeing
  answer) makes the phone watched in any case. One check goes out at once only if it was trusted until then (otherwise
  the full schedule has its own); Spotify still on the old song is asked again 3 and 6 s later.
- A new `paused` message gets a check 5,000 ms later (or moves the album's waiting check to then): if Spotify says the
  music still plays, the phone is watched. A pause that arrives with a new album gets that album's own check instead.
- Song-end, pause and overruled checks go out only while the limits allow extras. The limits (`spotifyLimit`) apply
  unchanged to every request: the phone can never cause one during a hold, below the floor, or during an error backoff.

Spotify's answer wins over the phone's once the album's check has been answered. When the link ends, the usual schedule
is back at once; a long pause therefore lapses the link after 10 minutes, and pressing play makes it live again.

## Clock when off

From the clock release on, the display can show a clock while it is off (schedule or by hand). Settings, in
`GET /settings` and `PUT /settings`:

```json
"clock": {"enabled": false, "brightness": 8, "face": "flip", "hour24": false,
          "idle": {"enabled": false, "minutes": 5}}
```

- `enabled`: show the clock while the display is off. Off by default: then off is dark, as before.
- `brightness`: 1–100, the same scale as `brightness` (before the 50 % ceiling).
- `face`: one of `flip`, `record`, `tape`, `hifi`, `sunset`.
- `hour24`: `true` for 24-hour time, `false` for 12-hour.
- `idle`: the clock when nothing is playing, see below. `minutes`: 1–240. Both fields are required when it is present;
  left out or `null` it keeps the stored values. Older firmware leaves it out and ignores it.
- In `PUT /settings`, `clock` left out or `null` keeps the stored clock settings, so an older app does not wipe
  them. A bad value is `400` and nothing changes. A change shows on the next frame while the clock is showing.

The clock shows while `enabled` is on, the display is off and knows the time, and the panel is not needed for
the setup code, the setup show or an update. It fades in over 0.8 s and out over 0.4 s when the display comes on.
The display still counts as off: `power.on` stays `false`, Spotify is not checked and phone pictures are not
wanted. `GET /state` has `"clockShowing": true` while the clock is on the panel (preview included), else
`false`.

### Clock when nothing is playing

With `idle.enabled` on, the clock also shows while the display is on and nothing has played for `idle.minutes`. It does
not depend on `enabled`, and with `enabled` off the display is still dark while it is off. The design is
`docs/superpowers/specs/2026-12-24-idle-clock-design.md`.

- Paused and stopped both count as nothing playing. Music plays when Spotify's last answer said so, or when the phone
  link is live and its last message is `playing` (not while the phone is overruled).
- The time counts from the end of playing, or from the start of the display, and runs on while the display is off: in
  the morning the clock is up at once if nothing plays.
- When Spotify cannot be asked its last answer stands, so a cover whose music was playing then stays up.
- The clock shows at the display's own `brightness`, not `clock.brightness`; a preview still uses `clock.brightness`.
- Spotify is checked, and the phone's pictures are taken, as always while the display is on. When music starts the clock
  fades out and the cover comes back; for a new album announced by the phone the clock waits for its picture, 4 s at
  most. A cover that arrives while nothing plays is stored and not drawn.
- `power.on` is `true` and `clockShowing` is `true` meanwhile.

`POST /clock/preview` (no body) shows the saved clock settings for 10 s, whether the display is on or off and
whether or not `enabled` is on; each call starts the 10 s again. Afterwards the panel goes back to the cover, to
dark or to the clock itself. A new cover during a preview with the display on ends the preview at once
(except over the clock when nothing is playing: then it may wait for the preview to end).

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
