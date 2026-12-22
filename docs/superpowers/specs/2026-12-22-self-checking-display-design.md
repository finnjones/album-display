# Self-checking display: design

Status: approach chosen by the owner on 2026-12-22; this document awaits their approval. Builds on release 13.

> Corrected after building. Five rules changed while the code was written and reviewed; each is marked "Changed in
> building" where it stands, and the reasons are in the build record's "Self-checking display" section.

## Why

On 2026-12-22 the owner played Spotify from their phone to a Google Nest Hub. The hub moved on to "Poison" while the
display still showed "Menagerie". They asked for an architecture that "is able to survive these changes, so it's never
losing sync and it can recover from this".

What is known (Home Assistant's record of the hub):

| Song | Started | Length | Ended |
|---|---|---|---|
| Rain | 10:26:26 | 183 s | 10:29:29, exactly its length |
| Lovely Day (album Menagerie) | 10:29:29 | 257 s | 10:33:46, exactly its length |
| Poison | 10:33:46 | 261 s | the owner's photo shows it 2:12 in, display still on Menagerie |

What the code does (release 13): after any `playing` or `paused` message the link is live for 10 minutes. While it is
live the display drops its own schedule (every 15 s, plus one check at song end) for one check every 2 minutes, or
every 5 when the phone said `paused`. A phone that goes quiet is not noticed. A repeated message also renews the 10
minutes, and the app repeats a message every 2 minutes while a picture is missing, so old news can keep the link live.

Not known: what the phone sent that morning. It may have gone quiet, said `paused` when playback moved to the hub, or
kept repeating old news. The design has to be right in all three cases.

## The idea

**The phone may only make changes faster. It never decides alone that fewer checks are safe.** Two things that are
one today (`live`) become separate:

- *Is the phone talking?* (`live`, as today): its messages and pictures are used.
- *Has the phone earned trust?* (new): only then does the display check Spotify less.

## Goals

- A song that ends by itself while the phone is silent: the right cover within about 5 to 15 s.
- While the phone says it plays on another device: any change shows within about 15 to 20 s even if the phone is
  silent, and as fast as today when it is not.
- Any other loss of sync corrects itself within about 2 minutes, with nobody touching anything.
- Old news from the phone does not replace a right cover once Spotify has contradicted the phone.
- Playing on the phone itself stays as fast as release 13, with about the same number of Spotify requests.

## Non-goals

- Home Assistant or the hub as a source. The owner chose the display on its own; it can be added later.
- Players other than Spotify. Instant covers for a skip made on the hub while the phone is silent.
- Matching songs by Spotify's track id. Songs are compared by name.

## Anti-goals

- Breaking the limit keeper's rules. Holds, floors, caps, ramp and error backoff apply to every request, as today.
- Checking every 15 s all day because trust is lost for no good reason.
- A visibly slower cover on ordinary skips, a lower quality cover, or a second swap that release 13 does not make.

## Approaches considered

1. **Self-checking display (chosen).** Trust is earned from Spotify and lost on any sign that the phone is behind.
   Works for every device and needs nothing new to run. Casting costs about 240 requests an hour.
2. **The same, plus Home Assistant** passing the hub's song changes to the display. Near-instant while casting, no
   requests, but only for devices Home Assistant sees, and one more thing to keep running.
3. **Only shorten the backup** (every 30 s instead of 2 minutes). One line, but it spends requests all the time
   (120 an hour) and is still up to 30 s late. Dropped.

## How it works

### Three standings

While the link is live the phone has one standing. With no live link the display behaves as today without a phone.

| Standing | When | Whose cover comes first | Display's own checks |
|---|---|---|---|
| **Trusted** | Spotify's last answer agreed with the phone, the phone plays on itself, no song end was missed | The phone's picture, confirmed 20 s later (release 13) | Backup only: every 2 min while the phone says playing, every 30 s while it says paused (changed in building), plus the song-end watch below |
| **Watched** | Everything between: a new link, playing on another device, a missed song end, or play/pause differs | The phone's picture, as when trusted | The full schedule (`PollSchedule`), as if there were no phone |
| **Overruled** | An answer from Spotify that was allowed to stand named another album | Spotify. No picture is asked for or taken | The full schedule, and a new message from the phone triggers a check |

"The full schedule" is release 10's: every 15 s and at song end while playing, 30 to 60 s paused, slower with nothing
playing. The standing is worked out from three facts, not stored as a state of its own:

- `remote`: the phone's latest message says it plays on another device.
- `missedEnd`: a song end passed without a word from the phone. Cleared by the next *new* message.
- `verdict`: what Spotify's last counted answer said about the phone: unknown, agrees, state differs, album differs.

Overruled when the verdict is "album differs"; else trusted when the verdict is "agrees" and neither `remote` nor
`missedEnd` is set; else watched. The facts are cleared when the link ends, and when the panel comes back on or the
display can check again after a break: it checks at once then, and the phone earns trust afresh. A new message does
**not** reset the verdict, so ordinary skips while trusted stay trusted and cost what they cost today.

The paused backup becomes 2 minutes (it was 5). The link lapses after 10 quiet minutes anyway, so this is about three
more requests per long pause, and music started elsewhere during a pause is found in 2 minutes.
*Changed in building:* the paused backup is 30 s, not 2 minutes (`BACKUP_PAUSED_MS`; the playing backup stays 2
minutes, `BACKUP_PLAYING_MS`), counted from the last request as before. The 5 s pause check finds Spotify still paused
when the hub is slow to start (7 s in the review's walk), so the phone is trusted, the hub then plays another album and
the next 2-minute backup would be 118 s late. With 30 s the right cover is within 32 s of the hub's start. The cost is
at most about 20 requests in a 10-minute pause (the link lapses after 10 quiet minutes, then the usual paused rhythm,
30 s in the first 10 minutes of a pause and 60 s after that), far below the caps. Floors, holds and the backoff are unchanged.

### What counts as an answer

- **Agrees**: the same album name **or** the same song title (both compared as album names are today), and the same
  play state. The title is there for albums the phone and Spotify spell differently: without it such an album would be
  overruled and checked every 15 s until it ended. The display does not read the song title from Spotify's answer
  today; it has to. Spotify's cover settles the album in both cases.
  *Changed in building:* the title does not count when Spotify's album is the one the phone has just left, at any
  time: that really is another album (an old album with the song's title would otherwise agree), and the answer is
  judged as one.
- **State differs**: the same song or album, but one says playing and the other paused; or Spotify says nothing is
  playing, or the item has no cover (an ad).
- **Album differs**: neither the album nor the title matches, and the answer was allowed to stand.
- An error or a 429 is not an answer. A check already on its way when a new message came is judged against the new
  message, as today.

Which answers are hidden (`lateAnswer`), because Spotify is probably still behind the phone:

- As today, while the album's own check is waiting or under way: any other album. The verdict does not change.
- The album the phone has just left, for **45 s** after the change (120 s today, which would hide a real skip back).
  If the re-check is hidden for this reason the verdict becomes unknown: the phone is watched, and the 15 s checks
  settle who is right within about a minute. Today that waits for the 2-minute backup.
- While overruled: nothing. Spotify's answers are always shown.

### New and repeated messages

A message is **repeated** when state, album, artist, title and `remote` equal the last message's. Everything else is
**new**. A repeated message:

- does not renew the 10 minutes, start a link that has ended, clear `missedEnd` or move the song end;
- still gets `{"cover":"send"}` while the link is live and the cover is missing, so the app's follow-ups keep working,
  **unless Spotify has contradicted this very message**. Then it gets `no`, also during a hold or an outage. Only a
  new message can ask again.
  *Changed in building:* "only a new message can ask again" also ends when Spotify itself agrees with that message
  but its cover could not be shown. The message is then no longer contradicted, and the phone's picture is the right
  cover (the album Spotify itself names).

While overruled, the next new message counts as a new album even if its album is the same.

### The song-end watch

- A new `playing` message carries `leftMs`, the time left in the song. The end is then due at arrival + `leftMs`.
- Without `leftMs` (an older app, or Spotify gives no length) the display uses the progress and length in the next
  agreeing answer from Spotify. An answer never replaces an end that came from the phone. A new message always clears
  the previous end; `paused` leaves none.
- **5 s** after the end with no new message: `missedEnd` is set, so the phone is watched, and one check goes out at
  once, once per song end. It counts as the schedule's own song-end check, so if Spotify still names the old song
  it is asked again 3 s and then 6 s later (`PollSchedule`'s existing steps). The full schedule then follows the
  music until the phone sends a new message and Spotify agrees with it.
  *Changed in building:* a missed song end replaces the album's own check if that is still waiting: it assumed the
  phone was ahead, and a missed end shows it is not, so the song-end check does for it (at most one check is lost).
  A picture that arrives after a missed end plans no confirming check; the full schedule is already checking.
- False alarms are accepted: a song moved backwards or on repeat sends no message, so its end looks missed. That
  costs the 15 s schedule until the next song, about 16 requests, and never a wrong cover.

### Paused

A new `paused` message gets one check after **5 s**. If Spotify says it is still playing (the music moved to another
device, or Spotify is behind), the phone becomes watched and the full schedule runs until they agree. This is what stops
a slow backup from hiding a move to the hub. If a new album arrives with the `paused` message, that album's own
check (4 s or 20 s, as today) does for it. A newer message cancels a pause check that has not gone out.
*Changed in building:* a `paused` message soon after a new album arrived (the owner's move to the hub right after a
song change) is still checked 5 s after the pause, whether it came before or after the album's picture: the waiting
album check is brought forward, and a picture that comes later keeps that deadline instead of planning its own
20 s check. Only an album that arrives with the pause itself is left to its own check.

### Overruled

- A new message gets `no`, and a check **2 s** later instead of a picture. A newer message moves that check, so a burst
  of skips gets one. If Spotify still names another album there is one re-check 3 s later. Typical delay after a skip:
  3 to 6 s, until the first agreeing answer.
- The first agreeing answer ends it: trusted, or watched when `remote`.
- If Spotify cannot be asked (a hold, or an error backoff) when a new message comes, or its check fails, the verdict
  becomes unknown and the phone's picture is asked for as usual: at once, or at the app's next follow-up. Pictures
  keep working through an outage as today, but never for the message Spotify contradicted.
- A picture taken but not yet shown when the phone is overruled is dropped.

### When trust is lost, and the limits

- When trust is lost because of an answer, the full schedule is planned from that answer; no extra check.
- When `remote` turns on, the full schedule counts from the last request, so the next check is at least 15 s after it.
  A phone whose output flips back and forth cannot add checks while it is trusted; while overruled it can, within the
  caps, floors and holds (in the review's walk, 195 checks in 10 minutes if it flipped every 3 s).
- A missed song end checks at once, as above.
- The new checks (song end, pause, overruled) are extra checks like today's song-end checks: they go out only while the
  limits allow extras. In a slow spell, at a cap or in the ramp after a hold they are not sent; the full schedule at
  the limit keeper's pace (30 s to a minute) does for them. None cuts a hold, a floor or an error backoff.

### The app

- Two optional fields in `POST /nowplaying`:
  - `"remote": true` when `MediaController.getPlaybackInfo()` says `PLAYBACK_TYPE_REMOTE`, else `false`. It is part of
    the snapshot, so a move to another device sends a message. The app also listens for `onAudioInfoChanged`.
  - `"leftMs"`: length minus the current position, worked out **when the message is sent**, so a follow-up is not
    minutes out (the sender keeps when the song ends, not a fixed number). Position is the session's, moved on by its
    own time stamp and speed. Left out unless playing with a known length.
    *Changed in building:* Android reports a new song's metadata first and its position later, so the old song's
    position must not be used. The app tells a position is still the old song's by its time stamp: it is the one
    already seen with the song before, in the same session (class `SongClock`). A new session starts afresh, and
    blank metadata is not a song. The plan's rule "stamped more than 1 s before the song was first seen" gave a song
    end minutes late when the phone moved to a session already playing. It is not part of the snapshot: a change of position alone sends nothing.
- Staying connected: when Android disconnects the listener the app asks for it back (`requestRebind`). It also asks
  when the app starts and after an app update, if the phone link is on, access is granted and the listener is not
  connected.
- Nothing new for the owner to switch on, and no new permission or notification.

### Old and new together

An older app sends neither field: `remote` counts as false and the song end comes from Spotify's answers. An older
display ignores the new fields. Either can be updated first.

### What the owner can see

`GET /state`, `phoneLink` gains `"standing"` (`"trusted"`, `"watched"`, `"overruled"`, or `"off"` when not live),
`"remote"`, and counts since start: `"missedEnds"` and `"overruled"`. The Developer settings line reads, for example,
"Phone link live, watched, playing on another device · 2 missed song ends, overruled once". The serial log gets one
line per change of standing with its reason. The Home screen does not change.

## The three cases, worked through

| Case that morning | Release 13 | This design |
|---|---|---|
| Phone goes quiet at 10:29 | Menagerie until the next 2-minute check | End due 10:33:46, missed 10:33:51, right cover then, or 3 to 9 s later if Spotify is behind |
| Phone says `paused` as playback moves to the hub | Up to 5 minutes late | Checked 5 s later, found playing, 15 s checks from then on |
| Phone keeps repeating old news | Link stays live, 2-minute checks, a late picture could bring the old cover back | Repeats renew nothing; Spotify overrules it at the first difference and its pictures are refused |

Longest wait that remains: the phone goes quiet while trusted, and the owner then skips on the hub in the middle of a
song. The display finds out at that song's expected end or the next 2-minute check, whichever is first. From then on
the phone is watched, so later changes take about 15 s.

If Android turns out not to report the hub as another device, nothing breaks: `remote` stays false, that first change
is found as just described, and because a silent phone sends no new message it stays watched. What is lost is only the
head start. If Spotify itself answers "nothing playing" while the hub plays, the display has no source left; it checks
every 30 s, slowing to 2 minutes, as today.

## Spotify requests

| Listening | Now | This design |
|---|---|---|
| On the phone, trusted | about 30 an hour, plus one per album | the same, plus one per pause |
| Paused on the phone, trusted | about 50 in the first hour | about 70 in the first hour (at most 22 in the first 10 minutes, then one a minute) |
| On another device | about 30 an hour | about 240, plus about one per song |
| Six hours casting in a day | - | about 1,600 |

The limit keeper's caps stay at 450 an hour and 4,000 a day, against an estimated allowance of 25,000 or more a day.
At a cap, or in a slow spell, checks drop to one a minute and the song-end check waits for that floor.

## Testing

- Native tests for every rule above, in `core/`: each standing and each way in and out of it, repeated messages, the
  song-end watch with and without `leftMs`, the pause check, hidden answers, a hold while overruled,
  a contradicted message repeated after an error, an album spelled two ways, a burst of skips in every
  standing, and the number of requests in each. The paused backup: the value in `test_phone_link`, a replay of a slow
  hub (right cover within 32 s of its start) and a 10-minute pause with nothing else playing (at most 22 requests).
- **A replay of 2026-12-22's timeline** for each of the three cases, with a simulated Spotify, asserting when the
  right album is known. The choice of the next check has to move out of `spotify_task.cpp` into `core/` far enough to
  make this possible.
- App: tests for both fields, for "sent when only `remote` changes", for `leftMs` at sending time, for the
  reconnect decision, and for the Developer settings wording.
- On the device (a new acceptance check): play on the phone, move to the hub, let two songs end, skip from the phone,
  skip on the hub, pause, move back to the phone. Note the seconds each cover took and the standing shown. This also
  shows whether Android reports the hub as another device, which is not verified.

## What is left to the builder

Names of types and functions; how the next-check choice is split between `core/` and the task; log wording; how the
app knows its listener is connected. `docs/api.md`, the phone link record and the acceptance document are updated with
the change.

## Calls made without the owner (theirs to overrule)

5 s of patience after a song end and after a pause; a paused backup every 30 s instead of 5 minutes (2 minutes in the first design, changed in building); 45 s instead of 120 s for hiding the album just left; full 15 s
checks for as long as another device is playing, even when the phone is keeping up; Spotify first after the
phone was contradicted, until they agree; app and display updates both needed for the full effect.
