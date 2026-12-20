# Wi-Fi resilience — device acceptance

Design: `docs/superpowers/specs/2026-12-20-wifi-resilience-design.md`. Routes and fields as built: `docs/api.md`
("Wi-Fi and health fields").

Nothing here has run on the real display yet. It is sealed in its enclosure with no cable, so every check below
waits until you have sent it a build. All results are left empty for you to fill in.

## Building

- After this change the first device build must be the `release` one, which is what `tools/release.sh` does. A
  development build (`esp32dev`) made first fails while the framework libraries are rebuilt, with
  `fatal error: hw/dev_log.h: No such file or directory`. After one `release` build, development builds work
  again. The trap existed before this change; it shows now because one framework setting changed
  (`CONFIG_LWIP_TCP_RTO_TIME=1000`), which forces that rebuild once.
- Version numbers are yours, through `tools/release.sh`. Nothing in this branch changes them.
- The 3c measurement needs its own build with the extra build flag `-DHOLD_SPOTIFY_CONNECTION=1` (for example
  `PLATFORMIO_BUILD_FLAGS=-DHOLD_SPOTIFY_CONNECTION=1`, as `firmware/include/config.h` notes). The default is 0,
  and with 0 the kept-open connection code is not in the build at all. Every other check uses the normal build.

## How a build reaches the display

1. Make a release with `tools/release.sh` (the `build` step, then `publish`).
2. In the app, open Settings and send the firmware from Updates.
3. The update is about 1.5 MB over the same Wi-Fi link, and the display abandons an upload that stalls for 15 s.
   Send it while the signal line on Settings reads Good or Fair, not Weak.
4. After the display restarts (about half a minute), open Settings again. A new `Running for …` line starting
   from "under a minute" and `last start: restart` shows the new build is running. If the Settings screen has no
   Wi-Fi lines at all, the display is still on the old firmware.

## Where each figure is read

| What | Where | Key needed |
|---|---|---|
| Wi-Fi signal and band, drops, last 2 hours, running time and last start, memory and Spotify checks | The app's Settings screen, one line each (a line is left out when the display has nothing to report for it) | no |
| Everything in the Settings lines and more: `wifi.rejoins`, `wifi.probeOk`, `wifi.sinceOkS`, `wifi.lastDrop`, `heap`, `poll`, `uptimeS`, `lastReset` | `GET http://<display address>/state` | yes: header `X-Device-Key`, you supply your own |
| Signal per minute for the last 2 hours | `GET http://<display address>/wifi/history` | yes: header `X-Device-Key`, you supply your own |
| Signal only (`rssi`, in dBm) | `GET http://<display address>/info` | no |
| Signal and ping loss together, live, from a PC | `tools\wifi_probe.ps1` (see "The probe tool") | no |

The key is never written into this file. Do not paste it into a result below.

The fields that prove the new behaviour:

| Field | Meaning |
|---|---|
| `wifi.rejoins` | Times the display left the network and joined it again by itself. |
| `wifi.drops`, `wifi.lastDrop` | Losses of the access point link since power-on, and the reason of the latest. A re-join the display started itself is not a drop. |
| `wifi.probeOk` | `true` once the router has answered one of the display's probes since power-on, and it then stays `true`. Probes are sent only after 30 s with nothing getting through, so it can read `false` on a busy display that has never been quiet. |
| `wifi.sinceOkS` | Seconds since anything last got through. |
| `heap.minFree`, `heap.free` | Lowest and current free memory in bytes. |
| `poll.ok`, `poll.failed`, `poll.opened`, `poll.reused` | Spotify checks since power-on; `opened` used a new connection, `reused` a kept-open one. |
| `lastReset`, `uptimeS` | Why the display last started, and seconds since. |

Reading `GET /state` or using the app counts as "something got through". While you wait out a recovery in
check 2, do not open the app or read `/state`; read them afterwards.

## The probe tool

Run from the project folder in Windows PowerShell:

```
powershell -File tools\wifi_probe.ps1 -Target <display address> -Seconds 60
```

It pings the display and the router and prints one line every 5 s. The new last column, `signal`, is the display's
own figure read from its open `/info` page, for example `-71 dBm`, or `-` when the page does not answer or the
firmware does not report a signal. Until the update, the display is on firmware without `rssi`, so `-` is normal.
Press 1-9 to label a position (say 1 = facing the router, 2 = turned away) and q to stop; the summary then gives
the lost percentage, the typical ping time and the typical (median) signal per position.

Bands: Good -65 or better, Fair -66 to -75, Weak -76 to -85, Very weak below -85.

## The checks

Do check 0 first. Write times in the app's or the PC's clock, and the build you were running.

### 0. Before anything: the display still answers to its name (new on this branch)

Building this branch fetched the display's name-announcing component (mDNS) again at a newer version (1.15.1 to
1.16.1) than the one in the firmware now on the display. Check it still works after the update.

Steps:

1. From a Windows PC on the same network: `ping AlbumDisplay-XXXX.local` (XXXX is the end of the display's name,
   as shown in the app and in `/info`).
2. Make the app search by name. Either wait until the router has given the display a new address (restart the
   router, or the display, so the old address is not reused), or use first-time setup on a spare phone profile.
   Open the app and see whether it finds the display on its own, without you typing an address.

Record:

| | Result |
|---|---|
| Ping by name answered (yes / no) | |
| App found the display by its own search (yes / no) | |
| Notes | |

### 1. Readout is honest

Steps:

1. With the display where it normally sits, read the signal on Settings and with `tools\wifi_probe.ps1`. Note the
   figure and band.
2. Turn the display around, or move it away from the access point, one position at a time, labelling each with
   keys 1-9 in the probe tool. Keep each position for at least 30 s (the figure is the median of the last five
   samples, one every 5 s).
3. Put it back. If your access point lists its clients with signal, note its figure for the display at one
   position.
4. Arrange a spell in which the app cannot reach the display (switch the display's power off at the wall for
   a few minutes, or unplug the access point), then restore it. Open Settings and read the `Last 2 hours` line.
   Note that the history starts empty at every start, so a power-off spell shows only after later minutes build up
   and only for minutes after the restart.

Record:

| Position | Probe tool signal (dBm) | Settings signal / band | Access point's own figure, if available |
|---|---|---|---|
| Normal | | | |
| Turned / away | | | |
| Back to normal | | | |

| Question | Result |
|---|---|
| Figure fell when turned or moved away (yes / no) | |
| Agrees roughly with the access point's list (yes / no / not available) | |
| `Last 2 hours` line showed the spell (copy the line) | |

### 2. Recovery, and the first real run of the re-join and router probe

This is the first time the re-join code and the router probe run on real hardware. They have so far been tested
only as logic on a PC. Expect surprises, and write down everything unexpected.

The setup: the display stays joined to the access point but the router is unreachable, so nothing gets through.

Steps:

1. Play something on Spotify so the display shows a cover and polls. Note the cover.
2. Read `GET /state` and record the starting values: `wifi.rejoins`, `wifi.drops`, `wifi.probeOk`,
   `lastReset`, `uptimeS`.
3. To see `wifi.probeOk` turn `true` in normal running: stop playback or switch the panel off, leave the display
   alone (no app, no `/state`) for 2 minutes, then read `/state`. The router should have answered a probe, so
   `wifi.probeOk` reads `true`. If it stays `false`, your router may not answer pings; note it, and expect check 2
   below to re-join on real traffic alone.
4. Start playback again so the display is polling. Pull the network cable of the access point (the display stays
   joined, but nothing reaches the router). Note the time.
5. Do not open the app or read `/state` during the wait. Watch the picture only. Wait 10 minutes, noting the time
   whenever you see anything change.
6. Plug the cable back in. Note the time. Within about 10 seconds Spotify should be polled again; change what is
   playing, and note how long the new cover takes.
7. Read `GET /state` and record the values again.
8. Also confirm the display is on the network again afterwards: `/info` answers, and the app's Home shows the
   cover and status as before.

What should happen: the first re-join about 2 minutes after the cable is pulled, the next no sooner than 5 minutes
after that, a third no sooner than 15 minutes after the second (a 10-minute wait therefore shows one or two). The
picture never changes, goes dark or flickers during a re-join, and the display does not restart. If the display
cannot get back within 5 minutes of a re-join, the setup hotspot may appear, exactly as after any real outage; note
it if it does.

`wifi.probeOk` is `true` once the router has answered, and then stays `true` until the display restarts; it will not
turn `false` when the cable is pulled. It reads `false` only on a display that started with the router unreachable,
or one that has never been quiet for 30 s. To see `false` with the cable pulled (optional): switch the display off
and on at the wall with the access point's cable already pulled, wait 3 minutes, then read `/state` from a phone or
PC on the same access point (the local network still works). `wifi.probeOk` should read `false`; plug the cable
back in and, after a quiet 2 minutes, it should read `true`.

Record:

| | Before | After |
|---|---|---|
| `wifi.rejoins` | | |
| `wifi.drops` | | |
| `wifi.lastDrop` | | |
| `wifi.probeOk` | | |
| `wifi.sinceOkS` | | |
| `lastReset` (must not have changed to anything new) | | |
| `uptimeS` (must not have restarted) | | |

| Question | Result |
|---|---|
| `wifi.probeOk` read `true` after the quiet 2 minutes (yes / no) | |
| Time cable pulled | |
| Picture changed at any time during the outage (yes / no) | |
| Time of each re-join as far as noticed (the count in `wifi.rejoins` is the proof) | |
| Gaps between re-joins roughly 2 min, 5 min, 15 min (yes / no) | |
| Time cable plugged back in | |
| Spotify polled again within about 10 s (yes / no, seconds) | |
| Display reachable again afterwards: `/info` answers (yes / no) | |
| Display reachable again afterwards: app Home normal (yes / no) | |
| Setup hotspot appeared (yes / no) | |
| Anything unexpected | |

### 3. Poor link

Compare the firmware before and after the update. Do this twice, once on the display's old firmware (before you
send the update) and once after.

Steps:

1. Put the display where pings lose a third to two thirds of packets. Use the probe tool to find the spot; the
   display column should read "lost 33%" to "lost 67%".
2. Play music for 10 minutes. Read `GET /state` at the start and end (new firmware only) for `poll.ok` and
   `poll.failed`. On the old firmware, count successful updates of the cover by eye over the same time.
3. Change the album a few times, noting for each how long the new cover takes to appear.

Record:

| | Old firmware | New firmware |
|---|---|---|
| Ping loss at that spot (%) | | |
| Successful polls per minute (`poll.ok` change / minutes) | not available | |
| Failed polls in the 10 minutes | not available | |
| Time for a new album's cover to appear (seconds, each try) | | |
| Signal / band at that spot | not available | |

### 4. Healthy link

Steps:

1. With the display at its normal spot, read `/state` and record `wifi.rejoins`, `poll.ok`, `poll.failed`.
2. Play music for one hour.
3. Read `/state` again.

Pass marks: no new errors, polls no slower than before, `wifi.rejoins` still the same (zero new self-initiated
re-joins).

| | Start | After 1 hour |
|---|---|---|
| `wifi.rejoins` | | |
| `poll.ok` | | |
| `poll.failed` | | |
| `wifi.drops` | | |
| `heap.minFree` | | |

| Question | Result |
|---|---|
| New errors seen in the app (yes / no) | |
| Poll timing worse than before (yes / no) | |

### 5. A day

Steps:

1. Note `/state` at the start: `heap`, `poll`, `wifi`, `uptimeS`.
2. Leave the display running normally for 24 hours (panel on and off as it normally is).
3. Read `/state` and `/wifi/history`, and the Settings lines.

Pass marks: no `out_of_memory` in `lastError`, heap figures within the 3c pass marks (`heap.minFree` at or above
20 KB, `heap.free` at or above 30 KB), and every self-initiated re-join explained by a real outage (a router
restart, an access point that was off).

| | Start | After 24 hours |
|---|---|---|
| `uptimeS` | | |
| `heap.free` | | |
| `heap.minFree` | | |
| `poll.ok` / `poll.failed` | | |
| `wifi.drops` / `wifi.lastDrop` | | |
| `wifi.rejoins` | | |
| `lastReset` | | |

| Question | Result |
|---|---|
| `out_of_memory` seen (yes / no) | |
| Each re-join explained by a real outage (list them) | |
| Longest gap on the Settings `Last 2 hours` line | |

### 6. The app

Steps:

1. With the display unplugged, open the app's Home. Note when you open it.
2. Home should show the last cover and status with a "Reconnecting…" pill, keep trying every 5 s, and show the
   plain error ("Can't reach the display", or "Can't reach the display. Its Wi-Fi signal was weak when last seen."
   if the signal was weak in the last 24 hours) only after about 20 s. Time it.
3. Plug the display back in; Home should recover by itself.
4. With the display on a poor link (as in check 3), try power, brightness and Spotify actions from the app, and
   compare against the app you had before. A power, brightness, settings or Spotify-link request that fails as
   unreachable is sent once more before the failure shows.

Record:

| Question | Result |
|---|---|
| "Reconnecting…" showed with the last cover (yes / no) | |
| Seconds until the plain error appeared | |
| Wording shown (plain / weak-signal) | |
| Home recovered by itself (yes / no) | |
| On a poor link the app got through where the old app did not (yes / no, examples) | |

### 7. The 3c measurement: keeping the Spotify connection open

Needs a build made with `-DHOLD_SPOTIFY_CONNECTION=1`. It is switched on for good only if every pass mark holds.

Steps:

1. Build with the flag, make a release, send the update (see "How a build reaches the display").
2. Read `GET /state` and record `heap`, `poll`, `wifi.rejoins`.
3. Play music for at least one hour, with at least ten cover changes.
4. During that hour, now and then: read `GET /state`, open `GET /cover.raw` (a cover download), change brightness
   in the app (`PUT /settings`), and note that each works.
5. Read `GET /state` again, and again after the hour.
6. Send an update (`POST /update`) from Settings and note that it succeeds.

What it should show: `poll.reused` rising and `poll.opened` barely moving.

Pass marks (all of them, at every reading): `heap.minFree` at or above 20 KB (20000), `heap.free` at or above
30 KB (30000), no `out_of_memory`, no failed local request (`/state`, `/cover.raw`, `PUT /settings`,
`POST /update`), and a successful update.

If it fails, the 3c code is removed, the rest of this plan stays, the numbers go in the table below, and the panel
settings are not touched to make room.

| Reading (time) | `heap.free` | `heap.minFree` | `poll.opened` | `poll.reused` | `poll.ok` / `poll.failed` |
|---|---|---|---|---|---|
| Start | | | | | |
| | | | | | |
| | | | | | |
| After the hour | | | | | |

| Question | Result |
|---|---|
| Hours played / cover changes | |
| `poll.reused` rising, `poll.opened` nearly still (yes / no) | |
| `GET /state` succeeded throughout (yes / no) | |
| `GET /cover.raw` succeeded (yes / no) | |
| `PUT /settings` succeeded (yes / no) | |
| `POST /update` succeeded (yes / no) | |
| `out_of_memory` seen (yes / no) | |
| Lowest `heap.minFree` / `heap.free` read | |
| **Verdict: pass / fail** | |

## Calls to check

Each was a proposal, not discussed. Fill in "keep / change" after you have seen real figures.

| Call | Value as built | Where to see it | Keep / change |
|---|---|---|---|
| The four signal bands and their dBm edges, to be tuned on real figures | Good -65 or better; Fair -66 to -75; Weak -76 to -85; Very weak below -85; each figure is the median of the last 5 samples, one every 5 s | Settings signal line, `wifi.quality`, probe tool `signal` column | |
| Signal alone on the open `/info` route; access point and channel only behind the key | `/info` gains `rssi` and nothing else; `wifi.bssid`, `wifi.channel` need `X-Device-Key` | `GET /info`; `GET /state` | |
| The re-join trigger, its waits and the probe | 120 s without anything getting through and at least 2 failed attempts; waits 2 min, 5 min, then 15 min (back to 2 min after 30 min calm); probe after 30 s of quiet, up to 3 echoes 1 s apart, again every 30 s | `wifi.rejoins` in check 2 | |
| 20 s limits on a weak link, and the app's 8 s / 10 s / 20 s limits | Display: transport limits 10 s, 20 s while Weak or Very weak. App: connect 8 s, read 10 s, whole call 20 s | Checks 3 and 6 | |
| When the weak-signal notice shows, and the 24-hour memory for the error wording | Notice: "The display's Wi-Fi signal is weak. Covers may be slow to change." when Very weak, or Weak with a recent Spotify or cover failure; the error wording remembers a weak band for 24 h | Home screen; check 6 | |
| One automatic re-send of power, brightness, settings and Spotify-link requests | Sent once more if it fails as unreachable; reset and the firmware upload are never re-sent | Check 6 | |
| The 3c pass marks | `heap.free` at or above 30 KB and `heap.minFree` never below 20 KB | Check 7 | |
| 3c written but switched off, switched on only after a measurement on a build you load | `HOLD_SPOTIFY_CONNECTION` is 0 in `firmware/include/config.h` | Check 7 | |
| Memory and Spotify-check counts in `/state` and as a Settings line | `heap` and `poll` in `/state`; the "Memory free … KB, lowest … KB" line | Settings; `GET /state` | |
| A failed re-join can bring up the setup hotspot after 5 minutes, as any outage does today | The hotspot rule is unchanged | Check 2 | |
| Power, brightness, settings and Spotify-link requests keep a 10 s limit so two attempts fit in 20 s | 10 s whole-call limit per attempt | Check 6 | |
| Committing `tools/wifi_probe.ps1` with a signal column | Column added; reads `/info` once per printed line, 2 s limit | The probe tool | |

## Owner's run

Not yet filled in.

- Date:
- Release:
- What was seen (in your words):
