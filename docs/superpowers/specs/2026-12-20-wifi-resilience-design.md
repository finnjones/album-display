# Wi-Fi resilience: a display that copes with a weak link — design

Date: 2026-12-20. Written on `master`, not yet committed; the work itself goes on its own branch. Builds on
`2026-12-03-album-display-software-design.md` and `docs/api.md`. Follows the 2026-12-18 session "ESP32 WiFi
directional issue and antenna", which found the ESP32's printed antenna sits about a centimetre from the panel's
circuit board (an estimate from the enclosure numbers, not measured) and recommended a board with an antenna socket.

## Intent

The owner's words, 2026-12-20: "i just plugged it in and its come online howeer the cover is not changing and the
phone app cant find display however i suspect if i move it it will start working", "why can't the esp32 reach the
network when my phone can just fine", and then: "so is there anything in the software we can make the connection
more durable".

The reading put to the owner, which they did not correct: they want the display to keep working where it sits,
without moving it or re-plugging it.

The owner was shown a four-part proposal (signal readout, self-recovery, lighter Spotify checks, patient app), was
offered the choice of leaving out the riskiest piece (holding a connection open), and answered "Run with it".

## What was measured (2026-12-20, from a wired PC)

| Check | Result |
| --- | --- |
| 25 pings to the display, 5 s wait each | 1 reply, after 739 ms |
| Router and seven other LAN devices | nothing lost, 0-4 ms |
| Display's open `GET /info` | answered after 13 s (4.2 s to connect); firmware 0.2.1, build 3 |
| Nine-minute watch, 18:38-18:40 | 1 reply in 29 pings |
| Same watch, 18:41-18:46 | 33 replies in 79 pings, 100-1500 ms each |
| 40 pings at 19:02, after the owner saw covers change again | 36 replies, typically 719 ms, worst 1708 ms |
| `GET /info` at 19:02, three times | answered in 2.0-3.0 s each |
| 20 pings at 19:34 | 20 replies, typically 25 ms, worst 143 ms |

So the display was joined to Wi-Fi with an address and its software was running, but the radio hop to it delivered
about 4 % of packets, later about 40-50 %, by 19:02 about 90 %, and by 19:34 all of them at normal speed. The same firmware build answered 30 of 30 pings
at 18 ms on 2026-12-18, so this is the link, not a software regression. That build (0.2.1, release tag `r2`) already
has Wi-Fi power saving off.

The owner then reported: "the display has just started working just now" and "i didn't move the dispaly though it
just started working". Two things follow.

- **Position alone does not explain it.** The link recovered with nothing moved, so something that changes over
  time is involved: interference on the channel, something in the signal's path, the access point, the panel's
  noise or power draw (which change with the picture), or the display's own state. Which one is not known. Nothing
  available could read signal strength: the router is OPNsense with no Wi-Fi of its own, the PC has no Wi-Fi
  adapter, and the firmware reports no signal figure. The API also cannot say whether the display restarted or
  re-joined in that time.
- **The recovery was gradual and took about an hour.** When covers started changing again at 19:02, replies still
  took about 0.7 s where a good day gives 18 ms. By 19:34 they were back to 25 ms. A link that climbs back in steps
  like this looks like something in the surroundings easing off, more than a switch being thrown in the display.
  Whether the display's own traffic (a full secure handshake every second or two) makes a struggling link worse is
  inferred and not measured.

**The framework rebuild is not the cause.** Since 2026-12-03 the project rebuilds the framework libraries to shrink
the memory used by secure connections (`custom_sdkconfig`). The owner asked whether that rebuild could be behind
the fault. Compared on 2026-12-20 with the stock settings file: all 231 Wi-Fi, radio and network-stack settings are
identical. The only differences are the secure-connection memory settings and the board's flash, processor-speed
and external-memory settings. The project holds no patch to framework code, and the firmware's own Wi-Fi calls only
join the network and turn power saving off. All of this is in every release, including the build that answered 30
of 30 pings at 18 ms on 2026-12-18.

**A stock behaviour that matters here.** The framework as Arduino ships it (`CONFIG_ESP_PHY_REDUCE_TX_POWER=y`)
caps the radio's transmit power at 13 dBm, against a ceiling of 20 dBm, for the whole of any run that began with a
restart caused by a power dip (`esp_phy/src/phy_init.c`: `esp_reset_reason() == ESP_RST_BROWNOUT`). The cap stays
until the next restart. A display whose supply dipped at switch-on would therefore transmit at about a fifth of the
power for as long as it stays on. Whether that happened on 2026-12-20 is not known: the installed firmware does not
report why it last started. It would not by itself explain a link that improved with nothing touched: the link was
back to normal by 19:34, so unless the display restarted itself in between, the cap was not that evening's cause.

This is why Part 1 below keeps a short history and records restarts. The bad spell is exactly when the app cannot
reach the display, so a figure that can only be read live would have shown nothing of tonight.

## The limit of software

Software cannot add signal. At 4 % delivery nothing in this design makes the display work. What software can do is:
make a poor link (roughly a third to two thirds of packets arriving) usable, recover without help when the link is
stuck, and show the signal as a number so the display can be placed, and every other change judged, by measurement.

## How it works today, and where it is fragile

Checked in the source and in the build's settings this session.

Already at the best setting, so not part of this work:

- Transmit power is the maximum (20 dBm).
- Wi-Fi power saving is off, and the framework applies that every time the station starts.
- The saved network is joined after a scan of all channels, so the display picks the strongest access point at the
  moment it joins (build setting `CONFIG_NETWORK_PROV_WIFI_STA_ALL_CHANNEL_SCAN=y`).

Fragile:

- **Every Spotify poll opens a new secure connection** and closes it again (`https_transport.cpp`: HTTP/1.0,
  `setReuse(false)`, one TLS client per request). Polls are 1 s apart while playing and 2 s otherwise. Each one is a
  TCP handshake, a full TLS handshake with Spotify's certificates, the request and the reply, all inside 10 s.
- **A lost packet is re-sent only after 3 s** at the start of a connection (`CONFIG_LWIP_TCP_RTO_TIME=3000`), so two
  losses use most of the 10 s.
- **"Online" means joined with an address** (`prov::online()`). Nothing notices a link that is joined but dead, so
  the display never re-joins on its own account. The framework reconnects only when the access point link drops
  completely.
- **After failures the poll waits 30 s, doubling to 5 min** (`poll_policy.cpp`), and only a change in "online" or the
  panel turning on cuts that short. A link that recovers while still joined is not noticed for up to 5 min.
- **The app gives up quickly**: 3 s to connect, 5 s to read, 10 s per call; one failed read shows "Can't reach the
  display"; a lost display is searched for during 5 s.
- **Nothing measures or reports signal**, and nothing records why the Wi-Fi link dropped. Release builds have no
  `/log`, so a display in its enclosure gives no evidence at all.

## Goals

1. **Signal readout.** The display reports its signal strength, access point and channel, counts its drops, keeps
   two hours of history and says why it last started; the app shows it.
2. **Self-recovery.** A display that is joined but getting nothing through re-joins Wi-Fi by itself, and resumes
   Spotify at once when the link returns.
3. **Lighter Spotify checks.** Each poll needs fewer packets and tolerates more loss.
4. **Patient app.** The app keeps trying for about 20 s, says that it is trying, and says when weak Wi-Fi is the
   likely reason.

## Non-goals

- Anything physical: the antenna, a board with an antenna socket, the enclosure, where the display sits. The
  2026-12-18 recommendation stands and is separate work.
- Showing Wi-Fi trouble on the panel. The picture stays the picture.
- Transmit power, power saving, or which access point is chosen at join time (already at their best).
- Reducing interference from the panel (dimming or blanking during network activity, changing the panel clock). It
  is not shown to be a cause, and it touches the picture.
- Roaming between access points while joined (802.11k/v/r), or anything that depends on the access point's brand.
- Replacing the TLS client to get session resumption.
- How often Spotify is polled, the setup flow, the setup hotspot's rules, the update protocol.
- Publishing a release, and getting new firmware onto the display. Those are the owner's steps (see "Delivery").

## Anti-goals (failure even if it "works")

- Any loss of colour depth, the panel's double buffer, or the clean one-frame cover swap. The owner ruled these out
  on 2026-12-03 and will not trade them for memory.
- A restart, or a blank or flickering panel, used as "recovery".
- Re-joining so often that a merely weak link gets worse, or leaving a network that was still carrying traffic.
- An `out_of_memory` error, a failed local API request, or a failed update because a connection is being held open.
- A healthy link made slower, chattier or less reliable.
- The app waiting in silence, or blaming Wi-Fi when the display is simply switched off at the wall.
- Access point details readable without the device key. Only the signal figure goes on the open route.
- Wi-Fi passwords, tokens or the device key in any log or response (unchanged rule).

## Constraints

- **Memory is the tightest resource.** No PSRAM. Panel buffers take about 131 KB, Wi-Fi about 65 KB, a TLS session
  about 45 KB while open. With the leaner mbedTLS settings already in `platformio.ini`, free 8-bit heap during an open
  TLS session is about 35 KB with a largest block of about 30 KB.
- Existing memory rules stay: never two outbound connections at once; no large allocation while TLS is open; the
  cover is fetched, decoded and saved with no TLS session open.
- Core logic stays Arduino-free in `firmware/src/core/` and is tested natively (`pio test -e native`). Device builds
  go through `tools/wsl_build.sh`. Changing `custom_sdkconfig` in `platformio.ini` rebuilds the framework libraries
  (about 15 minutes).
- The local API changes only by adding fields. `API_VERSION` stays 1. A new app must work with firmware that lacks
  the new fields, and an old app with firmware that has them (the app already ignores unknown fields).
- `firmware/include/secrets.h`, `android/local.properties` and the key folder outside the repo are never opened,
  printed or searched. A content search over `firmware/` or `firmware/include/` reads `secrets.h` even with an
  exclusion pattern, so search firmware code only with `git grep` or inside named subfolders (`firmware/src`,
  `firmware/test`, `tools`, `android/app/src`). Put this warning into every subagent brief.
- App screens that change get Paparazzi snapshots, light and dark, like the existing ones.
- Existing tests keep passing. Nothing is pushed, merged or released without the owner.
- The display runs firmware 0.2.1 (build 3). The source is at 0.3.0 (build 4).
- The display is sealed in its enclosure (since 2026-12-18): no USB and no serial log. Release builds have no
  `/log`. Anything to be measured on it has to come through the local API.

## Approaches considered

**Overall.**

1. **Four-part software resilience (chosen).** Readout, self-recovery, lighter checks, patient app. Gains at the
   margin and makes the problem visible; does nothing for a link as bad as 4 %.
2. **Visibility only.** Readout and patient app, leaving durability to a hardware fix. Cheapest and without memory
   risk, but the display still gives up on a poor link and never recovers by itself.
3. **Hardware only.** A board with an antenna socket fixes the cause if the cause is the antenna, which is not
   proven, and leaves the display blind and brittle the next time something else weakens the link.

The owner chose 1 ("Run with it") and did not take the offer to leave out the held connection.

**Lighter checks.**

1. **Hold one connection to Spotify open between polls (chosen, behind a measurement gate).** Removes the TCP and
   TLS handshakes from almost every poll. Costs memory that must be measured.
2. **Resume TLS sessions.** Shorter handshakes without holding anything open, but the framework's TLS client cannot
   save or restore a session, so it means replacing that client. Rejected as too invasive.
3. **Poll less often when the signal is weak.** Fewer attempts, each exactly as fragile, and covers appear later.
   Rejected.

**Recovery action.**

1. **Leave and re-join Wi-Fi (chosen).** A fresh scan picks the strongest access point and clears a stale link. The
   picture is untouched.
2. **Restart the display.** Blanks the panel and loses state. Rejected.
3. **Leave it to the framework (today).** It reacts only when the access point link drops outright.

**Deciding "nothing is getting through".**

1. **Real traffic plus a small probe of the router (chosen).** Works when the panel is off and nothing is polled,
   and does not mistake a Spotify outage for a Wi-Fi fault.
2. **Spotify failures alone.** No evidence at night or when Spotify is not linked. Rejected.
3. **Signal strength alone.** A strong reading can sit on a dead link, and a weak one can work. Rejected as the
   trigger; it is reported, not acted on.

## Part 1: signal readout

### Display

- While joined, sample the signal strength (RSSI, in dBm) every 5 s. Report the median of the last five samples.
- Put it in one of four bands: `good` (-65 or better), `fair` (-66 to -75), `weak` (-76 to -85), `very_weak` (below
  -85).
- Record every loss of the access point link: a count since power-on and the reason of the most recent one, as a
  short lower-case name taken from the framework's reason code (for example `beacon_timeout`, `auth_expire`,
  `assoc_leave`; an unlisted code as `reason_<number>`).
- Count self-initiated re-joins (Part 2) separately.
- One log line for each join and each drop, with access point address, channel, signal and reason. No names of
  networks and no credentials.

`GET /state` gains one object:

```json
"wifi": {"rssi": -71, "quality": "fair", "bssid": "aa:bb:cc:dd:ee:ff", "channel": 6,
         "drops": 2, "rejoins": 1, "lastDrop": "beacon_timeout", "sinceOkS": 3, "probeOk": true}
```

`lastDrop` is `""` when there has been none. `sinceOkS` is the number of seconds since anything last got through
(see "proof of life" in Part 2). `GET /info`, the open route, gains only `"rssi": -71`. `docs/api.md` is updated.

**History.** The display keeps the last 120 minutes, one entry per minute, in RAM (a few hundred bytes, lost at a
restart): the weakest signal sampled in that minute, and whether anything got through in it. A minute spent not
joined is recorded as such. A new keyed route returns it, oldest first:

```json
GET /wifi/history
{"minutes": 120, "rssiMin": [-70, -71, null, -88], "ok": [true, true, false, null]}
```

`null` in `rssiMin` means the display was not joined in that minute. `ok` is `true` when anything got through in
that minute, `false` when something was tried and nothing got through, and `null` when nothing was tried (an idle
display whose router does not answer probes, see Part 2). Only `false` minutes count as a gap. Fewer than 120
entries are returned until the display has been up that long.

**Restarts.** `GET /state` also gains `"uptimeS"` (seconds since start) and `"lastReset"`, the reason for the most
recent start as one of `power_on`, `brownout`, `panic`, `watchdog`, `software`, `other`. `brownout` is the direct
evidence for or against a power-supply cause, and it also means the radio is on reduced transmit power until the
next restart (see "A stock behaviour that matters here"). Whether to switch that framework behaviour off is not
decided in this design; it waits for a `brownout` start to be seen.

**Memory and connection figures.** The display is sealed in its enclosure, with no USB or serial access, and
release builds have no `/log`. Everything this design needs measured on the display must therefore be readable
through the API. `GET /state` gains:

```json
"heap": {"free": 41000, "largest": 30000, "minFree": 21000},
"poll": {"ok": 5123, "failed": 17, "opened": 5140, "reused": 0}
```

`heap` is the 8-bit heap now, its largest free block now, and the lowest free figure since start. `poll` counts
Spotify polls since start that got an answer and that failed in transport, and how many connections were opened for
them and how many polls reused one (Part 3c).

In `wifi`, `sinceOkS` is `null` until something has got through for the first time, and `"probeOk"` (true or false)
says whether the router has ever answered a probe, so a reader can tell a quiet link from an unjudged one.

`tools/wifi_probe.ps1` (written on 2026-12-18, currently untracked) reads `rssi` from `/info` once per printed line
and shows it when present, and is committed as part of this work.

### App

Home, when the display reports signal:

```
Now spinning
( ● On until 22:30 )   ( Wi-Fi ▂▄▆█ Good )
```

- The indicator is a second pill beside the status pill: four bars and the band in a word (Good, Fair, Weak, Very
  weak). It is absent when the firmware does not report signal.
- A calm notice (not the error tone) appears when the band is `very_weak`, or when it is `weak` and `lastError` is
  `spotify_unreachable` or `cover_download_failed`:
  "The display's Wi-Fi signal is weak. Covers may be slow to change."
- The app remembers the last band it saw and when (kept with the saved display). When the display cannot be reached
  and that band was `weak` or `very_weak` within the last 24 hours, the error card reads
  "Can't reach the display. Its Wi-Fi signal was weak when last seen." Otherwise it stays "Can't reach the display".

Settings, under the firmware line:

```
AlbumDisplay-4254
Firmware 0.4.0
Wi-Fi signal -71 dBm (fair) · channel 6
Dropped 2 times since power-on
Last 2 hours: weakest -88 dBm · longest gap 6 min, 20 min ago
Running for 3 h 12 min · last start: power on
Memory free 41 KB, lowest 21 KB · Spotify checks 5123 ok, 17 failed, 0 reused
```

The "Dropped" line is hidden when the count is zero. The "Last 2 hours" line comes from `/wifi/history`: the lowest
figure in it, and the longest run of minutes in which nothing got through with how long ago that run ended; the gap
part is left out when there was none. The last line says "last start: power dip, Wi-Fi on reduced power until
restarted" for `brownout` and "last start: crash" for `panic` or `watchdog`, in the error tone.

## Part 2: self-recovery

**Proof of life** is any of: an outbound request got an HTTP status back; a local API request was served to its
end; the router answered a probe. Each is a two-way exchange, so each proves the radio hop works in both
directions. A fault elsewhere on the home network that leaves the display's own exchanges working (the phone cannot
reach the display while the display reaches Spotify) is not a radio fault and is outside this design.

**Router probe.** While joined, when there has been no proof of life for 30 s, send the router (the default gateway)
up to three ICMP echoes one second apart and stop at the first answer. Repeat every 30 s while quiet. A display that
is polling Spotify successfully sends no probes; an idle healthy one sends one small packet every 30 s. If the
router has never answered a probe since power-on, probe failures are not counted as evidence (some routers do not
answer pings); the trigger then rests on real traffic alone.

**Trigger.** Joined, no proof of life for 120 s, and at least two attempts failed in that time (a failed outbound
request, or an unanswered probe of a router that has answered before): leave the network and join it again. An idle
display that tried nothing never triggers.

**Limits on re-joining.**

- The wait before the next self-initiated re-join grows: 2 min, then 5 min, then 15 min, and stays at 15 min. It
  returns to 2 min after 30 min in which the trigger was never met.
- Never while an update is being received, while the setup hotspot is up, or while the setup show is running.
- Never when the station is not joined: the framework's own reconnect and the existing 5-minute hotspot rule handle
  that, unchanged.
- (Changed in firmware 0.4.1: see "The setup hotspot is held off after a re-join" under "Found during the build".)
  The hotspot rule is not special-cased. A self-initiated re-join starts the "not joined" clock like any other loss
  of the network; it normally ends within seconds. If the display cannot get back on within 5 minutes the setup
  hotspot comes up exactly as it does today after a real outage, and closes when the saved network is back. This is
  accepted because the trigger fires only after 120 s in which the link carried nothing at all.
- The panel, the picture and the brightness are not touched. Nothing restarts.

**Resuming Spotify.** When proof of life returns after at least 30 s without any, or when a re-join completes, and
the poll is waiting out a network-error back-off, poll now. A wait imposed by Spotify's `Retry-After` is never cut
short.

"Online" keeps its present meaning (joined with an address) everywhere it is used today.

The decisions (probe now, re-join now, wake the poll) are pure logic in `firmware/src/core/` with native tests; the
radio and probe calls live in `firmware/src/hw/`.

## Part 3: lighter Spotify checks

**3a. Re-send sooner.** `CONFIG_LWIP_TCP_RTO_TIME=1000` (from 3000) through `custom_sdkconfig`.

**3b. More time on a weak link.** The transport's 10 s limits (connect, TLS handshake, headers, body) become 20 s
while the signal band is `weak` or `very_weak`. The band is available from the first sample after joining (the
median of however many samples there are, up to five); with no sample yet the limits are 10 s.

**3c. Hold the connection open.** For the two polling requests to `api.spotify.com` only.

- The token refresh (to `accounts.spotify.com`, about hourly) and cover downloads keep using a connection of their
  own, opened and closed around the one request.
- The held connection is closed before a token refresh and before a cover download ("never two connections at once"
  stays true), when an update starts, when the setup show starts, when polling stops (panel off, unlinked, offline),
  after any transport error, and after 10 s without a poll.
- When Spotify has closed the connection between polls, the same poll opens a new one and carries on. That is not
  an error and does not count towards back-off.
- The `HttpTransport` interface in `core/ports.h` does not change.

3c is written and tested natively now, behind a compile-time switch that is **off** by default. It is switched on
by default only after a measurement on the real display, which cannot happen until the owner has loaded a build
with the switch on (see "Delivery"). The builder's work on 3c ends at: switch off, code and tests in place, the
`heap` and `poll` figures of Part 1 reporting. Turning it on by default is a later one-line change.

The measurement is at least one hour of playback with at least ten cover changes, read from `GET /state`: whether
polls reuse the connection (`poll.reused` rising, `poll.opened` nearly still); the `heap` figures; and whether
`GET /state`, `GET /cover.raw`, `PUT /settings` and `POST /update` all succeed while it is in use.

It passes if `heap.minFree` stays at or above 20 KB and `heap.free` at or above 30 KB whenever it is read, with no
`out_of_memory`, no failed local API request and a successful update. If it fails, the 3c code is removed, 3a and
3b stay, the numbers are written into the acceptance notes, and the panel settings are not touched to make room.

## Part 4: patient app

- Limits per call: 8 s to connect (from 3), 10 s to read (from 5), 20 s for the whole call (from 10). The firmware
  upload keeps its own limits.
- Home no longer shows the error after one failed read. It keeps the last cover and status on screen, the status
  pill reads "Reconnecting…", and it keeps trying. Only when no read has succeeded for 20 s does it show the error
  card. On first load the spinning record stays for up to 20 s. After that it keeps trying every 5 s as today and
  recovers by itself.

  ```
  ( ◌ Reconnecting… )
  [ last cover, still shown ]
  ```

- Looking a lost display up by name searches for 10 s (from 5).
- A power, brightness, settings or Spotify-link request that fails as unreachable is sent once more before the
  failure is shown. These requests keep a 10 s whole-call limit, so the two attempts together stay within about
  20 s. Reset and the firmware upload are never re-sent.
- Nothing the owner starts waits much longer than 20 s before the app says it failed. The new limits apply to every
  screen that talks to the display; the "keep the last picture and say Reconnecting…" behaviour is Home's only, and
  Settings and Schedule keep their present error handling. First-time setup, which talks to the display's hotspot,
  and the 15 s wait after linking Spotify are unchanged.
- The last band seen and its time are two more keys in the app's existing saved-display preferences; nothing is
  migrated.

## Testing and acceptance

Automated:

- Native tests for the new core logic: signal bands and smoothing, the per-minute history (including not-joined
  minutes and fewer than 120 entries), the proof-of-life and re-join rules (including
  the growing wait, the never-answered router, and every "never while" case), the poll wake rule, the JSON shapes,
  and any body-framing parser 3c needs.
- App tests: parsing with and without the new fields, the 20 s patience with a fake clock, the choice of wording,
  the single re-send of actions, and snapshots of Home with the signal pill (good, weak with notice), reconnecting,
  and both error cards.

On the display, laid out by the builder in `docs/acceptance-wifi-resilience.md` and filled in with real numbers once
the owner has loaded a build (see "Delivery"):

1. **Readout is honest.** The figure falls when the display is turned or moved away from the access point, and
   agrees roughly with the access point's own client list if that is available. After a spell in which the app
   could not reach the display, the Settings screen's "Last 2 hours" line shows that spell.
2. **Recovery.** With the display joined, the access point's network cable is pulled (the display stays joined but
   the router is unreachable). The display re-joins after about 2 minutes, then waits 5 and 15; the picture never
   changes. When the cable goes back, Spotify is polled within about 10 seconds.
3. **Poor link.** With the display where pings lose a third to two thirds of packets, compare the firmware before
   and after: successful polls per minute and the time for a new album's cover to appear.
4. **Healthy link.** One hour of playback: no new errors, poll timing no worse, zero self-initiated re-joins.
5. **A day.** 24 hours: no `out_of_memory`, heap figures as in 3c, no re-join that was not explained by a real
   outage.
6. **App.** With the display unplugged, Home shows "Reconnecting…" and then the plain error after about 20 s. With
   the display on a poor link, the app gets through where the current app does not.

All six need a build on the display. Steps 2, 3 and 6 also need the owner at the display or the access point.

## Delivery

The builder's work stops at tested code on a branch: native tests, app tests and snapshots passing, and a device
build that compiles. Version numbers and the release are the owner's, through `tools/release.sh`.

The display is sealed in its enclosure, so a build reaches it only as a signed update through the app, unless the
owner opens the enclosure for the cable. Every "on the display" check above, and the 3c measurement, therefore
waits for the owner to load a build, and is read through the app's Settings screen and `GET /state`, not a serial
log. The builder writes `docs/acceptance-wifi-resilience.md` with the checks laid out and the results left to fill
in.

An update is about 1.5 MB sent over the same Wi-Fi link, and the display abandons an upload that stalls for 15 s,
so the update should be sent while the link is good.

## Order of work

Part 1 first, because it measures everything after it. Then Parts 2, 3a, 3b, 4 and 3c (switched off) in any order.
The 3c measurement waits for a build on the display.

## Left to the builder

- Names, files and how the work is split between firmware and app tasks.
- How the router probe is sent (the framework's ping component or an equivalent that costs no more traffic).
- How 3c keeps the connection open (HTTP version, keep-alive headers, how the reply's length is found), as long as
  any parsing is pure, tested code.
- The exact look of the signal pill and notice, in the existing Vinyl lounge components (status pill, notice card).
- Small wording changes, provided the meaning of the strings above is kept.

## Calls made in this document for the owner to check

These were not discussed; each is a proposal.

- The four signal bands and their dBm edges, to be tuned once the display reports real figures.
- Signal strength alone on the open `/info` route; access point and channel only behind the device key.
- 120 s without proof of life as the trigger, the 2 / 5 / 15 minute waits, and the probe every 30 s.
- 20 s limits on a weak link, and the app's 8 s / 10 s / 20 s limits.
- When the weak-signal notice shows, and the 24-hour memory for the error wording.
- One automatic re-send of power, brightness, settings and Spotify-link requests.
- The 3c pass marks: 30 KB free and never below 20 KB.
- 3c written now but switched off, and switched on only after a measurement on a build the owner loads.
- Memory and Spotify-check counts in `/state` and as a line on the Settings screen, because the sealed display has
  no other way to be measured.
- A failed self-initiated re-join can bring up the setup hotspot after 5 minutes, as any outage does today.
  (Changed in firmware 0.4.1: see "Found during the build".)
- Power, brightness, settings and Spotify-link requests keep a 10 s limit so that two attempts fit in 20 s.
- Committing `tools/wifi_probe.ps1` with a signal column.
- The two-hour history with its new `/wifi/history` route, and the restart reason and running time in `/state` and
  on the Settings screen. These were added after the owner reported that the display recovered without being moved;
  they were not in the proposal the owner approved.

## Found during the build (for the owner to check)

Added 2026-12-20, after the whole-branch review. The text above is as approved and is not changed; these entries
say where the build differs from it or adds to it. The acceptance notes (`docs/acceptance-wifi-resilience.md`) are
written for the build as it is.

- **What a re-join costs when the router is down.** Leaving the network gives up the display's address, and getting
  one back needs the router, which also hands out addresses here. So with the router unreachable (the access
  point's cable pulled, or a router outage longer than about 2 minutes) the first re-join leaves the display on the
  Wi-Fi with no address. It then counts as not joined, so the 5- and 15-minute re-joins do not happen, and about 5
  minutes after the re-join the setup hotspot comes up. The firmware now on the display stays on the Wi-Fi with its
  address through such an outage and never raises the hotspot. When the router is back the display asks for its
  address again (at most about once a minute), so it is back within about a minute or two rather than half a
  minute. Acceptance step 2 above ("re-joins after about 2 minutes, then waits 5 and 15; the picture never
  changes") is right about the picture, which keeps its cover throughout, and wrong about the further re-joins for
  that test; the acceptance notes now predict one re-join and the hotspot, and add an optional check with a router
  firewall rule that shows the growing waits. This is reasoning from the framework's source and has not run on the
  real radio. Not changed in this build: whether to hold the hotspot off while the display is on the Wi-Fi without
  an address after a re-join it started itself. That is for the owner to decide after check 2. (Since decided: the
  entry on the hold below replaces this one's predictions from firmware 0.4.1 on.)
- **A deadline on Home's actions.** The limits in Part 4 added up to more than 20 s for an action that first had to
  find the display again: up to about 51 s for power and about 71 s for brightness. Now every request the app sends
  (except the firmware upload) can be cancelled; the "is it still at the saved address" check in the look-up has a
  5 s limit of its own (the name search keeps its 10 s), so the look-up takes at most about 16 s again; and on Home
  each power or brightness change, the look-up and the brightness change's read of the settings included, runs
  under one 20 s deadline. When it runs out the app stops sending the action and the error card shows at once; a
  request that had already reached the display can still take effect, and the next reading shows the real state.
  Known limit: Settings and Schedule have no such deadline. They keep their present error
  handling, so their worst case is about what it was before this branch plus the longer per-call limit.
- **Linking Spotify is sent once only.** Part 4 had the Spotify link re-sent once like power and settings. On a weak
  link the first request can arrive while its reply is lost; the display may then already have used the refresh
  token, and Spotify hands out a new one on each refresh, which the display stores. A re-sent older token could undo
  a link that worked and leave the display asking to be re-linked. So linking Spotify is sent once, with the normal
  20 s limit, like unlinking and reset. Power and settings keep their one re-send.
- **How a build with the kept-open connection (3c) reaches the display.** By a commit that changes the 0 in
  `#define HOLD_SPOTIFY_CONNECTION 0` in `firmware/include/config.h` to 1, released as usual. `tools/release.sh`
  refuses extra build flags, so setting the switch from the command line works only for a compile check on the PC.
- **"About 10 seconds" is "about half a minute" as built.** After a short outage (one that ends before any
  re-join), the display notices the link is back at its next router probe (every 30 s while quiet) or at its own
  next Spotify attempt (the wait after a failure starts at 30 s), so Spotify is polled again within about half a
  minute, not about 10 seconds.
- **The Wi-Fi and health lines are behind a switch.** The design put them on Settings under the firmware line. At
  the owner's request (2026-12-20, after the build) they are now in a "Developer settings" card at the bottom of
  Settings, shown only while its switch is on. It is off until switched on and is remembered on the phone;
  forgetting or resetting the display switches it off. While it is off the app does not ask for the two-hour
  history. This hides the power-dip and crash warnings on the "Running for" line too. The signal word and the
  weak-signal notice on Home are not behind the switch.
- **The setup hotspot is held off after a re-join (firmware 0.4.1; widened in 0.4.2, see the last entry).** Decided by the owner on 2026-12-20, after
  release 4; it settles the open question in the first entry above and changes Part 2's "the hotspot rule is not
  special-cased". After a re-join the display started itself, and while it is on the Wi-Fi without an address, the
  hotspot stays down for up to 24 hours counted from when it lost the network. Meanwhile it re-joins again at the
  waits of Part 2 (5, then 15 minutes after the one before), so that a Wi-Fi connection that is itself stuck is not
  left waiting. If it cannot get back on the Wi-Fi for 5 minutes, or the 24 hours run out, the hotspot is due.
  An outage without a re-join of its own (a restart while the router is down, an access point without power) follows
  the 5-minute rule as before. So in acceptance step 2 the display re-joins after about 2, 7 and 22 minutes with no
  hotspot, as Part 2 intended. The rule is in `firmware/src/core/hotspot_rule.h`. Not yet seen on the real radio.
- **Two older faults in the fallback hotspot (found 2026-12-20 by reading the source, not yet seen on the device;
  fixed in firmware 0.4.2, see the next entry).** They date from the first hotspot code, and neither affects first-time setup.
  (1) When the Wi-Fi itself is gone, opening the hotspot probably fails: the station is nearly always in the middle
  of a connection attempt, and the driver refuses the settings change the provisioning library makes first
  (`ESP_ERR_WIFI_STATE`). The display then keeps trying the saved network, and recovers when it returns.
  (2) When the hotspot does open with a saved network (on the Wi-Fi without an address), the library blanks the
  saved network in memory. The 60 s retry in `provisioning.cpp` then probably never runs and the panel probably
  shows the setup code, so the display would stay off the network until someone uses the app or restarts it. That
  would make a long router outage costly on firmware 0.4.0, and is why the hold above lasts a day.
  They must be fixed together: with only (1) fixed, every access point outage over 5 minutes would end in (2). The
  fix also has to decide what the panel shows, because the setup code is needed to join the hotspot.
- **The fallback hotspot made to work (firmware 0.4.2, app 0.3.1).** Requested by the owner on 2026-12-21 ("Fix
  them"); the rules below are the builder's calls, for the owner to check.
  (1) Before opening the hotspot the display stops its own connection attempts (framework reconnect off, then leave),
  which clears the state in which the driver refuses the library; checked in the driver's code. It tries a second
  time if an attempt slipped in, and again after 5 minutes if that fails too.
  (2) Once the hotspot is open the saved network is put back in memory and tried once a minute
  (`firmware/src/core/saved_wifi_retry.h`). A phone on the hotspot pauses that for up to 10 minutes, because an
  attempt makes the driver refuse the phone's scan and the new details. An attempt keeps its first 15 s even so: one
  that finds the network moves the hotspot's channel and can throw the phone off, and the phone coming back must not
  end it. The framework's own reconnect stays off until the hotspot closes.
  New details from the app that neither work nor fail within a minute (a network that gives no address) are dropped
  and the saved network is put back; the library would otherwise take no others until a restart. Details that worked
  are kept when that network drops again before the hotspot closes; the library reports a failure then, and they used
  to be erased, in first-time setup too. First-time setup has no such minute: details for a network that gives no
  address still need the display switched off and on there.
  (3) The codes for joining the hotspot exist only in the code on the panel: since each display makes its own, there is
  no label, and the app does not keep them. So the panel has to show it, and it replaces the cover. To keep the cover
  through ordinary outages the hotspot now opens 5 minutes after power-on without the network, but on a display that
  has been on the network since power-on only after a day off it, whatever the cause (5 minutes if no network is saved). This replaces both the old
  5-minute rule for a running display and the hold of 0.4.1; the re-joins at 5 and 15 minutes are kept. The code is
  dark when the schedule or the owner has the panel off. Right after power-on the clock is not set, so there it shows
  at any hour. The 2026-12-03 design had the panel follow the normal rules in recovery "so it never lights up at night
  just because Wi-Fi is down"; that still holds, except after a power cut that leaves the network down for over 5
  minutes.
  (4) Off the network with no hotspot, the display starts a connection attempt once a minute besides the framework's
  own, which gives up after some failures (a refused password, for one).
  (5) The setup animation stays for first-time setup only, as its design says. The app's Change Wi-Fi leads with
  scanning and says how to get the code; it used to ask for codes from a label that does not exist.
  Not seen on the device: acceptance check 8.
