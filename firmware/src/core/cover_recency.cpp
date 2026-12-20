#include "cover_recency.h"

namespace {

bool digits(std::string_view s, size_t at, size_t n, int& out) {
  if (at + n > s.size()) return false;
  out = 0;
  for (size_t i = at; i < at + n; i++) {
    if (s[i] < '0' || s[i] > '9') return false;
    out = out * 10 + (s[i] - '0');
  }
  return true;
}

// Days from 1970-01-01 to y-m-d in the proleptic Gregorian calendar (H. Hinnant's days_from_civil).
int64_t daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int64_t yoe = y - era * 400;
  const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

int daysInMonth(int y, int m) {
  static const int DAYS[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
  return m == 2 && leap ? 29 : DAYS[m - 1];
}

}  // namespace

int64_t parseUtcMs(std::string_view s) {
  int y, mo, d, h, mi, se;
  if (!digits(s, 0, 4, y) || s.size() < 20 || s[4] != '-' || !digits(s, 5, 2, mo) || s[7] != '-' ||
      !digits(s, 8, 2, d) || s[10] != 'T' || !digits(s, 11, 2, h) || s[13] != ':' || !digits(s, 14, 2, mi) ||
      s[16] != ':' || !digits(s, 17, 2, se)) {
    return 0;
  }
  if (mo < 1 || mo > 12 || d < 1 || d > daysInMonth(y, mo) || h > 23 || mi > 59 || se > 59) return 0;
  size_t i = 19;
  int ms = 0;
  if (s[i] == '.') {
    int n = 0;
    for (i++; i < s.size() && s[i] >= '0' && s[i] <= '9'; i++, n++) {
      if (n < 3) ms = ms * 10 + (s[i] - '0');
    }
    if (n == 0) return 0;
    for (; n < 3; n++) ms *= 10;
  }
  if (i + 1 != s.size() || s[i] != 'Z') return 0;
  return ((daysFromCivil(y, mo, d) * 24 + h) * 60 + mi) * 60000LL + se * 1000LL + ms;
}

void CoverRecency::shown(const std::string& id, int64_t seenAtMs) {
  id_ = id;
  seen_ = id.empty() ? 0 : seenAtMs;
}

void CoverRecency::restore(const std::string& id, const std::string& stored) {
  int64_t ms = 0;
  const size_t sp = stored.find(' ');
  if (!id.empty() && sp != std::string::npos && stored.compare(0, sp, id) == 0 && sp + 1 < stored.size()) {
    for (size_t i = sp + 1; i < stored.size(); i++) {
      if (stored[i] < '0' || stored[i] > '9' || ms > INT64_MAX / 10 - 9) {
        ms = 0;
        break;
      }
      ms = ms * 10 + (stored[i] - '0');
    }
  }
  if (!id.empty() && id == id_ && seen_ > ms) ms = seen_;  // a redraw of the cover already shown
  shown(id, ms);
  if (ms > 0) {
    storedId_ = id;
    storedSeen_ = ms;
  }
}

void CoverRecency::seenPlaying(int64_t clockMs, int64_t spotifyMs) {
  if (id_.empty()) return;
  if (clockMs > seen_) seen_ = clockMs;
  if (spotifyMs > seen_) seen_ = spotifyMs;
}

bool CoverRecency::recentMayReplace(int64_t playedAtMs) const {
  if (id_.empty()) return true;
  return seen_ > 0 && playedAtMs > seen_ + RECENT_MARGIN_MS;
}

bool CoverRecency::storeDue() const {
  if (id_.empty() || seen_ <= 0) return false;
  return id_ != storedId_ || seen_ - storedSeen_ >= SEEN_STORE_EVERY_MS;
}

std::string CoverRecency::storedForm() const { return id_ + " " + std::to_string(seen_); }

void CoverRecency::stored() {
  storedId_ = id_;
  storedSeen_ = seen_;
}
