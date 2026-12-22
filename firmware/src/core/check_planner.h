#pragma once
#include <stdint.h>

#include "phone_link.h"
#include "poll_schedule.h"
#include "spotify_parse.h"

// When the next currently-playing check goes out: PollSchedule's rhythm, the phone link's wishes, Spotify's limits and
// error backoffs in one place. Pure logic, no Arduino. Times: monotonic ms from the device's own clock.
//
// - A trusted phone: every PhoneLink::BACKUP_PLAYING_MS (BACKUP_PAUSED_MS after a paused message), counted from the
//   last request. Otherwise PollSchedule, which is fed every answer in every standing, so it is current when trust is
//   lost.
// - The phone's album gets its own check when that is due (see PhoneLink) and one re-check (PhoneRecheck).
// - A song end missed while the phone was trusted is checked at once, as PollSchedule's own song-end check: Spotify
//   still on the old song is asked again 3 s and then 6 s later.
// - A message that costs the phone its trust (another device) brings the full schedule back, counted from the last
//   request. The end of a live link is checked at once.
// - None of these goes out before the limit keeper's floor, or cuts an error backoff.

struct LimitNow {  // from SpotifyLimit
  uint32_t floorMs = 0;
  bool extras = true;
  uint32_t heldMs = 0;
};

struct CheckDone {
  bool answered = false;             // a currently-playing answer came
  int64_t startMs = -1, endMs = -1;  // that request
  int64_t lastRequestMs = -1;        // the cycle's last request, recently-played included
  bool shown = false;                // the answer's cover is on the panel
  uint8_t errors = 0;                // network failures in a row
};

// The caller asks only while it can check: not during a hold, with the panel off or without Wi-Fi (notReady). Called
// under StateLock, for the phone link.
class CheckPlanner {
 public:
  // The display can check (again): one check at once, and the phone earns trust afresh.
  void restart(int64_t nowMs, PhoneLink& phone, const LimitNow& lim);
  void notReady();  // forgets a pending re-check: restart() follows
  // Wi-Fi is back: check at once. Only when the errors allow it (wakeCutsWait).
  void cutBackoff(int64_t nowMs, const LimitNow& lim);
  // On every pass: when the next check goes out. nowMs or sooner: now.
  int64_t dueAtMs(int64_t nowMs, PhoneLink& phone, const LimitNow& lim);
  void started(int64_t nowMs, PhoneLink& phone);  // the check goes out now
  void finished(int64_t nowMs, const CheckDone& c, const NowPlaying& np, PhoneLink& phone, const LimitNow& lim);
  void failed(int64_t nowMs, uint8_t errors, const LimitNow& lim);  // an exception in the cycle
  bool inBackoff() const { return inBackoff_; }
  // For the log: the next check's time and the reason for it. Read both right after finished() or failed(): a later
  // dueAtMs() may move them together. The phone's own check may still come before it.
  int64_t nextAtMs() const { return nextAtMs_; }
  const char* why() const { return why_; }

 private:
  void sooner(int64_t atMs, const char* why);

  PollSchedule schedule_;
  PhoneRecheck recheck_;
  int64_t nextAtMs_ = 0;        // without the phone's own check, which its messages and picture keep moving
  int64_t lastRequestMs_ = -1;  // -1: none yet
  bool inBackoff_ = false;      // nextAtMs_ came from errorBackoffMs
  Standing standing_ = Standing::Off;  // the phone's, when last looked at
  const char* why_ = "none";
};
