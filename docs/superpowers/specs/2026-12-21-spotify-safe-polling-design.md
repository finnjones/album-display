# Spotify safe polling (release 10) — design

## Why

Release 9 checked Spotify's currently-playing endpoint once a second while music played and every 2 s
otherwise, up to ~43,000 requests a day. On 2026-12-21 Spotify answered 429 and the cover froze. Spotify
publishes no number for its limits; the best evidence (reports/Spotify API polling rate limits.md) is a
quota of roughly 25,000–28,000 requests a day, shared by every Personal-tier app on the owner's developer
account since July 2026, with holds of ~2–23 h when it is spent. The owner chose the safe schedule from that
report (about 2,500 requests on a normal day) and wants the cover never to be blocked again. A phone link
that reports song changes is a later, separate piece of work.

## Goals

- Stay about a tenth of the estimated quota: ~2,500 requests/day normally, never more than 4,000.
- A song that ends by itself still changes the cover within ~1–3 s; a skip within 15 s (7.5 s average).
- Never send a request during a Spotify hold, including across restarts and power cuts.
- After every 429, record which limit it was (Spotify's `reason`) and how long Spotify asked to wait, and show it.

Non-goals: the phone link; drawing anything over the cover on the panel; changing the cover pipeline.

## Approaches

1. **Fixed slower interval (5 s or 10 s).** Simple, but 5 s spends 40–45% of the estimate on a normal day and
   more than all of it on a long one; 10 s still spends ~20% and makes natural song ends slower than today.
2. **Slow base + a check timed to the end of each song + slow quiet-time checks (chosen).** Same idea as Home
   Assistant's Spotify integration (30 s base + a poll at track end). ~2,550/day, natural ends stay fast.
3. **Push from the phone.** Fastest for skips, but needs the phone at home; planned as an add-on over 2.

## Check schedule (pure logic: `core/poll_schedule`)

Times are from the device's own clock (monotonic ms), never Spotify's `timestamp`.

| State (from the last reply) | Next check |
|---|---|
| Playing | 15 s after the last check started. If the reply had `progress_ms` and `duration_ms`, also a check at song end + 1 s when that is sooner. |
| End check found the same song | +3 s, then +6 s, then only the 15 s rhythm for that song (unless its remaining time jumps back above 20 s: replay or seek, which re-arms the end check). |
| A song change seen by a regular check (a skip) | one extra check 5 s later, for chained skips. |
| Paused | every 30 s for the first 10 min paused, then every 60 s. |
| Nothing playing | every 30 s for the first 5 min, every 60 s until 30 min, then every 120 s. |
| Network error | unchanged: 30 s doubling to 5 min. |

No check is ever scheduled less than 1 s ahead. When the panel wakes or Wi-Fi comes back the display checks
at once (as now) and the quiet-time ladder starts again at 30 s. "At once" and error backoffs still keep the
limits' floor below (one check a minute while slow, capped or in the first 10 min after a hold), counted from the
last request, so flapping Wi-Fi cannot add checks (found in review).

## Limits and holds (pure logic: `core/spotify_limit`)

- **Counting.** Every request to `api.spotify.com` is counted (currently-playing, recently-played, a 401 retry)
  in 10-minute buckets: "last hour" is the last 6 buckets, "last day" the last 144. Token refreshes go to
  `accounts.spotify.com` and are not counted. Counts are not kept across restarts; holds are.
- **Caps.** At 450 in the last hour or 4,000 in the last day the display drops to one check a minute with no
  extra checks until the count falls below the cap.
- **On a 429** the body's `error.reason` is read:
  - `QUOTA_EXCEEDED`: hold exactly `Retry-After`; 1 h if the header is missing.
  - no reason (short-window rate limit): hold `Retry-After` + 1 s; 30 s if missing. (A rule for a third one
    within 10 minutes was dropped in review: the 2 h rule below already holds the second one for 1 h.)
  - no hold is longer than 48 h, twice the longest reported, so a garbled header cannot stop the display for
    months (found in review). A 429 whose body is cut short still counts as a 429, with no reason.
  - any 429 within 2 h after a previous hold ended: hold at least 1 h, then one check a minute (no extras)
    for 24 h.
- **During a hold** nothing is sent to Spotify: no check, no recently-played, no token refresh. Re-linking does
  not cut a hold (the quota belongs to the developer account, not the link).
- **After a hold** the display ramps up: at most one check a minute for 10 min, then every 30 s for 20 min,
  no extra checks, then the normal schedule.
- **Across restarts.** The hold end (wall clock), its length, the 24 h slow-mode end, and the last 429's reason,
  `Retry-After` and time are saved in NVS (`album/sp_limit`) on every 429. At boot, with the clock synced, the
  saved times apply as they are; before the clock is synced a saved hold blocks for its full length from boot.

## What the owner sees

- `GET /state` gains `spotifyLimit`: `mode` (normal, held, ramp, slow, capped), `holdS` (seconds left),
  `lastReason` (quota, rate or ""), `lastRetryAfterS`, `lastAgoS` (null when unknown), `hits` (429s since
  start), `lastHour`, `lastDay`.
- `lastError` keeps `spotify_rate_limited` for both kinds (older apps keep working).
- The app's Home screen replaces the raw error with when checks resume and which limit it was; Developer
  settings shows the counts, the mode and the last limit.
- The serial log gets one line per 429 with endpoint, reason, `Retry-After` and the hold.

## Other changes in release 10

- `HOLD_SPOTIFY_CONNECTION` goes back to 0. With checks ≥15 s apart the kept connection closes (10 s idle)
  before the next check anyway, and check 7's lowest-memory mark (20 KB) failed at 9 KB with it on.
- 20 MHz Wi-Fi channels stay.

## Calls made without the owner (theirs to overrule)

15 s base rather than 10 s; the quiet-time ladder as in the report (not capped at 30 s); no extra checks while
ramping, slowed or capped; a 429 of either kind starts the ramp; panel wake restarts the quiet-time ladder;
hourly/daily counts are lost on restart; nothing drawn on the panel; any one hold at most 48 h; a saved hold end
is placed 1 s late after a restart (the clock readings are whole seconds).
