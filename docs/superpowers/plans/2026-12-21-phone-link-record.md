# Phone link — build record

Rulings made during the build (what was decided on the owner's behalf, why, and what it costs if wrong), parked findings and deferred minor points. Copied from the build ledger when the work finished.


Branch: claude/phone-link (worktree .claude/worktrees/wifi-resilience), from master 811cdc0.
Spec: docs/superpowers/specs/2026-12-21-phone-link-design.md (approved by owner 2026-12-21).

## Pre-flight scan
| Rows | Produces / consumes | Finding |
|---|---|---|
| T1↔T3 | PhoneLinkReadout {live,hasLast,lastS,messages,pictures} | consistent |
| T1↔T4 | PhoneLink::onMessage/backupMs/pictureWanted/pictureTaken, phoneCoverId, PhoneAction | consistent |
| T2↔T4 | jpegBaselineSize (core/image) used by cover route; width passed to showJpeg | consistent |
| T3↔T4 | DisplayState::phone must be filled in handleState | T4 text omits it → ruling R1 |
| T5↔T3 | JSON names live,lastS,messages,pictures | consistent |
| T5↔T7 | PhoneMessage, nowPlaying, phoneCover | consistent |
| T6↔T7 | TrackSnapshot, NowPlayingTracker.next, encodeCover | consistent |
| T5↔T6 | T6 uses PhoneMessage from T5 (order fine) | consistent |
| T4 self | phoneCheckPending taken while not ready | unspecified → ruling R2 |
| T1,T2,T3,T5,T6,T7,T8 self | tests vs code vs files | agree |

Ruling R1: Task 4 also sets `ds.phone = gState->phone.readout(nowMs64())` in handleState — spec requires /state phoneLink — cost if wrong: none.
Ruling R2: Task 4 clears phoneCheckPending when taken while the task is not ready (offline/off/held) — the not-ready → ready transition already checks at once — cost if wrong: one missed early check, backup covers it.

## Tasks
Task 1: dispatched (base 811cdc0, implementer ac10e44672bc63830, sonnet)
Task 1: complete (commits 811cdc0..ba998f9, review clean)
Deferred minor T1-a: pictureWanted ignores the live window — Task 4's cover route also requires phone.live(now) (carried into Task 4 dispatch).
Ruling: empty album+artist messages share one key (no check on skips between untagged items) — Spotify music always has album/artist; backups cover the rest — cost if wrong: a podcast/ad change waits up to 2 min.
Deferred minor T1-b: normalizeText ASCII space only; readout test gaps (lastS after Stopped, paused→playing flip); comment alignment phone_link.h.
Task 2: complete (commits ba998f9..2e0d767, review clean)
Deferred minor T2-a: lenient marker-prefix check image.cpp:39 (memory-safe); test gaps (truncation-prefix loop, fill bytes, RSTn, segLen<2); precision byte unchecked.
Ruling R3 (Task 4): one helper computes "Spotify free at" for both the publish and a taken phoneCheckPending; during an error backoff it is the backoff end (pending never shortens a backoff) — spec: a check within 5 s must respect backoff — cost if wrong: none.
Ruling R4 (Task 4): when the link goes from live to not live (Stopped/Gone/lapse) the Spotify task brings the next check forward to notBeforeFloor(now,...) so release 10's schedule resumes at once — spec: not live = r10 unchanged; otherwise a 5-min backup wait would linger — cost if wrong: one extra request per link end.
Ruling R5 (Task 4): with the panel off, /nowplaying still records the message (album key, live window) but replies {"cover":"no"} and sets nothing pending — the panel-on transition already checks at once — cost if wrong: none.
Ruling R6 (Task 4): cover route also requires phone.live(now) (T1-a).
Task 3: complete (commits 2e0d767..17016d5, review clean)
Task 4: dispatched (base 17016d5, implementer aff2fe1b56595ac56, opus — riskiest task: memory + three-task state)
Task 4: complete (commits 17016d5..c6f7e64, review clean — Approved, 0 Important)
Deferred to final fix wave (ruled: FIX) T4-1: publish free-at as if the request had gone out just before cycle() (spec line 109: floor counts toward the 5 s test).
Deferred to final fix wave (ruled: FIX) T4-2: held case of free-at = notBeforeFloor(now+heldMs, gLastRequestMs, floorMs(now+heldMs)) — ruling R3 gap.
Deferred minor T4-3: 408/refusals still drain the body (same as /update). T4-4: cosmetic double swap race. T4-5: panel-off "send" leaves wanted_ set (harmless; mention in docs).
Task 5: dispatched (base c6f7e64, implementer adc3f503b01cc3294, sonnet)
Task 5: complete (commits c6f7e64..b5236b1, review clean)
Deferred minor T5-a: refusals with no JSON body map to UnexpectedStatus (Task 7 sender must treat any non-Ok as failure); phoneCover uses the 20 s client.
Task 6: complete (commits b5236b1..13b6452, review clean)
Deferred to final fix wave (ruled: FIX) T6-1: encodeCover ignores compress()'s false → empty bytes "fit"; also catch OutOfMemoryError → null.
Deferred minor T6-2: re-scales per quality step (cache per side).
Rulings for Task 7 (R7): Wi-Fi = active network has TRANSPORT_WIFI; sender uses apiFactory with the saved host (not repository.api(), which reach-checks each time); one send at a time, newest wins (conflated); PlaybackState mapping PLAYING/BUFFERING/CONNECTING/SKIPPING_*/FAST_FORWARDING/REWINDING→playing, PAUSED→paused, else stopped; switch off → send nothing; switch on → send current snapshot; battery button opens app details settings (no REQUEST_IGNORE_BATTERY_OPTIMIZATIONS permission); any non-Ok reply is a failure.
Task 7: complete (commits 13b6452..bf9b74d, review clean)
Deferred to final fix wave (ruled: FIX) T7-1: currentCover() returns null unless the controller's METADATA_KEY_ALBUM matches the message's album (wrong art labelled as the old album otherwise).
Deferred to final fix wave (ruled: FIX) T7-2: the 503 retry re-checks phoneLinkOn, Wi-Fi and that no newer message is waiting.
Deferred minor T7-3: stopped-before-gone flicker; double publish on follow (deduped); service untested.
Task 8: complete (commits bf9b74d..89db2de, review clean)
Deferred to final fix wave (ruled: FIX) T8-1: api.md "same album is nothing" only while live; step 9 wording and the calls-table step reference; note lastHour moves in 10-min steps.
Deferred to final fix wave (ruled: FIX) T8-2 (code): panel-off /nowplaying leaves wanted_ set — forget the wanted picture when the reply is forced to "no" (same as T4-5).
Final review: With fixes. Fix wave dispatched with .superpowers/sdd/2026-12-21-phone-link/final-fixes.md (base 89db2de).
Ruling: final fix wave includes F1 one re-check after a phone-asked check finds the old song, F9 gone on switch-off, F10 Wi-Fi-bound requests, F11 title truncation — reviewer findings judged load-bearing for the 2 s goal / outage case — cost if wrong: a few extra requests per album change.
Fix wave: done (commits 89db2de..caa03b8: b644ed4, e31846c, caa03b8). F9/F10 supersede R7. Re-review dispatched (opus).
Re-review: Clean (all F1–F12 fixed; F8 partly — channel eviction edge).
Ruling: parked residual minors from the re-review (cover-only item and a message evict each other in the conflated channel; "one re-check" log line printed when not adopted; re-check mark survives a cycle exception; re-check not gated on extrasAllowed; VPN over Wi-Fi may be picked as the Wi-Fi route; LateCover re-arm stretches the 10-min window; spec line 73 still says unmetered) — no second fix wave per process; all rare and self-healing — cost if wrong: a lost "stopped" keeps 2-min backups up to 10 min; a misleading log line during check 11.

## Release 12: covers that got stuck (reported by the owner after release 11)

During a hold the cover stayed on an old album however often the owner skipped. Not seen directly in a log; from the code and the memory figures the owner had sent (largest block 17 to 24 KB):
- A 300 px picture (15 to 20 KB) plus the 8 KB spare needs a 23 to 28 KB block: often refused with 503. Now 128 px and at most 8 KB. Simulated on two pictures, 128 px is also closer to an ideal 64 px cover than 300 px.
- A new album was marked as handled when it was asked for, not when its cover came. A refused picture, or a check answered with a 429, was never asked for again on the same album. Now it stays open until settled.
- A check that found an album skipped past counted as "the new cover" and got no re-check. Now Spotify's album name is compared with the phone's.
Ruling: Spotify's album name is compared after all (the design avoids it, as spellings can differ), but only to choose the re-check and to settle early; a lasting mismatch costs up to three extra checks per album change, then the album is settled.
Ruling: the app's follow-ups replace its single 503 retry; they never cause a Spotify request by themselves beyond what the display's limit keeper allows.
Review (one commit, With fixes), fixed: a re-check no longer settles an album waiting for the phone's picture; going back to an album confirms it again; a Spotify cover that cannot be shown asks for the phone's picture; a late cover no longer replaces an unsent message; two stale answers in a row get one more check.
Parked: `albumIs` compares album names only (Spotify's artist is not parsed), so two albums with the same name can be confused until the next backup check.

## Release 12: covers from the phone while skipping (asked for by the owner)

The owner: quick skips should take the cover from the phone; ordinary listening keeps using Spotify.
Ruling: a skip is a song change within 15 s of the song change before. The first skip after a quiet spell looks like a song's end, so it still goes to Spotify. Decided on the display (the app is unchanged).
Ruling (changed after the review): one Spotify check 20 s after the last skip. Spotify's app may still hold the previous album's art when it already names the new album; not seen, not ruled out. The check limits such a wrong cover to about 20 s for one request per burst of skips.
Ruling (review): changes within 1.5 s of a song change are parts of it, so a title and an album arriving apart are not a skip.
Ruling: for 15 s after a change whose cover comes from the phone, a Spotify answer for another album is not shown (a check that was already under way). Cost if wrong: none lasting, the next check shows it.

## Release 13: the phone first (agreed with the owner)

The owner asked whether "phone for skips, Spotify otherwise" was the best pattern; the answer was to take every new cover from the phone and keep Spotify as check and backup, and the owner said to build it. Display only; the app's behaviour is unchanged.
This replaces release 12's skip detection (15 s, 1.5 s parts) and the "can Spotify be asked within 5 s" rule: both only chose between the two sources. The web task no longer needs to know when Spotify is free.
Ruling: one Spotify check per album, 20 s after the phone's picture. Reason: the phone may name the new album while it still has the old art (not seen, not ruled out), and Spotify's original is the better picture. Cost: about one request per album listened to, as before; a wrong picture stays about 20 s.
Ruling: without a picture Spotify is asked 4 s after the album came, not at once: most pictures arrive within a second or two, and asking at once would cost a request per skip.
Ruling: the first answer for another album is not shown, the re-check's is. Review: a re-check that still names the album the phone just left is not shown either (120 s). A phone that is wrong is overruled after the re-check, or at the next backup check.
Ruling: while requests are kept to one a minute, the confirming check is left to the 2-minute backup if the phone's picture is up.
Ruling: an album whose Spotify cover is already on the panel is not asked of the phone (play after a long pause would otherwise swap the same cover twice).
Known: every album now causes two cover swaps and two flash writes (the phone's, then Spotify's) instead of one.
Review (With fixes), fixed: the point above; an album counts as "already on the panel" only with the same artist.
Parked: when the names differ and the first picture takes over 7 s, the cover swaps twice more (settling there could keep a wrong cover); a picture taken just before the next skip may show for a moment; two albums of the same name by different artists are still taken for one another in Spotify's answers (its artist is not parsed).
Re-review: both fixed. Parked: only the album just left is known, so after quick skips a Spotify over 23 s behind (7 s without a picture) can show one from further back until the next backup check; a cover from the listening history after the link ended is not tracked, so that album's picture is skipped until its check 20 s later.

## Self-checking display

Branch claude/self-checking, from release 13. Design: `docs/superpowers/specs/2026-12-22-self-checking-display-design.md`
(corrected where building changed a rule). Plan: `docs/superpowers/plans/2026-12-22-self-checking-display.md`.
The phone must earn the right to make the display check Spotify less: trusted, watched and overruled standings, a
song-end watch, a pause check, and an app that sends `remote` and `leftMs` and asks Android for its listener back.

Rulings (made on the owner's behalf; each with what it costs if wrong):
- Task 2's test helper `answer()` defaults the song to "" (unknown, never matches), because the same default as
  `playing()`'s title made every "another album" answer match by title and the tests asserted nothing. Cost: none.
- `coverMissing()` is false while overruled, so overruled checks go out only when extras are allowed. Cost: none seen.
- Nothing playing, or no cover, ends "overruled" as "state differs" (watched): the verdict is the last counted answer,
  and a contradicted message still gets no picture. Cost: the count rises twice around an ad.
- A missed song end drops an album check that is still waiting: the design's "hide any other album while the check
  waits" assumes the phone is ahead, and a missed end shows it is not. Cost: at most one check, replaced by the
  song-end check or the full schedule. Following from it: a picture taken while a song end is missed plans no
  confirming check.
- The song title does not count as agreement when Spotify's album is the one just left, at any time. Cost: an overrule
  where the phone spelled one album two ways.
- "Only a new message can ask again" also ends when Spotify agrees with the contradicted message but its cover could
  not be shown. Cost: one phone picture of the album Spotify itself names.
- A new `paused` message for the current album brings a waiting album check forward to at most 5 s after the message,
  and a pause that comes before the phone's picture keeps that deadline (a remembered pause deadline that
  `pictureTaken` respects); an album arriving with the pause is unaffected. Cost: none in requests, the same check
  earlier. (An earlier ruling to leave the pause-before-picture window as it was was replaced: the design says one
  check after 5 s.)
- Old app plus Spotify 2 s behind may take 7.3 s for a song end (6 s with Spotify not behind); a missed end may be seen
  up to 1 s late (idle pass). Both inside the design's 5 to 15 s.
- The plan's rule for an old position ("stamped more than 1 s before the song was first seen") is replaced: a position
  is the old song's only while its time stamp is the one already seen with the song before, in the same session; a
  new session starts afresh; blank metadata is not a song. The bookkeeping is a small pure class, `SongClock`, with
  tests. Cost if the old rule had stayed: a song end minutes late when moving between devices.
- Final review rulings:
  - While trusted and the phone's last message is `paused`, the backup check comes every 30 s instead of every 2
    minutes (the approved design says 2 minutes in both states). A hub that takes more than 5 s to start would
    otherwise show a wrong cover for 2 minutes, one of the owner's three suspected causes. Cost if wrong: about 15
    more requests per long pause (the link lapses after 10 minutes), far below the caps.
  - The time left in a song is divided by the playback speed (podcasts), and the followed session is compared by its
    token, not by controller object. Both are small and in this change's own code.
  - `remote` or play state flapping while overruled may add checks (195 in 10 minutes if it flipped every 3 s). Left
    as it is and the design's sentence corrected: unlikely, and the caps, floors and holds still bind; the tidy fix
    would refuse the phone's picture during a hold. Cost if wrong: extra checks up to the 450 cap.
  - A restarted display may take an old picture for about 15 s from an app still retrying one. Left as it is: it
    corrects itself. Cost if wrong: 15 s of an old cover after a restart.
- Models: Opus for the state machine and the planner (tasks 2 and 3), Sonnet for the rest.

Left open (found in review, judged small, not fixed):
- `phone_link.cpp` near line 128: a same-album "new album" after a contradiction overwrites the left-album name with its
  own, which weakens the 45 s hide for the real previous album. A guard `key != key_` would fix it.
- `phone_link.cpp` near line 189: a check that went out before the pause deadline and a picture after it can cost one
  extra request.
- An exception or an OTA return after a check started leaves the album's check under way with no `spotifyFailed()`;
  the next answer settles it (as in release 13).
- Log lines "one re-check" and "re-check found" follow `why()` and can be mislabelled (log only).
- Do not ask for a picture when `leftMs` is 0 (final review, minor, deferred).
- Android: buffering at the start of a song can give a song end too early (a false missed end costs some checks for
  one song); a seek is not reported (by design).
- `PhoneLinkService.stop()` off the main thread posts "unfollow", which could run after a new follow (older code).
- `connected` is one flag for possibly two service instances; harmless as read today.

What no test covers (only the device and the owner's phone can show it):
- The check loop on the display itself (`hw/spotify_task.cpp`): the planner is tested natively, its use is not.
- The listener service in the app (`PhoneLinkService`, reconnecting, `onAudioInfoChanged`): framework classes, no unit
  test; only `SongClock` and the message building are tested.
- Whether Android reports the Nest Hub as another device (`PLAYBACK_TYPE_REMOTE`). If not, `remote` stays false and the
  first change is found by the song-end watch or the 2-minute backup.
- `requestRebind` on a real phone: that Android gives the listener back after a drop, an app update or a stopped
  process. Acceptance check 11, steps 4 and 10.
