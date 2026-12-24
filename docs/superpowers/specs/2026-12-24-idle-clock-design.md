# Clock when nothing is playing — design

Date: 2026-12-24. Builds on `2026-12-21-off-mode-clock-design.md` (the faces, the fade, who owns the panel).
Approved by the owner in conversation on 2026-12-24.

## Intent

The owner's words: "an option that can be turned on to make it so if spotify is idle for a certain amount of time
without playing then display will switch to showing the clock then we can keep the at night mode as going black but just
during the day the clock will show unless spotify is currently playing".

Our reading, stated to the owner: the display should be useful by day instead of sitting on an old cover.

## Behaviour (as approved)

- A new option, off by default, with a wait of 1, 5, 15 or 30 minutes (5 by default).
- While the display is on and nothing has played for the wait, the clock is on the panel. Paused and stopped both count
  as not playing. When music plays the cover comes back.
- Night is unchanged: the schedule turns the display off, and off is black unless the existing "clock when off" option
  is on. The two options are independent.
- In the morning, with nothing playing, the clock comes straight up: time spent off counts towards the wait.
- By day the clock uses the display's normal brightness. The clock's own brightness is for when the display is off.
  Face and 24-hour time are shared.
- While Spotify cannot be asked, the last answer stands: if music was playing, the cover stays.
- The Spotify checking schedule does not change. With the phone link the cover comes back almost at once; without it, up
  to 2 minutes after a long quiet spell.

## Non-goals

A different face by day, a change to how often Spotify is asked, a change to the schedule or power rules, a release
(its own step with the owner).

## Approaches

1. **The display decides, reusing its clock. Chosen**: it works with the phone away.
2. The phone decides. Rejected: it stops working whenever the phone is away.
3. Turn the display "off" when idle, so the existing clock shows. Rejected: off stops the Spotify checks, so music
   starting would not be noticed.

## Our calls

- "Playing" means Spotify's last answer said so, or a live phone link whose last message is `playing` (not while
  Spotify overrules the phone). Either is enough, so playback that only one of them sees does not bring the clock up.
- When music starts with a new album, the clock stays until the new cover can be shown (4 s at most when the phone
  announces it), so the old cover does not flash up in between.
- A cover that arrives while the clock shows and nothing plays (a recently played album) is stored, not drawn.
- The preview keeps using the clock's own brightness. Changing the new option asks for no preview.
- The home status says "showing the clock" by day too.
- Wire format: `clock` gains `"idle": {"enabled": false, "minutes": 5}`, minutes 1-240. Left out or `null` in a PUT
  keeps the stored values, so the present app cannot wipe them. `API_VERSION` stays 1.
- No heap, no new task; the module's static state stays under 256 bytes.
