#include "spotify_limit.h"

#include <stdio.h>
#include <stdlib.h>

namespace {

constexpr int RECORD_FIELDS = 8;  // version holdUntilS holdLenS slowUntilS slowLenS kind retryAfterS atS
constexpr long long RECORD_VERSION = 1;

int64_t ceilDiv1000(int64_t ms) { return ms <= 0 ? 0 : (ms + 999) / 1000; }

uint32_t clampU32(int64_t v) {
  if (v <= 0) return 0;
  return v >= (int64_t)UINT32_MAX ? UINT32_MAX - 1 : (uint32_t)v;
}

// Reads whitespace-separated non-negative integers; false on anything else.
bool readFields(const std::string& s, long long (&out)[RECORD_FIELDS]) {
  const char* p = s.c_str();
  for (int i = 0; i < RECORD_FIELDS; i++) {
    while (*p == ' ') p++;
    if (*p < '0' || *p > '9') return false;
    char* end = nullptr;
    const long long v = strtoll(p, &end, 10);
    if (end == p || v < 0) return false;
    out[i] = v;
    p = end;
  }
  while (*p == ' ') p++;
  return *p == '\0';
}

}  // namespace

const char* limitKindName(LimitKind k) {
  switch (k) {
    case LimitKind::Rate: return "rate";
    case LimitKind::Quota: return "quota";
    default: return "";
  }
}

const char* limitModeName(LimitMode m) {
  switch (m) {
    case LimitMode::Held: return "held";
    case LimitMode::Slow: return "slow";
    case LimitMode::Ramp: return "ramp";
    case LimitMode::Capped: return "capped";
    default: return "normal";
  }
}

void SpotifyLimit::restore(const std::string& stored, int64_t nowMs) {
  long long f[RECORD_FIELDS];
  if (!readFields(stored, f) || f[0] != RECORD_VERSION || f[2] > UINT32_MAX || f[4] > UINT32_MAX || f[5] > 2 ||
      f[6] > UINT32_MAX) {
    return;
  }
  hold_ = {f[1], (uint32_t)f[2]};
  slow_ = {f[3], (uint32_t)f[4]};
  lastKind_ = (LimitKind)f[5];
  lastRetryAfterS_ = (uint32_t)f[6];
  lastAtS_ = f[7];
  // Until the wall clock is set, each saved spell runs for its full saved length from now.
  if (hold_.lenS > 0) {
    hasHold_ = true;
    holdEndMs_ = nowMs + (int64_t)hold_.lenS * 1000;
  }
  if (slow_.lenS > 0) {
    hasSlow_ = true;
    slowUntilMs_ = nowMs + (int64_t)slow_.lenS * 1000;
  }
  waitingForClock_ = true;
}

SpotifyLimit::Span SpotifyLimit::spanFor(int64_t endMs, int64_t nowMs, int64_t nowEpochS) {
  Span s;
  s.lenS = clampU32(ceilDiv1000(endMs - nowMs));
  s.untilS = nowEpochS > 0 ? nowEpochS + (int64_t)s.lenS : 0;
  return s;
}

bool SpotifyLimit::update(int64_t nowMs, int64_t nowEpochS) {
  bool changed = false;
  if (nowEpochS > 0) {
    if (waitingForClock_) {
      // Put the saved spells on this start's timeline. Only those saved with a wall-clock end can be placed;
      // the others keep their full length from start. 1 s late: both clock readings are whole seconds, so the
      // end could otherwise come up to a second before Spotify's.
      waitingForClock_ = false;
      if (hold_.lenS > 0 && hold_.untilS > 0) holdEndMs_ = nowMs + (hold_.untilS - nowEpochS + 1) * 1000;
      if (slow_.lenS > 0 && slow_.untilS > 0) slowUntilMs_ = nowMs + (slow_.untilS - nowEpochS + 1) * 1000;
      if (lastAtS_ > 0 && lastAtS_ <= nowEpochS) {
        hasLastAt_ = true;
        lastAtMs_ = nowMs - (nowEpochS - lastAtS_) * 1000;
      }
    }
    // Spells saved before the clock was set get their wall-clock end now.
    if (hold_.lenS > 0 && hold_.untilS == 0 && hasHold_) {
      if (nowMs < holdEndMs_) {
        hold_ = spanFor(holdEndMs_, nowMs, nowEpochS);
      } else {
        // Already over: date its end in the past (rounded later, not earlier), so a restart in the next 2 h does
        // not hold for its whole length again once the clock is set.
        hold_.untilS = nowEpochS - (nowMs - holdEndMs_) / 1000;
      }
      changed = true;
    }
    if (slow_.lenS > 0 && slow_.untilS == 0 && hasSlow_ && nowMs < slowUntilMs_) {
      slow_ = spanFor(slowUntilMs_, nowMs, nowEpochS);
      changed = true;
    }
    if (lastAtS_ == 0 && hasLastAt_) {
      lastAtS_ = nowEpochS - (nowMs - lastAtMs_) / 1000;
      changed = true;
    }
  }
  // Drop what can no longer matter: a hold once it cannot cause an escalation, a slow spell once it is over.
  if (hold_.lenS > 0 && hasHold_ && nowMs - holdEndMs_ >= ESCALATE_WITHIN_MS) {
    hold_ = Span();
    changed = true;
  }
  if (slow_.lenS > 0 && hasSlow_ && nowMs >= slowUntilMs_) {
    slow_ = Span();
    changed = true;
  }
  return changed;
}

void SpotifyLimit::count(int64_t nowMs, uint32_t requests) {
  const int64_t cur = nowMs / BUCKET_MS;
  if (!haveBucket_) {
    haveBucket_ = true;
    newestBucket_ = cur;
  } else if (cur > newestBucket_) {
    const int64_t steps = cur - newestBucket_ < BUCKETS ? cur - newestBucket_ : BUCKETS;
    for (int64_t i = 1; i <= steps; i++) buckets_[(newestBucket_ + i) % BUCKETS] = 0;
    newestBucket_ = cur;
  }
  if (cur < newestBucket_) return;  // the clock never runs backwards; ignore rather than misfile
  uint16_t& b = buckets_[cur % BUCKETS];
  const uint32_t v = (uint32_t)b + requests;
  b = v > 65535 ? 65535 : (uint16_t)v;
}

uint32_t SpotifyLimit::sum(int64_t nowMs, int buckets) const {
  if (!haveBucket_) return 0;
  const int64_t cur = nowMs / BUCKET_MS;
  int64_t from = cur - buckets + 1;
  if (from < newestBucket_ - BUCKETS + 1) from = newestBucket_ - BUCKETS + 1;
  if (from < 0) from = 0;  // before the clock's first bucket nothing was counted
  uint32_t total = 0;
  for (int64_t n = from; n <= newestBucket_ && n <= cur; n++) total += buckets_[n % BUCKETS];
  return total;
}

uint32_t SpotifyLimit::on429(int64_t nowMs, int64_t nowEpochS, bool quota, uint32_t retryAfterS) {
  return startHold(nowMs, nowEpochS, quota, retryAfterS, false);
}

uint32_t SpotifyLimit::devHold(int64_t nowMs, int64_t nowEpochS, uint32_t retryAfterS) {
  return startHold(nowMs, nowEpochS, false, retryAfterS, true);
}

uint32_t SpotifyLimit::startHold(int64_t nowMs, int64_t nowEpochS, bool quota, uint32_t retryAfterS, bool dev) {
  hits_++;
  int64_t holdS;
  if (quota) {
    holdS = retryAfterS > 0 ? retryAfterS : QUOTA_DEFAULT_S;
  } else {
    holdS = retryAfterS > 0 ? (int64_t)retryAfterS + 1 : RATE_DEFAULT_S;
  }
  // Judged against the last real hold: a development hold neither escalates nor counts as an earlier hold.
  const bool hasEarlier = devHeld_ ? hasRealEnd_ : hasHold_;
  const int64_t earlierEndMs = devHeld_ ? realEndMs_ : holdEndMs_;
  const bool escalate =
      !dev && hasEarlier && nowMs >= earlierEndMs && nowMs - earlierEndMs < ESCALATE_WITHIN_MS;
  if (escalate && holdS < ESCALATED_HOLD_S) holdS = ESCALATED_HOLD_S;
  if (holdS > MAX_HOLD_S) holdS = MAX_HOLD_S;

  int64_t endMs = nowMs + holdS * 1000;
  if (held(nowMs) && holdEndMs_ > endMs) endMs = holdEndMs_;  // never shortens a hold already running
  if (dev && !devHeld_) {  // keep the real hold's end for the next real 429
    hasRealEnd_ = hasHold_;
    realEndMs_ = holdEndMs_;
  }
  devHeld_ = dev;
  if (!dev) hasRealEnd_ = false;
  hasHold_ = true;
  holdEndMs_ = endMs;
  hold_ = spanFor(endMs, nowMs, nowEpochS);
  if (escalate) {
    const int64_t slowEnd = endMs + SLOW_FOR_MS;
    if (!hasSlow_ || slowUntilMs_ < slowEnd) {
      hasSlow_ = true;
      slowUntilMs_ = slowEnd;
    }
  }
  if (hasSlow_ && nowMs < slowUntilMs_) slow_ = spanFor(slowUntilMs_, nowMs, nowEpochS);

  lastKind_ = quota ? LimitKind::Quota : LimitKind::Rate;
  lastRetryAfterS_ = retryAfterS;
  hasLastAt_ = true;
  lastAtMs_ = nowMs;
  lastAtS_ = nowEpochS;
  return clampU32(ceilDiv1000(endMs - nowMs));
}

uint32_t SpotifyLimit::holdRemainingMs(int64_t nowMs) const {
  return held(nowMs) ? clampU32(holdEndMs_ - nowMs) : 0;
}

bool SpotifyLimit::ramping(int64_t nowMs) const {
  return hasHold_ && nowMs >= holdEndMs_ && nowMs - holdEndMs_ < RAMP_FOR_MS;
}

bool SpotifyLimit::capped(int64_t nowMs) const { return lastHour(nowMs) >= HOUR_CAP || lastDay(nowMs) >= DAY_CAP; }

LimitMode SpotifyLimit::mode(int64_t nowMs) const {
  if (held(nowMs)) return LimitMode::Held;
  if (slow(nowMs)) return LimitMode::Slow;
  if (ramping(nowMs)) return LimitMode::Ramp;
  if (capped(nowMs)) return LimitMode::Capped;
  return LimitMode::Normal;
}

uint32_t SpotifyLimit::floorMs(int64_t nowMs) const {
  uint32_t f = 0;
  auto atLeast = [&f](uint32_t v) {
    if (v > f) f = v;
  };
  if (held(nowMs) || slow(nowMs) || capped(nowMs)) atLeast(SLOW_MS);
  if (ramping(nowMs)) atLeast(nowMs - holdEndMs_ < RAMP_FIRST_FOR_MS ? RAMP_FIRST_MS : RAMP_LATER_MS);
  return f;
}

LimitReadout SpotifyLimit::readout(int64_t nowMs) const {
  LimitReadout r;
  r.mode = mode(nowMs);
  r.holdS = clampU32(ceilDiv1000(holdRemainingMs(nowMs)));
  r.lastKind = lastKind_;
  r.lastRetryAfterS = lastRetryAfterS_;
  if (hasLastAt_ && nowMs >= lastAtMs_) {
    r.hasLastAgo = true;
    r.lastAgoS = clampU32((nowMs - lastAtMs_) / 1000);
  }
  r.hits = hits_;
  r.lastHour = lastHour(nowMs);
  r.lastDay = lastDay(nowMs);
  return r;
}

std::string SpotifyLimit::storedForm() const {
  char buf[128];
  snprintf(buf, sizeof buf, "%lld %lld %lu %lld %lu %u %lu %lld", RECORD_VERSION, (long long)hold_.untilS,
           (unsigned long)hold_.lenS, (long long)slow_.untilS, (unsigned long)slow_.lenS, (unsigned)lastKind_,
           (unsigned long)lastRetryAfterS_, (long long)lastAtS_);
  return buf;
}
