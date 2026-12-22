# Phone link — design

> From release 13 the phone's picture comes first and Spotify confirms it. Where this design says that the display checks
> Spotify first, `docs/api.md` ("Phone link") and the build record's "Release 13" section apply instead.
>
> From the self-checking release (`2026-12-22-self-checking-display-design.md`) that design replaces three parts of
> this one: the live window no longer means "check less" (the phone must earn that by Spotify agreeing with it, and
> loses it on any sign it is behind); the backup is every 2 minutes whether playing or paused, only while the phone is
> trusted (the 5-minute paused backup and "no song-end checks" are gone); and a repeated message no longer renews the
> link. Where the two disagree, the newer design and `docs/api.md` apply.

## Why

On 2026-12-21 Spotify refused the display for over 3 hours (`QUOTA_EXCEEDED`), after release 9 checked about once
a second. Release 10 cut checks to every 15 s plus one at song end (about 2,500 requests a day), but the display
still learns about every change by asking Spotify, and the owner's Spotify allowance is shared by every app on their
developer account and unpublished. The owner's phone already knows the moment the music changes, album art
included, because Spotify's own app keeps a live connection that the display cannot have (it is private to
Spotify's apps, and an always-open encrypted connection does not fit the display's memory: check 7 measured 9 KB
lowest against a 20 KB floor).

The phone link lets the Android app pass that on over the home Wi-Fi. The owner chose the fullest form: the phone
says "check now" so the display fetches Spotify's own cover at once, and while Spotify will not answer (a hold, or
Spotify unreachable) the phone sends the picture itself, so the cover never freezes.

## Goals

- A new album shows within about 2 s of the phone seeing it, skips included.
- Far fewer requests to Spotify than release 10: while the link is live, only album changes and a slow backup.
- Covers keep changing during a Spotify hold or outage, from the phone's picture.
- Nothing extra for the owner to run: no app kept open, no server, no Home Assistant.

## Non-goals

- Players other than Spotify. The display's backup only knows Spotify; other apps' media sessions are ignored.
- Working away from home. The phone talks to the display only on the same Wi-Fi.
- Sending anything to the internet from the phone. Messages go only to the display.

## Anti-goals (a failure even if it works)

- A worse picture in normal use. Spotify's original image stays the source whenever Spotify answers; the phone's
  picture is only for when it does not.
- More requests to Spotify than release 10, in any case.
- A cover stuck because the phone went quiet. With no phone messages the display behaves exactly like release 10.
- A noticeable battery cost or a permanent notification on the phone.

## Constraints

- Display: ESP32-WROOM-32, no PSRAM, 64x64 panel. The owner will not trade the clean one-frame cover swap or full
  colour depth for memory. Covers today: JPEG up to 32 KB (`MAX_JPEG_BYTES`), decoded with `jpeg::decode` at
  `jpegScaleFor(width)`, `resampleTo64`, shown with `showCover`, saved with `packCover`/`cover_store::save`.
- Release 10's limit keeper stays in charge of Spotify: holds, ramp, slow spell and caps apply to every request,
  including ones the phone triggers. The phone can never cause a request during a hold.
- Every new display route needs `X-Device-Key`, like `/settings` and `/power`.
- Android: reading another app's media session needs a `NotificationListenerService` and the owner's one-time grant
  of notification access. Some phone makers' battery savers stop such listeners; the app must say so and offer the
  battery setting.
- Unverified, and handled either way: (1) whether Spotify's media session is present when the phone only
  remote-controls another device (if it is not, the link is simply not live for that listening and release 10's
  schedule covers it); (2) the size and quality of the art in the media session.

## Approaches

1. **Phone says "check now".** The phone reports each track change and play/pause; the display asks Spotify once
   when the album differs. Same picture and pipeline as today, about 500 requests a day. Covers freeze during a
   hold.
2. **Phone sends the picture.** The display shows the phone's art without Spotify. Works during holds, but the
   phone's art is likely a smaller, more compressed copy, needs matching against Spotify's album ids, and puts a
   second picture path in the everyday case.
3. **Both (chosen by the owner).** Approach 1 normally; the picture from the phone only while the display cannot
   ask Spotify. Most complete; most work.

## How it works

### Phone side (Android app)

- A `NotificationListenerService` (`PhoneLinkService`) registers an `OnActiveSessionsChangedListener` and follows the
  session of package `com.spotify.music` only, with a `MediaController.Callback` for metadata and playback state.
- A **message** is sent when any of these changes: album, artist, track title, or play state (playing / paused /
  stopped). Changes within 500 ms are merged into one message. When Spotify's session disappears the phone sends
  `state: "gone"` (it means "the phone no longer knows", not "nothing is playing").
- Sent only while the phone is on Wi-Fi (an unmetered network), to the saved display address with the saved device
  key (`DeviceStore`). On failure: one mDNS search (`DisplayFinder`) at most every 10 minutes, then the saved
  address is updated; otherwise the message is dropped (the next change sends a fresh one). No queue.
- Settings gets a **Phone link** card: an on/off switch (off by default), a one-paragraph explanation, a button to
  Android's notification-access screen, and a button to the battery setting ("Unrestricted") when the app is
  battery-optimised. Status line: "Working, last sent 12 s ago", "Needs notification access", or "Off".
- The picture, when the display asks for it (below): the media session's album art bitmap
  (`METADATA_KEY_ALBUM_ART`, else `METADATA_KEY_ART`), scaled down (never up) so the longer side is at most 300 px,
  encoded as baseline JPEG at quality 92, stepping down by 6 (to no lower than 74) until it fits 20 KB, then at
  200 px if it still does not fit. No art: nothing is sent. If the display answers 503 (busy), one retry after 5 s.

### Display side (firmware)

- **`POST /nowplaying`** (key needed), JSON body:
  `{"state":"playing|paused|stopped|gone","album":"…","artist":"…","title":"…"}`.
  Reply: `{"cover":"send"}` or `{"cover":"no"}`.
- **`POST /nowplaying/cover`** (key needed), body the JPEG, headers `X-Album` and `X-Artist` (URL-encoded).
  Accepted only if they match the last message's album and artist and the display asked for that album;
  otherwise 409. Over 20 KB: 413. The image width is read from the JPEG's own header, not trusted from the phone.
- **Memory.** The picture is streamed straight into one buffer (never through an Arduino `String`). It is accepted
  only while the display has asked for it, and only if the largest free 8-bit block is at least the body size plus
  8 KB; otherwise 503 and the phone retries once. When the display asks for a picture, no Spotify request or cover
  download is running (it asks only when Spotify cannot be asked), so no TLS session competes for the heap. The
  upload has a 5 s limit so a stalled phone cannot hold up `/state`, settings or an update for long. The low-water
  marks from check 7's method (`heap.minFree`) are recorded in the acceptance check.
- The web task only records what arrived (under `StateLock`); the Spotify task acts on it, as it does for
  link/unlink requests today. At most one picture is held; a newer one replaces an older unused one.
- **The link is live** for 10 minutes after the last message whose state is `playing` or `paused`. `stopped`,
  `gone` or 10 quiet minutes end it.
- **On a message**, the display compares the phone's album and artist with the phone's previous message (not with
  Spotify's text, which can be spelt differently: "Various Artists", remaster suffixes). Comparison ignores case
  and surrounding or repeated spaces.
  - Same album as the phone's last message: nothing to fetch.
  - A different album, and a Spotify check can go out within 5 s (not held, not in an error backoff, and the limit
    keeper's floor, release 10's `notBeforeFloor`, allows it): one Spotify check at once. The cover comes from
    Spotify as today.
  - A different album, and Spotify cannot be asked within 5 s (a hold, an error backoff, or the one-a-minute floor
    while slow, capped or just after a hold): reply `{"cover":"send"}` and show the phone's picture when it
    arrives, through the same decode, resample, show and save path. Its cover id is `phone:` plus a hash of album
    and artist. The next Spotify check that goes out anyway replaces it with Spotify's original.
  - Every Spotify request a phone message causes is counted by the limit keeper like any other (caps, slow spell),
    and restarts the backup countdown.
- **While the link is live** release 10's own checks become a backup: every 2 minutes while the phone says
  playing, every 5 minutes while it says paused, no song-end checks or re-checks. Not live: release 10's schedule
  unchanged. Spotify's answer always wins over the phone's when they disagree.
- **After a hold**, the first Spotify answer replaces a `phone:` cover with Spotify's original in one clean swap,
  even for the same album (the original is the better picture).
- **Recently-played** never replaces a phone picture with an older album: a phone cover is recorded as shown with
  no Spotify time (`gRecency.shown(id, 0)`) and as seen playing now (`seenPlaying` with the wall clock). With the
  clock not yet set the existing rule already keeps a cover of unknown time.
- A long pause sends no messages, so after 10 minutes paused the link lapses and release 10's paused ladder takes
  over (60 s by then). Pressing play sends a message and makes it live again.
- `GET /state` gains `"phoneLink": {"live":true,"lastS":12,"messages":34,"pictures":1}` (`lastS` null before the
  first message); the Developer settings line reads "Phone link live, last message 12 s ago · 34 messages,
  1 picture since start".

### Requests per day (estimate)

Six hours of music with the link live: about 30 an hour of backup plus a few album changes, about 200. The other
18 hours on release 10's quiet ladder (at most 30 an hour), up to about 540. About 750 a day, against about 2,500
for release 10.

## Testing

- Pure firmware logic in `core/` with native tests: the link state (live, expiry, gone), the decision on each
  message (nothing / check now / ask for the picture), the backup intervals, album matching, and the rule that no
  phone message causes a request during a hold.
- App: unit tests for change detection, merging within 500 ms, message building, the JPEG size steps, and the
  Settings card's states (Paparazzi snapshot).
- A new acceptance check: play from the phone (album change shows within 2 s); play on another device with the
  phone as remote (does the link go live?); pause/resume; walk out of Wi-Fi range; and the hold case (simulated
  in a development build by a route or flag that starts a short hold).

## What is left to the builder

Class and file names beyond those above; the exact hash for `phone:` ids; how the app wakes `DisplayFinder` from
the service; log wording; where the hold-simulation switch lives in development builds (never in release builds).

## Calls made without the owner (theirs to overrule)

Spotify only; Wi-Fi only; off until switched on; 10-minute live window (a long pause lapses it); backup every
2 min playing and 5 min paused; the phone's picture is also used whenever a Spotify check would wait more than 5 s
(the one-a-minute spells too), and is replaced by Spotify's original at the next check, even for the same album;
picture at most 300 px and 20 KB; album changes judged from the phone's own messages, not by matching Spotify's
text; no message queue on the phone.
