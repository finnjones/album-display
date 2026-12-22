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
- The 3c measurement (check 7) needs a build with the kept-open Spotify connection switched on. The default is 0
  in `firmware/include/config.h`, and with 0 that code is not in the build at all. A build for the display gets it
  by a real release in which that 0 is changed to 1 (see check 7, step 1). `tools/release.sh` refuses extra build
  flags such as `PLATFORMIO_BUILD_FLAGS=-DHOLD_SPOTIFY_CONNECTION=1`; that form only works for a compile check on
  the PC. Every other check uses the normal build.

## Order of work

1. Before sending any update, take the old-firmware baseline for check 3 (the display is still on the current
   firmware).
2. Send the update (next section).
3. Check 0, then the rest. Check 7 comes last because it needs a second release.

## How a build reaches the display

1. Make a release with `tools/release.sh` (the `build` step, then `publish`).
2. In the app, open Settings and send the firmware from Updates.
3. The update is about 1.5 MB over the same Wi-Fi link, and the display abandons an upload that stalls for 15 s,
   so send it while the link is good. For this first update the display is still on the old firmware, which has
   no signal line on Settings: judge the link by the probe tool instead (the display column should show little
   or no loss, see "The probe tool"), or at least by the app reaching the display without "Can't reach the
   display". For later updates, send while the signal on Home reads Good or Fair, not Weak.
4. After the display restarts (about half a minute), open Settings, scroll to the bottom and switch on
   **Developer settings**. Every Settings line named in these notes is under that switch. It is off until you turn
   it on, the phone remembers it, and "Forget this display" or "Reset display" turns it off again. A new `Running for …` line starting
   from "under a minute" and `last start: restart` shows the new build is running. If it says
   "Nothing from the display yet" and stays that way while the app can reach the display, the display is still on
   the old firmware.

## Where each figure is read

| What | Where | Key needed |
|---|---|---|
| Wi-Fi signal, band and access point, drops and the last reason, own re-joins, when anything last got through, last 2 hours, running time and last start, memory and Spotify checks | The app's Settings screen with **Developer settings** switched on, one line each (a line is left out when the display has nothing to report for it) | no |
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
check 2, do not open the app or read `/state`; read them afterwards. A closed app sends nothing (it has no
background service or widget).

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

Follow "Order of work" above. Write times in the app's or the PC's clock, and the build you were running.

### 0. After the update: the display still answers to its name (new on this branch)

Building this branch fetched the display's name-announcing component (mDNS) again at a newer version (1.15.1 to
1.16.1) than the one in the firmware now on the display. Check it still works after the update.

Steps:

1. From a Windows PC on the same network: `ping AlbumDisplay-XXXX.local` (XXXX is the end of the display's name,
   as shown in the app and in `/info`). This is the firm check.
2. Best effort: see whether the app finds the display by its own name search. The one situation that exercises
   the search is when the display has a different address from the one the app saved (for example the router
   handed it a new one after a restart). A router restart may hand back the same address, in which case the
   search is never used; if so, write "not exercised". First-time setup talks to the display's own setup hotspot
   and does not use the name search, so it is not a test of this.

Record:

| | Result |
|---|---|
| Ping by name answered (yes / no) | |
| App found the display by its own search (yes / no / not exercised) | |
| Notes | |

### 1. Readout is honest

Steps:

1. With the display where it normally sits, read the signal on Settings (under Developer settings) and with `tools\wifi_probe.ps1`. Note the
   figure and band.
2. Turn the display around, or move it away from the access point, one position at a time, labelling each with
   keys 1-9 in the probe tool. Keep each position for at least 30 s (the figure is the median of the last five
   samples, one every 5 s).
3. Put it back. If your access point lists its clients with signal, note its figure for the display at one
   position.
4. Arrange a spell in which the display is off the network: unplug the access point for about 3 minutes (no more
   than 5, so the setup hotspot does not appear) and plug it back in. The display stays powered, and minutes
   spent off the network are recorded in the history as gaps. Wait for the display to rejoin, then open Settings
   and read the `Last 2 hours` line. Do not switch the display's power off for this: the history is kept in RAM
   and starts empty at every start, so a power-off spell can never show in it.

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
| `Last 2 hours` line showed the access point spell as a gap of about the right length (copy the line) | |

### 2. Recovery, and the first real run of the re-join and router probe

This is the first time the re-join code and the router probe run on real hardware. They have so far been tested
only as logic on a PC. Expect surprises, and write down everything unexpected.

The setup: the display stays joined to the access point but the router is unreachable, so nothing gets through.

Read this before you start. It describes firmware 0.4.2 or later. The router is also what hands out addresses on
your network, and a re-join gives up the display's address. So during this test the display re-joins the Wi-Fi
about 2 minutes in, and then has no address until the cable is back. It waits for one, and re-joins again after 5
minutes and then every 15, in case the Wi-Fi connection itself was the problem. The picture on the panel stays as it
is, and the setup hotspot stays closed: on a display that has been on the network since it was switched on, it opens
only after a day. Check 8 is the one for the hotspot.

Start at least 30 minutes after any earlier outage or re-join; before that the waits are the longer ones. All of
this is reasoning from the framework's source and has never run on the real radio, so write down what really
happens.

Steps:

1. Play something on Spotify so the display shows a cover and polls. Note the cover.
2. Read `GET /state` and record the starting values: `wifi.rejoins`, `wifi.drops`, `wifi.probeOk`,
   `lastReset`, `uptimeS`.
3. To see `wifi.probeOk` turn `true` in normal running: in the app switch the panel off (that stops Spotify
   polling), close the app, and send nothing else to the display for about 2 minutes. Then read `/state`. The
   router should have answered a probe, so `wifi.probeOk` reads `true`. A display that is playing, or merely idle
   with the panel on, keeps polling Spotify, so it never needs to probe and `wifi.probeOk` can read `false` on it;
   that says nothing bad. If it still reads `false` after the quiet 2 minutes with the panel off, your router may
   not answer pings; note it, and expect the re-joins below to come from real traffic alone. Then switch the panel
   on again from the app.
4. Start playback so the display is polling. Pull the network cable of the access point (the display stays
   joined, but nothing reaches the router). Note the time.
5. Do not open the app or read `/state` during the wait; both count as something getting through. Watch the
   picture, and keep the phone's Wi-Fi list open: the setup hotspot shows there as a network with the display's
   name (`AlbumDisplay-XXXX`). Leave the cable out for 8 to 10 minutes, noting the time whenever you see anything
   change, and the time the hotspot's network appears, if it does (it should not).
6. Plug the cable back in. Note the time. The display then asks the router for its address again (it asks at most
   about once a minute), and Spotify is polled at once. Change what is playing, and note how many seconds pass from
   the cable going back to the new cover; expect it within about a minute or two.
7. Read `GET /state` and record the values again.
8. Also confirm the display is on the network again afterwards: `/info` answers, and the app's Home shows the
   cover and status as before.

What should happen (reasoning from the source, not yet seen on the real radio):

- About 2 minutes into the outage the display leaves the Wi-Fi and joins it again, and once more about 5 minutes
  after that (about 7 minutes in). `wifi.rejoins` goes up by two; neither is counted as a drop, so `wifi.drops`
  stays the same.
- It joins the access point again each time but gets no address, because the router that hands addresses out cannot
  be reached.
- The setup hotspot does not come up. (On a display that has been on the network it opens only after a day.)
- The picture on the panel does not change, go dark or flicker at any point, and the display does not restart.
- When the cable goes back, the display gets its address again and Spotify is polled at once: the new cover within
  about a minute or two of the cable going back.
- Spotify polled again within about half a minute of the cable going back (the design said about 10 seconds) holds
  only for an outage that ends before the first re-join (under 2 minutes), where the display keeps its address. It
  then notices the link is back at its next router probe (every 30 s while quiet) or its own next Spotify attempt
  (the wait after a failure starts at 30 s).
- The third re-join would come about 22 minutes in. See the optional check 2b for seeing all three.

`wifi.probeOk` is `true` once the router has answered, and then stays `true` until the display restarts; it will not
turn `false` when the cable is pulled.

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
| `wifi.probeOk` read `true` after the quiet 2 minutes with the panel off (yes / no) | |
| Time cable pulled | |
| Picture changed at any time during the outage (yes / no) | |
| Number of re-joins during the outage (`wifi.rejoins` increase; expected: two) | |
| Setup hotspot's network appeared in the phone's Wi-Fi list (yes / no; time; expected: no) | |
| Time cable plugged back in | |
| Seconds from the cable going back to the new cover (expected within about a minute or two) | |
| Display reachable again afterwards: `/info` answers (yes / no) | |
| Display reachable again afterwards: app Home normal (yes / no) | |
| Anything unexpected | |

### 2b. Optional: the growing waits between re-joins (not needed to accept the build)

Start at least 30 minutes after check 2 ended, or the waits are the longer ones. Either leave the cable of check 2
out for about 25 minutes, or, if you are comfortable adding a temporary firewall rule on the router, use the steps
below. They test the other case: the display keeps getting an address, but
nothing else gets through. Both should show the same three re-joins.

Steps:

1. Read `GET /state` and note `wifi.rejoins`. Start playback so the display is polling.
2. On the router, add a rule that blocks all traffic from the display's address (`<display address>`), but leave
   address hand-out (DHCP) working. Note the time.
3. Leave it for about 25 minutes. Do not use the app or read `/state` meanwhile: a request the display serves
   counts as proof of life and would reset its clock.
4. Remove the rule, then read `GET /state` again.

Expected (reasoning from the source, not yet seen on the real radio): re-joins about 2, 7 and 22 minutes in, so
`wifi.rejoins` up by three; no setup hotspot, because the display gets its address back after each re-join; the
picture unchanged throughout.

| | Result |
|---|---|
| `wifi.rejoins` before / after | |
| Times of the re-joins, as far as noticed | |
| Setup hotspot appeared (yes / no) | |
| Picture changed (yes / no) | |

### 3. Poor link

Compare the firmware before and after the update. Do this twice, once on the display's old firmware (before you
send the update, see "Order of work") and once after.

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

An idle display with the panel off sends a small probe to the router every 30 s, and each probe starts and ends a
short-lived task. `heap.minFree` over the day is the figure that would show any cost of that.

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
   compare against the app you had before. A power, brightness or settings request that fails as unreachable is
   sent once more before the failure shows; linking Spotify is sent once only. On Home, a power or brightness
   change that has not gone through after about 20 s (the search for the display included) is given up and the
   error shows. The app then stops sending it. A request that had already reached the display can still take
   effect; Home shows the display's real state at its next reading, so a panel that changes just after the error
   is not a fault.

Record:

| Question | Result |
|---|---|
| "Reconnecting…" showed with the last cover (yes / no) | |
| Seconds until the plain error appeared | |
| Wording shown (plain / weak-signal) | |
| Home recovered by itself (yes / no) | |
| On a poor link the app got through where the old app did not (yes / no, examples) | |
| A power or brightness change on Home took longer than about 20 s before it went through or failed (yes / no) | |

### 7. The 3c measurement: keeping the Spotify connection open

Needs a build with the kept-open Spotify connection switched on (`HOLD_SPOTIFY_CONNECTION` set to 1). It is switched on
for good only if every pass mark holds. This is a second update, with rising version numbers, so do it after the
other checks.

Steps:

1. Get the switched-on build to the display as a real release. Done from release 9: `HOLD_SPOTIFY_CONNECTION` is 1
   in `firmware/include/config.h`. Send that release to the display from the app (see "How a build reaches the
   display"). `tools/release.sh` refuses extra build flags, so the environment-variable form
   (`PLATFORMIO_BUILD_FLAGS=-DHOLD_SPOTIFY_CONNECTION=1`) only works for a compile check on the PC. To switch it
   off again, change the 1 back to 0 and release again (`tools/release.sh` checks that versions rise).
2. Read `GET /state` and record `heap`, `poll`, `wifi.rejoins`.
3. Play music for at least one hour, with at least ten cover changes.
4. During that hour, now and then: read `GET /state`, open `GET /cover.raw` (a cover download), change brightness
   in the app (`PUT /settings`), and note that each works.
5. Read `GET /state` again, and again after the hour.
6. Send the next release to the display from Settings (`POST /update`) while this build is running, and note that
   it succeeds. The display accepts any correctly signed image, so that next release meets the "successful update"
   pass mark.

What it should show: `poll.reused` rising and `poll.opened` barely moving. A check that found the kept connection
already closed by Spotify, and so went out on a new one, counts as `opened`, not `reused`.

Pass marks (all of them, at every reading): `heap.minFree` at or above 20 KB (20000), `heap.free` at or above
30 KB (30000), no `out_of_memory`, no failed local request (`/state`, `/cover.raw`, `PUT /settings`,
`POST /update`), and a successful update.

If it fails, the 3c code is removed, the rest of this plan stays, the numbers go in the table below, and the panel
settings are not touched to make room.

Result (release 9, 2026-12-21): not passed. After 1 h 13 min the Settings screen showed memory free 47 KB, largest
block 24 KB, lowest 9 KB (pass mark 20 KB), with 1,073 checks reused and 17 new. Whether the kept connection or a
cover download made the 9 KB low was not separated. The same day Spotify answered 429: with no handshake per check,
checks ran at a true one a second. Release 10 switches the kept connection back off (`HOLD_SPOTIFY_CONNECTION` 0;
the code stays, compiled out): with checks now at least 15 s apart it would close (10 s idle) before every check
anyway.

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

### 8. The setup hotspot when the saved Wi-Fi cannot be reached

This has never been seen to work on the device; everything below is reasoning from the source. Do it before you
depend on it, for example before changing your router. Needs firmware 0.4.2 and app 0.3.1 or later. If something goes
wrong in part A, or in part B before you have sent a password, switching the display off and on with your normal
Wi-Fi working should bring it back; tell me if it does not. Once you have sent a password, do not unplug the display
for 2 minutes: until the new Wi-Fi has worked or failed, the display has only the new details stored. If it did lose
power then and the new details were wrong, wait 5 minutes for the code and send the right ones.

Part A, without changing anything:

1. Note that the display is working. Switch off the access point (not just the router), or carry the display out of
   its range.
2. Unplug the display and plug it back in. Note the time.
3. Watch the panel and the phone's Wi-Fi list for 8 minutes.
4. Switch the access point back on (or bring the display back). Do not join the display's hotspot. Note the time.

Expected: the panel is dark or shows nothing new at first. After about 5 minutes the dim code appears on the panel and
a network named after the display (`AlbumDisplay-...`) appears in the phone's list. Once the access point is fully up
the display is back on it within about a minute or two: the hotspot goes, and the panel shows the cover again (or
stays dark if the schedule says off).

Part B, the way you would use it after a new router or a changed password:

1. Repeat steps 1 and 2 and wait for the code. Then switch the access point back on and go on at once, before the
   display has found it; or use a different network that the display does not know yet (a guest network, say).
2. In the app: Settings, "Change Wi-Fi", "Scan the code on the display". Choose a network and enter its password.

Expected: the app finds the display again on that network. Its schedule and Spotify link are still there, and the
panel shows the cover. No setup animation plays.

Optional, before step 2's right password: send a wrong one first. Expected: the app says so within a minute, the code
stays on the panel, and the right password then works without unplugging anything.

Also optional, and the only way to see the one-minute limit: with the access point on but the router's cable out, send
the right details for your normal Wi-Fi. The display joins it but gets no address. Expected: the app says it did not
work after about a minute. Put the cable back, wait another minute and try again: the display takes the details, or is
already back on the Wi-Fi by itself.

| | Result |
|---|---|
| A: minutes from switching on to the code on the panel | |
| A: hotspot seen in the phone's list (yes / no) | |
| A: minutes from the access point being back to the cover | |
| B: scan, network list and password accepted (yes / no; where it stopped) | |
| B: after a wrong password, the right one works (yes / no / not tried) | |
| B: schedule and Spotify link kept (yes / no) | |
| Anything unexpected | |

### 9. The cover does not go back to an older album

Needs firmware 0.4.3 or later. Before it, the display could swap the cover for an older album a few seconds after a
restart, or once Spotify stopped reporting anything playing. In both cases it asks Spotify for your listening history,
which lists only music played for a while and can lag. Now that history may replace the cover only with something
played after the cover on the panel was last seen playing.

Steps:

1. Play two or three tracks of album A to the end.
2. Start album B. Once its cover is on the panel, pause after about 15 seconds.
3. Unplug the display and plug it back in. Watch it for 2 minutes after the cover is back.
4. Optional: unplug the display, play a few tracks of album C on your phone, stop, and plug the display back in.

Expected: after step 3, B stays. After step 4, C replaces B, because it was played later.

| | Result |
|---|---|
| Step 3: B stayed (yes / no; which album appeared) | |
| Step 4: C appeared (yes / no / not tried) | |

### 10. Staying inside Spotify's limits

Needs firmware 0.4.5 (release 10) or later and the app from the same release. Release 9 checked Spotify about once a
second and Spotify answered 429 on 2026-12-21. Release 10 checks every 15 s while music plays, plus once just after
each song should end, and much less when paused or quiet (see `docs/api.md`, "How often it checks"); the design is
`docs/superpowers/specs/2026-12-21-spotify-safe-polling-design.md`, the reasoning `reports/Spotify API polling rate
limits.md` in the main checkout.

Steps:

1. Just after the update, read Developer settings (the `Spotify requests …` line) and the Home screen. If release 9's
   wait from Spotify was still running, the display asks Spotify once at start, learns the wait again, and Home says
   which limit it is and when the cover updates again. Note the limit and the wait.
2. Play an album for an hour. Let at least three songs end by themselves and skip at least three.
3. Pause for 15 minutes, then play again.
4. Read the Developer settings line after the hour, and again a day later.

| | Result |
|---|---|
| Step 1: waiting for Spotify at start (no / yes: limit and wait shown) | |
| Step 2: a song that ended by itself: cover changed within about 3 s (yes / no) | |
| Step 2: a skip: cover changed within 15 s (yes / no) | |
| Step 3: after pressing play, cover back to playing within 60 s (yes / no) | |
| Step 4: requests in the last hour while playing (expected about 250 to 300) | |
| Step 4: requests in the last day (expected under 3,000 on a normal day; never over 4,000) | |
| Any new 429 (`last limit` in the line, or `hits` in `/state`) | |

### 11. Phone link

Needs the firmware and the app of the phone link release, and Spotify playing on this phone. Design:
`docs/superpowers/specs/2026-12-21-phone-link-design.md`; routes in `docs/api.md` ("Phone link"). The phone tells the
display when the album changes, so the cover changes within a couple of seconds and the display asks Spotify far less.
Read Developer settings (switch Developer on in the app) for two lines: `Phone link live, last message … s ago · N
messages, N pictures since start` and `Spotify requests N in the last hour, N in the last day`.

Steps (1 to 7 need only the phone and the display; steps marked "developer" need a development build and the device
key, and can be skipped):

1. In Settings, switch Phone link on and tap "Allow notification access"; allow the app in Android's list. The card
   should say "Working, nothing sent yet". If it offers "Battery: set to Unrestricted", set that.
2. Play an album on this phone, then start a different album. Look at the Home screen cover. Note how many seconds
   pass until the new cover shows. Developer settings should read "Phone link live" with the message and picture counts
   rising. Repeat for about 10 album changes, some by letting a song end into another album. From release 13 every new
   cover comes from the phone first, and Spotify's own replaces it about 20 s later in one clean swap. Note any cover
   that was wrong at first (the previous album's) and put right by that swap. Developer: `GET /log` then reads `the
   phone's check found the new cover …` once per album; `found another album, cover …; one re-check` means Spotify was
   still behind after 20 s, and the cover on the panel must not change until the re-check.
3. Note the `Spotify requests` figure for the last hour. Skip through five songs of the same album. The cover does
   not change and the figure does not rise by more than the usual single backup check (one every 2 minutes). The
   figure moves in 10-minute steps (the counts are kept per 10 minutes), so read it at the start and end of one
   10-minute step, or allow for a whole step's requests dropping out of the hour.
   Skipping: play a playlist of different albums and skip six songs, a few seconds apart. Each cover, the first
   included, should show within a couple of seconds, the `pictures` count should rise by about six, and the Spotify
   figure by only one or two. The last cover stays right and is swapped for Spotify's own about 20 s later.
4. The casting check (self-checking release). It shows whether the display stays right when the music moves to
   another device, here the Nest Hub, and whether it gets back to normal afterwards. You need the phone, the hub and a
   clock or stopwatch. Switch Developer on in the app, so that Developer settings shows the `Phone link live` line. Right
   after "live" it now says the display's standing (trusted, watched or overruled) and, when the phone says so,
   "playing on another device", for example `Phone link live, trusted, last message 12 s ago`. Open Developer settings before each part and read that line again after each one. For each part
   below, start the stopwatch at the moment you act and stop it when the cover on the display is right. Write the
   seconds and the standing in the results table.
   a. Play a playlist whose songs come from different albums, on the phone itself, and wait until the cover is up. Use
      such a playlist for the whole check: the songs of one album share one cover, so when a song ends nothing on the
      display would change and there would be nothing to time. The line should say trusted. Not a result, just the
      starting point.
   b. In Spotify on the phone tap the "devices" button (the speaker icon at the bottom of the playing screen) and
      choose the hub. The music now plays on the hub. Read the line: it should say "playing on another device" and
      watched. If it does not, note that: Android may not report the hub as another device (not verified before this
      check), and the next parts then take a little longer.
   c. Let two songs end by themselves on the hub, without touching anything. For each, note the seconds from the end
      of the song (the hub moves on) until the display shows the right cover. Expected: within 15 seconds, often faster.
   d. Skip a song on the phone (the next button in Spotify on the phone). Expected: the right cover within a few
      seconds; note the seconds.
   e. Skip a song on the hub itself (tap its screen, or say so to it), not on the phone. Expected: the right cover
      within about 20 seconds once the display is watching (the line said watched in part b). Up to about 2 minutes
      is normal for the very first one, if the line still said trusted before it.
   f. The silent phone, the case this release is for. With the music playing on the hub, turn the phone's Wi-Fi off
      (swipe down from the top of the screen and tap Wi-Fi). The hub plays on, but the app cannot send anything. Let
      two songs end by themselves. For each, note the seconds from the end of the song until the display shows the
      right cover. Expected: the right cover within about 15 seconds each time. Then turn the phone's Wi-Fi on again,
      wait for the next song change and read the line: it should say live again, with a standing, and the covers should
      stay right.
   g. Pause on the phone or the hub for a minute. Expected: if the pause covers an album change (you changed album just
      before), the cover is right within about 10 seconds of pausing; if the hub took a while to start, up to about 35
      seconds; otherwise nothing changes. Then press play again.
   h. Move the music back to the phone (the devices button, then "This phone"). The line should return to trusted
      after a minute or two of the cover being right, no longer "playing on another device".
5. Pause for 12 minutes, then press play. After the 10 minutes the line should read "not live"; after play it
   should read live again within a few seconds.
6. Turn the phone's Wi-Fi off, change album, turn it on again. Nothing is sent while off Wi-Fi; after it is back,
   the next album change is sent and the cover follows.
7. Switch Phone link off. The card says "Off", and the message count in Developer settings rises by one (the phone's
   "gone") and then stops rising. Developer settings should read "not live" at once: the display is back on its own
   schedule.
8. Developer: `POST /dev/hold` with `{"s":120}` and the key. Within the 120 s change album twice on the phone.
   Then skip within the second album: the cover must be right within about a minute, whatever was refused first.
   Expect the display to show the phone's pictures (Spotify cannot be asked), `lastHour` in `/state` unchanged for
   the whole hold, and the `pictures` count in the `phoneLink` line rising. After the hold ends the first Spotify
   check replaces the phone picture with Spotify's original in one clean swap. Spotify often sends the new album's
   name before its art: then the phone sends the picture a moment later, when the art arrives (within 10 minutes;
   none if you move to another album first). If an album change shows no picture at all, note whether Spotify's
   own notification showed the art. A development hold never counts as a real 429: a real one afterwards is not
   lengthened to 1 h.
9. Developer: read `heap.minFree` in `GET /state` before step 2 (and before step 8 if you do it), and again after
   the picture uploads. It should stay at or above 20 KB (the same mark as check 7).
10. Reconnecting after an app update (self-checking release). Android sometimes stops handing the app the phone's
   playing information (the "listener") after the app is updated or its process stops. The app now asks Android to
   give it back. Install the new build over the old one (that is the update), or swipe the app away from the list of
   recent apps. Do not use "Force stop" in Android's app settings: after a force stop Android keeps the app off until
   it is opened by hand, which is normal and not what this step tests. Then, without opening the app, play music and
   change song. Expected: the Developer settings line
   is live again after the next song change, without opening the app first or switching Phone link off and on. Judge
   it by the display: its cover should change at the next song, without you opening the app. Do not look at the
   Developer settings line to decide, because opening the app can itself bring the listener back. If the cover does not
   follow, open the app once and note that it was needed.

Expected: step 2 within about 2 s; step 3 no extra requests; step 4 song end within 15 s, often faster, silent phone
about 15 s, skip on the hub about 20 s (up to about 2 minutes for the very first), a pause that hides another album
about 10 s (up to about 35 s if the hub was slow to start); step 8 no Spotify request
during the hold; step 10 the cover changes at the next song.

| | Result |
|---|---|
| Step 1: card said "Working" after allowing access (yes / no) | |
| Step 2: seconds until the new cover showed | |
| Step 2: covers that were wrong at first, out of about 10 changes; put right about 20 s later (yes / no) | |
| Step 2 (developer): "found another album" lines in about 10 changes; how many the re-check fixed | |
| Step 3: `lastHour` before / after the five skips | |
| Step 4b: line after moving to the hub said "playing on another device" (yes / no); the standing shown | |
| Step 4c: first song end on the hub: seconds until the cover was right; standing shown | |
| Step 4c: second song end on the hub: seconds until the cover was right; standing shown | |
| Step 4d: skip on the phone: seconds until the cover was right; standing shown | |
| Step 4e: skip on the hub: seconds until the cover was right; standing shown | |
| Step 4f: Wi-Fi off, first song end on the hub: seconds until the cover was right; standing shown | |
| Step 4f: Wi-Fi off, second song end on the hub: seconds until the cover was right; standing shown | |
| Step 4f: Wi-Fi back on: line live again after the next song change, with a standing (yes / no); standing shown | |
| Step 4g: pause for a minute: cover right (yes / no), seconds if it changed; standing shown | |
| Step 4h: moved back to the phone: seconds until the cover was right; line back to trusted (yes / no) | |
| Step 5: "not live" after 10 min paused (yes / no); live again after play (yes / no) | |
| Step 6: after Wi-Fi came back, the next change sent (yes / no) | |
| Step 7: one "gone", then the count stopped rising when switched off (yes / no); "not live" at once (yes / no) | |
| Step 8 (developer): phone pictures shown during the hold (yes / no); `lastHour` unchanged (yes / no); Spotify's original back after the hold (yes / no); any change with no picture (art missing) | |
| Step 9 (developer): `heap.minFree` before / after | |
| Step 10: the display's cover changed at the next song, with no help (yes / no) | |

## Calls to check

Each was a proposal, not discussed. Fill in "keep / change" after you have seen real figures.

| Call | Value as built | Where to see it | Keep / change |
|---|---|---|---|
| The four signal bands and their dBm edges, to be tuned on real figures | Good -65 or better; Fair -66 to -75; Weak -76 to -85; Very weak below -85; each figure is the median of the last 5 samples, one every 5 s | Settings signal line, `wifi.quality`, probe tool `signal` column | |
| Signal alone on the open `/info` route; access point and channel only behind the key | `/info` gains `rssi` and nothing else; `wifi.bssid`, `wifi.channel` need `X-Device-Key` | `GET /info`; `GET /state` | |
| The re-join trigger, its waits and the probe | 120 s without anything getting through and at least 2 failed attempts; waits 2 min, 5 min, then 15 min (back to 2 min after 30 min calm); probe after 30 s of quiet, up to 3 echoes 1 s apart, again every 30 s | `wifi.rejoins` in check 2 | |
| 20 s limits on a weak link, and the app's 8 s / 10 s / 20 s limits | Display: transport limits 10 s, 20 s while Weak or Very weak. App: connect 8 s, read 10 s, whole call 20 s; looking the display up checks the saved address for at most 5 s, then searches by name for 10 s | Checks 3 and 6 | |
| When the weak-signal notice shows, and the 24-hour memory for the error wording | Notice: "The display's Wi-Fi signal is weak. Covers may be slow to change." when Very weak, or Weak with a recent Spotify or cover failure; the error wording remembers a weak band for 24 h | Home screen; check 6 | |
| One automatic re-send of power, brightness and settings requests | Sent once more if it fails as unreachable; linking Spotify, reset and the firmware upload are never re-sent (a re-sent Spotify link could undo one that worked, see the design's "Found during the build") | Check 6 | |
| The 3c pass marks | `heap.free` at or above 30 KB and `heap.minFree` never below 20 KB | Check 7 | |
| 3c switched on for the measurement (release 9), kept only if check 7 passes | `HOLD_SPOTIFY_CONNECTION` was 1 in release 9; back to 0 from release 10 (check 7 not passed, and checks are now at least 15 s apart) | Check 7 | |
| 20 MHz channels for the display's Wi-Fi (added after release 8) | Set at start, before the first join, and again when the setup hotspot closes. Changes nothing if your router uses 20 MHz on 2.4 GHz anyway. A development build's log (`GET /log`) prints the width in use and whether the router offers 40 MHz each time the display comes online; a release build prints it only on the USB serial line | Development log, line `prov: channel …` | |
| Memory and Spotify-check counts in `/state` and as a Settings line | `heap` and `poll` in `/state`; the "Memory free … KB, largest block … KB, lowest … KB" line | Settings; `GET /state` | |
| When Spotify's listening history may replace the cover (added after release 6) | Only with something played more than 10 seconds after the cover on the panel was last seen playing. A cover with no known time (the first restart after the update) is kept. The time is stored with the saved cover at most every 10 minutes | Check 9 | |
| When the setup hotspot opens by itself (changed after release 5) | 5 minutes after the display is switched on, if it cannot get onto the saved Wi-Fi; on a display that has been on the network since then, only after a day off it. To get it sooner, switch the display off and on | Checks 2 and 8 | |
| What the panel shows while that hotspot is open (changed after release 5) | The code to scan, dim, in place of the cover, until the display is back on a network. Dark when the schedule, or you, have it off; just after switching on the clock is not set yet, so then it shows even at night | Check 8 | |
| Trying the saved Wi-Fi while that hotspot is open | Once a minute; not while a phone is joined to the hotspot, for up to 10 minutes. New details from the app get 1 minute to work; after that the saved Wi-Fi is put back | Check 8 | |
| Power, brightness and settings requests keep a 10 s limit so two attempts fit in 20 s | 10 s whole-call limit per attempt; linking Spotify has the normal 20 s limit and one attempt. On Home, a power or brightness change also has one 20 s deadline, the search for the display included | Check 6 | |
| Committing `tools/wifi_probe.ps1` with a signal column | Column added; reads `/info` once per printed line, 2 s limit | The probe tool | |
| How often the display checks Spotify (release 10) | Playing: every 15 s start to start, plus a check 1 s after the song should end (then 3 s and 6 s more if Spotify still has the same song), and one more 5 s after a skip. Paused: 30 s for 10 min, then 60 s. Nothing playing: 30 s for 5 min, 60 s until 30 min, then 120 s; this ladder starts again when the panel wakes or Wi-Fi comes back | Check 10 | |
| What the display does after a 429 (release 10) | Nothing is sent until the wait is over, across restarts. `QUOTA_EXCEEDED`: exactly `Retry-After` (1 h if missing). Otherwise `Retry-After` + 1 s (30 s if missing). A 429 within 2 h after an earlier wait ended: at least 1 h, then one check a minute for 24 h. After every wait: one check a minute for 10 min, every 30 s for 20 min, also for checks made at once after a wake or Wi-Fi coming back. No wait longer than 48 h. Re-linking Spotify does not end a wait | Check 10; `spotifyLimit` in `/state` | |
| Request caps (release 10) | 450 in the last hour or 4,000 in the last day: one check a minute until the count falls. Counted in 10-minute steps, from start (not kept across restarts) | Check 10 | |
| The two-hour history with its new `/wifi/history` route, and the restart reason and running time in `/state` and on the Settings screen. These were added after the owner reported that the display recovered without being moved; they were not in the proposal the owner approved | `/wifi/history`: 120 one-minute entries, kept in RAM, empty at every start; `lastReset` and `uptimeS`; the Settings lines `Last 2 hours` and `Running for … last start: …` | `GET /wifi/history`; Settings; checks 1 and 5 | |
| The phone link's live window and backup checks (phone link release) | Live 10 min after the last `playing` or `paused` message; `stopped`, `gone` or 10 quiet minutes end it. While live and the phone is trusted (self-checking release): a backup check every 2 min while the phone's last message is playing and every 30 s while it is paused, plus song-end and pause checks; watched or overruled: the full schedule of release 10; not live: release 10's schedule | Check 11; `phoneLink` in `/state` | |
| When the display asks the phone for the picture, and when Spotify (release 13) | The phone for every new album, until its cover is up. Spotify once per album: 20 s after the phone's picture, or 4 s after the album came if there is no picture. Until that check has answered, an answer for another album is not shown | Check 11, steps 2, 3 and 8 | |
| The phone picture's size and the display's limits | Longer side at most 128 px, never scaled up; JPEG quality 92 stepping down by 6 to 74 until 8,192 bytes, then 64 px; else nothing (release 11: 300 px and 20,480 bytes). The display refuses over 20,480 bytes (413), a picture not asked for (409), too little free memory (503), an upload over 5 s (408) and a non-baseline JPEG (415) | Check 11, step 8 (the pictures the phone sends); `docs/api.md` | |
| Phone picture replaced by Spotify's original | By the album's check about 20 s later, in one clean swap (at a hold's end, by the first check) | Check 11, steps 2 and 8 | |
| Phone link is Spotify-only, Wi-Fi-only and off until switched on | Package `com.spotify.music`; sends only while the phone has Wi-Fi, and over the Wi-Fi even when it has no internet and Android uses mobile data for everything else; no queue (the newest message is followed up after 5, 15, 30, 60 and 120 s if it or its picture failed, and twice for a new album; anything newer replaces it); switching off sends one "gone" if anything was sent since switching on | Check 11, steps 1, 6 and 7 | |
| The re-check after the album's check (phone link release) | When the album's check finds another album than the phone's, one re-check 3 s after it went out (never during a hold, never sooner than one a minute while that applies). Its answer is shown whatever its name | Check 11, step 2 | |
| `POST /dev/hold` (development builds only) | Acts as a 429 with the given wait (1 to 3600 s) so the hold case can be tried; never counts toward the "429 within 2 h after a hold" rule; not in release builds | Check 11, step 8 | |

## Owner's run

Not yet filled in.

- Date:
- Release:
- What was seen (in your words):
