#include <unity.h>

#include <stdint.h>

#include <string>
#include <vector>

#include "core/check_planner.h"
#include "core/phone_link.h"
#include "core/poll_policy.h"

void setUp() {}
void tearDown() {}

namespace {
constexpr int64_t T0 = 5000000;       // an arbitrary monotonic start; the times in the tests are ms after it
constexpr int64_t STEP_MS = 250;      // one pass of the Spotify task
constexpr int64_t REPLY_MS = 300;     // how long a request takes
constexpr int64_t PICTURE_MS = 1000;  // the phone's picture comes this long after its message

struct Song {
  int64_t startMs;
  std::string album, song;
  int64_t lengthMs;
};

PhoneMessage message(PhoneState state, const std::string& album, const std::string& song, int64_t leftMs = -1,
                     bool remote = false) {
  PhoneMessage m;
  m.state = state;
  m.album = album;
  m.artist = "Artist";
  m.title = song;
  m.leftMs = leftMs;
  m.remote = remote;
  return m;
}

NowPlaying plays(const std::string& album, const std::string& song, int64_t progressMs, int64_t durationMs) {
  NowPlaying np;
  np.state = PlayState::Playing;
  np.hasCover = true;
  np.coverId = np.title = album;
  np.itemId = np.song = song;
  np.progressMs = progressMs;
  np.durationMs = durationMs;
  return np;
}

// The Spotify task, the phone, and a Spotify that is lagMs behind the music. Does around the planner what the task
// does, one pass every STEP_MS. An answer holds what Spotify knew when its request went out.
class Replay {
 public:
  // What happens.
  std::vector<Song> songs;
  int64_t lagMs = 0;
  LimitNow lim;                                   // on every pass, but for the hold
  int64_t heldFromMs = -1, heldUntilMs = -1;      // Spotify's hold, then SpotifyLimit's first 10 minutes after it
  int64_t errorsFromMs = -1, errorsUntilMs = -1;  // requests get a network error
  int64_t wifiBackMs = -1;
  int64_t pausedFromMs = -1, pausedUntilMs = -1;  // Spotify says paused, with the song it had when it began

  void phone(int64_t atMs, const PhoneMessage& m) { messages_.push_back({atMs, m}); }
  // The phone sends songs[index] delayMs after it began.
  void phoneSends(size_t index, int64_t delayMs, bool withLeft = true, bool remote = false) {
    const Song& s = songs[index];
    phone(s.startMs + delayMs,
          message(PhoneState::Playing, s.album, s.song, withLeft ? s.lengthMs - delayMs : -1, remote));
  }

  // What was seen.
  struct Shown {
    int64_t atMs;
    std::string album;
  };
  struct Stood {
    int64_t atMs;
    Standing standing;
  };
  std::vector<Shown> panel;       // every change of the album on the panel
  std::vector<int64_t> requests;  // when each went out
  std::vector<Stood> standings;   // every change of standing
  PhoneLink link;
  CheckPlanner planner;

  void run(int64_t untilMs) {
    for (; nowMs_ < untilMs; nowMs_ += STEP_MS) pass();
  }

  int requestsIn(int64_t fromMs, int64_t untilMs) const {
    int n = 0;
    for (int64_t t : requests) n += t >= fromMs && t < untilMs;
    return n;
  }
  int64_t shownAt(const std::string& album) const {  // the first time; -1: never
    for (const Shown& s : panel) {
      if (s.album == album) return s.atMs;
    }
    return -1;
  }
  Standing standingAt(int64_t atMs) const {
    Standing at = Standing::Off;
    for (const Stood& s : standings) {
      if (s.atMs <= atMs) at = s.standing;
    }
    return at;
  }
  int64_t shortestGapMs(int64_t fromMs = 0) const {
    int64_t gap = INT64_MAX;
    for (size_t i = 1; i < requests.size(); ++i) {
      if (requests[i - 1] >= fromMs && requests[i] - requests[i - 1] < gap) gap = requests[i] - requests[i - 1];
    }
    return gap;
  }

 private:
  struct Sent {
    int64_t atMs;
    PhoneMessage m;
  };

  bool thisPass(int64_t atMs) const { return atMs > nowMs_ - STEP_MS && atMs <= nowMs_; }

  LimitNow limitNow() const {
    LimitNow l = lim;
    if (nowMs_ >= heldFromMs && nowMs_ < heldUntilMs) l.heldMs = static_cast<uint32_t>(heldUntilMs - nowMs_);
    if (heldUntilMs >= 0 && nowMs_ >= heldUntilMs && nowMs_ < heldUntilMs + 600000) {
      l.floorMs = 60000;
      l.extras = false;
    }
    return l;
  }

  NowPlaying spotifyAt(int64_t atMs) const {
    if (atMs >= pausedFromMs && atMs < pausedUntilMs) {
      NowPlaying np = spotifyAt(pausedFromMs - 1);
      if (np.hasCover) np.state = PlayState::Paused;
      return np;
    }
    const Song* on = nullptr;
    for (const Song& s : songs) {
      if (s.startMs <= atMs) on = &s;
    }
    if (!on || atMs - on->startMs > on->lengthMs) return NowPlaying();
    return plays(on->album, on->song, atMs - on->startMs, on->lengthMs);
  }

  void show(int64_t atMs, const std::string& album) {
    if (panel.empty() || panel.back().album != album) panel.push_back({atMs, album});
  }

  void noteStanding() {
    const Standing s = link.standing(T0 + nowMs_);
    if (standings.empty() || standings.back().standing != s) standings.push_back({nowMs_, s});
  }

  void pass() {
    const int64_t now = T0 + nowMs_;
    const LimitNow l = limitNow();
    for (const Sent& s : messages_) {
      if (thisPass(s.atMs)) link.onMessage(now, s.m, l.heldMs == 0 && !planner.inBackoff());
      // Offered after every message, whatever its answer was: only a picture that is wanted is taken.
      if (thisPass(s.atMs + PICTURE_MS) && link.pictureWanted(s.m.album, s.m.artist)) {
        link.pictureTaken(now);
        show(nowMs_, s.m.album);
      }
    }
    noteStanding();
    if (sentMs_ >= 0) {
      if (nowMs_ < sentMs_ + REPLY_MS) return;
      answer(l);
      noteStanding();
    }
    if (l.heldMs > 0) {
      planner.notReady();
      ready_ = false;
      return;
    }
    if (!ready_) {
      ready_ = true;
      planner.restart(now, link, l);
    }
    if (wifiBackMs >= 0 && nowMs_ >= wifiBackMs) {
      wifiBackMs = -1;
      if (wakeCutsWait(errors_)) planner.cutBackoff(now, l);
    }
    const int64_t due = planner.dueAtMs(now, link, l);
    TEST_ASSERT_EQUAL_INT64(due, planner.dueAtMs(now, link, l));  // asking changes nothing
    noteStanding();
    if (due > now) return;
    planner.started(now, link);
    requests.push_back(nowMs_);
    sentMs_ = nowMs_;
  }

  void answer(const LimitNow& l) {
    CheckDone c;
    c.startMs = c.lastRequestMs = T0 + sentMs_;
    c.endMs = T0 + sentMs_ + REPLY_MS;
    const NowPlaying np = spotifyAt(sentMs_ - lagMs);
    if (sentMs_ >= errorsFromMs && sentMs_ < errorsUntilMs) {
      errors_++;
    } else if (l.heldMs == 0) {
      errors_ = 0;
      c.answered = true;
      if (np.hasCover && !link.lateAnswer(c.endMs, answerOf(np))) show(sentMs_ + REPLY_MS, np.title);
      c.shown = np.hasCover && !panel.empty() && panel.back().album == np.title;
    }
    c.errors = errors_;
    planner.finished(T0 + nowMs_, c, np, link, l);
    sentMs_ = -1;
  }

  std::vector<Sent> messages_;
  int64_t nowMs_ = 0;
  int64_t sentMs_ = -1;  // the request under way
  uint8_t errors_ = 0;
  bool ready_ = false;
};

// 2026-12-22, ms after 10:26:26.
constexpr int64_t LOVELY_MS = 183000, POISON_MS = 440000;
std::vector<Song> thatMorning() {
  return {{0, "Rain", "Rain", 183000},
          {LOVELY_MS, "Menagerie", "Lovely Day", 257000},
          {POISON_MS, "Poison", "Poison", 261000}};
}

void assertBetween(int64_t from, int64_t until, int64_t actual) {
  TEST_ASSERT_GREATER_OR_EQUAL_INT64(from, actual);
  TEST_ASSERT_LESS_OR_EQUAL_INT64(until, actual);
}

// The panel showed these albums in this order and nothing else: no wrong cover, and none that came back.
void assertPanel(const std::vector<std::string>& albums, const Replay& r) {
  std::string want, got;
  for (const std::string& a : albums) want += a + ", ";
  for (const Replay::Shown& s : r.panel) got += s.album + ", ";
  TEST_ASSERT_EQUAL_STRING(want.c_str(), got.c_str());
}

void assertStood(Standing want, Standing got) {
  TEST_ASSERT_EQUAL_STRING(standingName(want), standingName(got));
}

// A planner with a phone, driven one call at a time.
struct Bench {
  CheckPlanner planner;
  PhoneLink link;
  LimitNow lim;

  Bench() { planner.restart(T0, link, lim); }
  int64_t due(int64_t atMs) { return planner.dueAtMs(T0 + atMs, link, lim) - T0; }
  void send(int64_t atMs, const PhoneMessage& m) { link.onMessage(T0 + atMs, m, !planner.inBackoff()); }
  // One check that goes out at atMs and is answered.
  void answered(int64_t atMs, const NowPlaying& np, bool shown = true, uint8_t errors = 0) {
    CheckDone c;
    c.answered = true;
    c.startMs = c.lastRequestMs = T0 + atMs;
    c.endMs = T0 + atMs + REPLY_MS;
    c.shown = shown;
    c.errors = errors;
    planner.started(T0 + atMs, link);
    planner.finished(c.endMs, c, np, link, lim);
  }
  void unanswered(int64_t atMs, uint8_t errors, uint32_t heldMs = 0) {
    CheckDone c;
    c.startMs = c.lastRequestMs = T0 + atMs;
    c.endMs = T0 + atMs + REPLY_MS;
    c.errors = errors;
    LimitNow l = lim;
    l.heldMs = heldMs;
    planner.started(T0 + atMs, link);
    planner.finished(c.endMs, c, NowPlaying(), link, l);
  }
  // The phone plays "A" from 0 and is trusted; the last request went out at 21000. leftMs: in its message.
  void trust(int64_t leftMs = -1) {
    send(0, message(PhoneState::Playing, "A", "a", leftMs));
    TEST_ASSERT_EQUAL_INT64(0, due(0));
    answered(0, plays("A", "a", 0, 300000));
    answered(21000, plays("A", "a", 21000, 300000));
    assertStood(Standing::Trusted, link.standing(T0 + 21300));
    TEST_ASSERT_EQUAL_INT64(141000, due(21500));
    TEST_ASSERT_EQUAL_STRING("phone backup", planner.why());
  }
};
}  // namespace

// ---- the replay of 2026-12-22 ----

void test_replay_phone_goes_quiet() {
  for (const int64_t lag : {0, 2000}) {
    for (int64_t delay = 0; delay <= 3000; delay += 250) {
      Replay r;
      r.songs = thatMorning();
      r.lagMs = lag;
      r.phoneSends(0, delay);
      r.phoneSends(1, delay);
      r.run(600000);
      assertPanel({"Rain", "Menagerie", "Poison"}, r);
      assertBetween(POISON_MS, POISON_MS + 6000, r.shownAt("Poison"));
      assertStood(Standing::Trusted, r.standingAt(POISON_MS - 1));
    }
  }
}

void test_replay_quiet_old_app() {
  // The end comes from the position in Spotify's answer. When Spotify is behind, so is that position: the end is
  // expected later by as much.
  const struct {
    int64_t lagMs, lateMs;
  } cases[] = {{0, 6000}, {2000, 7500}};
  for (const auto& c : cases) {
    for (int64_t delay = 0; delay <= 3000; delay += 250) {
      Replay r;
      r.songs = thatMorning();
      r.lagMs = c.lagMs;
      r.phoneSends(0, delay, false);
      r.phoneSends(1, delay, false);
      r.run(600000);
      assertPanel({"Rain", "Menagerie", "Poison"}, r);
      assertBetween(POISON_MS, POISON_MS + c.lateMs, r.shownAt("Poison"));
    }
  }
}

void test_replay_phone_says_paused() {
  Replay r;
  r.songs = thatMorning();
  r.phoneSends(0, 500);
  r.phoneSends(1, 500);
  r.phone(200000, message(PhoneState::Paused, "Menagerie", "Lovely Day"));
  r.run(600000);
  assertStood(Standing::Trusted, r.standingAt(200000));
  assertStood(Standing::Watched, r.standingAt(206000));
  assertPanel({"Rain", "Menagerie", "Poison"}, r);
  assertBetween(POISON_MS, POISON_MS + 3000, r.shownAt("Poison"));
}

// The music moves to another device right after the phone's new album: the phone says paused and another album plays.
void test_replay_paused_right_after_a_new_album() {
  for (int64_t after = 250; after <= 5000; after += 250) {  // the picture comes at 1000
    const int64_t paused = LOVELY_MS + 500 + after;
    Replay r;
    r.songs = thatMorning();
    r.songs[2].startMs = paused;
    r.phoneSends(0, 500);
    r.phoneSends(1, 500);
    r.phone(paused, message(PhoneState::Paused, "Menagerie", "Lovely Day"));
    r.run(400000);
    assertPanel({"Rain", "Menagerie", "Poison"}, r);
    // The check 5 s after the pause is still hidden (Spotify could be behind), the re-check 3 s later is not.
    assertBetween(paused + 8000, paused + 9000, r.shownAt("Poison"));
    TEST_ASSERT_EQUAL_INT(2, r.requestsIn(paused, r.shownAt("Poison")));
  }
}

// The phone says paused and goes quiet; Spotify still says paused while the hub starts (7 s), then the hub plays
// another album.
void test_replay_paused_then_the_hub_starts_late() {
  for (int64_t hubAt = 67000; hubAt <= 70000; hubAt += 250) {
    Replay r;
    r.songs = {{0, "Phone", "Song", 900000}, {hubAt, "Hub", "Other", 900000}};
    r.pausedFromMs = 60000;
    r.pausedUntilMs = hubAt;
    r.phoneSends(0, 500);
    r.phone(60500, message(PhoneState::Paused, "Phone", "Song"));
    r.run(300000);
    assertStood(Standing::Trusted, r.standingAt(hubAt - 1));
    assertPanel({"Phone", "Hub"}, r);
    assertBetween(hubAt, hubAt + 32000, r.shownAt("Hub"));
  }
}

// Paused on the phone, nothing else playing: 30 s checks while trusted, then the usual paused rhythm.
void test_replay_a_long_pause_on_the_phone_alone() {
  Replay r;
  r.songs = {{0, "Phone", "Song", 900000}};
  r.pausedFromMs = 60000;
  r.pausedUntilMs = 2000000;
  r.phoneSends(0, 500);
  r.phone(60500, message(PhoneState::Paused, "Phone", "Song"));
  r.run(60500 + 600000 + 120000);
  assertPanel({"Phone"}, r);
  assertStood(Standing::Trusted, r.standingAt(100000));
  assertStood(Standing::Off, r.standingAt(60500 + 600000 + 1000));
  TEST_ASSERT_LESS_OR_EQUAL_INT(22, r.requestsIn(60500, 60500 + 600000));
  int64_t prev = -1;
  for (int64_t t : r.requests) {
    if (t < 60500 + 600000 + 1000) continue;
    if (prev >= 0) assertBetween(29000, 61000, t - prev);
    prev = t;
  }
  TEST_ASSERT_TRUE(prev >= 0);
}

void test_replay_phone_repeats_old_news() {
  for (int64_t delay = 0; delay <= 3000; delay += 250) {
    Replay r;
    r.songs = thatMorning();
    r.phoneSends(0, delay);
    for (int64_t at = LOVELY_MS + delay; at < 700000; at += 120000) {
      r.phone(at, message(PhoneState::Playing, "Menagerie", "Lovely Day", 257000 - delay));
    }
    r.run(700000);
    assertPanel({"Rain", "Menagerie", "Poison"}, r);
    assertBetween(POISON_MS, POISON_MS + 6000, r.shownAt("Poison"));
  }
}

void test_replay_another_device_phone_silent() {
  Replay r;
  r.songs = thatMorning();
  r.phoneSends(0, 500, true, true);
  r.phoneSends(1, 500, true, true);
  r.run(600000);
  assertPanel({"Rain", "Menagerie", "Poison"}, r);
  assertBetween(POISON_MS, POISON_MS + 3000, r.shownAt("Poison"));
  for (const Replay::Stood& s : r.standings) TEST_ASSERT_TRUE(s.standing != Standing::Trusted);

  for (int64_t skip = 300000; skip < 316000; skip += 500) {  // Lovely Day is cut short on the hub
    Replay cut;
    cut.songs = thatMorning();
    cut.songs[2].startMs = skip;
    cut.phoneSends(0, 500, true, true);
    cut.phoneSends(1, 500, true, true);
    cut.run(500000);
    assertPanel({"Rain", "Menagerie", "Poison"}, cut);
    assertBetween(skip, skip + 16000, cut.shownAt("Poison"));
  }
}

void test_song_end_with_spotify_behind() {
  const struct {
    int64_t lagMs, lateMs;
    int tries;
  } cases[] = {{7000, 10000, 2}, {9000, 16000, 3}};
  for (const auto& c : cases) {
    Replay r;
    r.songs = thatMorning();
    r.lagMs = c.lagMs;
    r.phoneSends(0, 1500);
    r.phoneSends(1, 1500);
    r.run(600000);
    assertPanel({"Rain", "Menagerie", "Poison"}, r);
    const int64_t shown = r.shownAt("Poison");
    assertBetween(POISON_MS, POISON_MS + c.lateMs, shown);
    TEST_ASSERT_EQUAL_INT(c.tries, r.requestsIn(POISON_MS, shown));
  }
}

void test_skip_on_the_hub_while_trusted_and_quiet() {
  for (int64_t skip = 210000; skip < 330000; skip += 7000) {
    Replay r;
    r.songs = {{0, "Rain", "Rain", 183000},
               {LOVELY_MS, "Menagerie", "Lovely Day", 900000},
               {skip, "Poison", "Poison", 900000},
               {skip + 200000, "Hub", "Next", 900000}};
    r.phoneSends(0, 500);
    r.phoneSends(1, 500);
    r.run(700000);
    assertPanel({"Rain", "Menagerie", "Poison", "Hub"}, r);
    assertBetween(skip, skip + 121000, r.shownAt("Poison"));
    assertBetween(skip + 200000, skip + 216000, r.shownAt("Hub"));
  }
}

// ---- what it costs ----

void test_skips_while_trusted_cost_what_they_did() {
  for (const int64_t lag : {0, 6000}) {
    Replay r;
    r.lagMs = lag;
    for (int i = 0; i < 20; ++i) {
      r.songs.push_back({i * 180000, "Album " + std::to_string(i), "Song " + std::to_string(i), 240000});
      r.phoneSends(i, 500);
    }
    r.run(3600000);
    TEST_ASSERT_LESS_OR_EQUAL_INT(55, static_cast<int>(r.requests.size()));
    TEST_ASSERT_EQUAL_INT(20, static_cast<int>(r.panel.size()));  // each cover once
    bool trusted = false;
    for (const Replay::Stood& s : r.standings) {
      if (trusted) assertStood(Standing::Trusted, s.standing);
      trusted = trusted || s.standing == Standing::Trusted;
    }
    TEST_ASSERT_TRUE(trusted);
  }
}

void test_an_hour_on_another_device() {
  Replay r;
  for (int i = 0; i < 18; ++i) {
    r.songs.push_back({i * 200000, "Album " + std::to_string(i), "Song " + std::to_string(i), 200000});
    r.phoneSends(i, 500, true, true);
  }
  r.run(3600000);
  assertBetween(230, 290, static_cast<int64_t>(r.requests.size()));  // the full schedule, and little more
  TEST_ASSERT_EQUAL_INT(18, static_cast<int>(r.panel.size()));
}

void test_a_burst_while_overruled_gets_one_check() {
  constexpr int64_t BURST_MS = 500000;
  Replay quiet, burst;
  for (Replay* r : {&quiet, &burst}) {
    r->songs = {{0, "Rain", "Rain", 183000}, {LOVELY_MS, "Hub", "Hub song", 900000}};
    r->phoneSends(0, 500);
    if (r == &burst) {
      for (int i = 0; i < 6; ++i) {
        r->phone(BURST_MS + i * 1000, message(PhoneState::Playing, "Skip " + std::to_string(i), "x", 200000));
      }
    }
    r->run(BURST_MS + 60000);
    assertStood(Standing::Overruled, r->standingAt(BURST_MS - 1));
    assertPanel({"Rain", "Hub"}, *r);
  }
  TEST_ASSERT_LESS_OR_EQUAL_INT(quiet.requestsIn(BURST_MS, BURST_MS + 60000) + 2,
                                burst.requestsIn(BURST_MS, BURST_MS + 60000));
  const int64_t last = BURST_MS + 5000;
  TEST_ASSERT_EQUAL_INT(1, burst.requestsIn(last + 2000, last + 2500));  // the check 2 s after the newest message
  TEST_ASSERT_EQUAL_INT(1, burst.requestsIn(last + 5000, last + 5500));  // and its one re-check
}

// ---- the limits ----

void test_limits_are_kept() {
  LimitNow slow;
  slow.floorMs = 60000;
  slow.extras = false;
  {  // trusted, then a missed song end
    Replay r;
    r.songs = thatMorning();
    r.lim = slow;
    r.phoneSends(0, 1500);
    r.phoneSends(1, 1500);
    r.run(700000);
    TEST_ASSERT_GREATER_OR_EQUAL_INT64(60000, r.shortestGapMs());
    TEST_ASSERT_EQUAL_UINT32(1, r.link.readout(T0 + 600000).missedEnds);
    assertPanel({"Rain", "Menagerie", "Poison"}, r);
    assertBetween(POISON_MS, POISON_MS + 61000, r.shownAt("Poison"));
  }
  {  // watched: another device, a pause, and the end of the link
    Replay r;
    r.songs = thatMorning();
    r.lim = slow;
    r.phoneSends(0, 500);
    r.phoneSends(1, 500, true, true);
    r.phone(250000, message(PhoneState::Paused, "Menagerie", "Lovely Day"));
    r.phone(280000, message(PhoneState::Gone, "", ""));
    r.run(700000);
    TEST_ASSERT_GREATER_OR_EQUAL_INT64(60000, r.shortestGapMs());
    assertPanel({"Rain", "Menagerie", "Poison"}, r);
  }
  {  // overruled, with messages coming in
    Replay r;
    r.songs = {{0, "Rain", "Rain", 183000}, {LOVELY_MS, "Hub", "Hub song", 900000}};
    r.lim = slow;
    r.phoneSends(0, 500);
    for (int64_t at = 400000; at < 600000; at += 7000) {
      r.phone(at, message(PhoneState::Playing, "Skip " + std::to_string(at), "x", 200000));
    }
    r.run(700000);
    TEST_ASSERT_GREATER_OR_EQUAL_INT64(60000, r.shortestGapMs());
    assertStood(Standing::Overruled, r.standingAt(650000));
    assertPanel({"Rain", "Hub"}, r);
  }
  {  // a hold: nothing goes out for a song end or a move to another device; then one check at once, trust afresh
    Replay r;
    r.songs = thatMorning();
    r.heldFromMs = 430000;
    r.heldUntilMs = 500000;
    r.phoneSends(0, 1500);
    r.phoneSends(1, 1500);
    r.phone(450000, message(PhoneState::Playing, "Menagerie", "Lovely Day", 0, true));
    r.run(600000);
    assertStood(Standing::Trusted, r.standingAt(430000));
    TEST_ASSERT_EQUAL_INT(0, r.requestsIn(430000, 500000));
    TEST_ASSERT_EQUAL_INT(1, r.requestsIn(500000, 500250));
    TEST_ASSERT_EQUAL_UINT32(0, r.link.readout(T0 + 600000).missedEnds);
    // The phone speaks again, is trusted and misses Poison's end at 701000: one check a minute all the same.
    r.phone(610000, message(PhoneState::Playing, "Poison", "Poison", 91000));
    r.run(900000);
    TEST_ASSERT_EQUAL_UINT32(1, r.link.readout(T0 + 900000).missedEnds);
    TEST_ASSERT_GREATER_OR_EQUAL_INT64(60000, r.shortestGapMs(500000));
    TEST_ASSERT_GREATER_OR_EQUAL_INT(5, r.requestsIn(500000, 900000));
  }
}

void test_errors_back_off() {
  auto morning = [](Replay& r) {
    r.songs = thatMorning();
    r.errorsFromMs = 300000;
    r.errorsUntilMs = 2000000;
    r.phoneSends(0, 1500);
    r.phoneSends(1, 1500);
  };
  Replay r;  // the end of Lovely Day is missed during the backoff
  morning(r);
  r.run(1200000);
  std::vector<int64_t> failed;
  for (int64_t t : r.requests) {
    if (t >= 300000) failed.push_back(t);
  }
  TEST_ASSERT_GREATER_OR_EQUAL_INT(5, static_cast<int>(failed.size()));
  const int64_t waits[] = {30000, 60000, 120000, 240000};
  for (int i = 0; i < 4; ++i) {
    assertBetween(waits[i] + REPLY_MS, waits[i] + REPLY_MS + 2 * STEP_MS, failed[i + 1] - failed[i]);
  }
  TEST_ASSERT_EQUAL_UINT32(1, r.link.readout(T0 + 600000).missedEnds);
  TEST_ASSERT_TRUE(r.planner.inBackoff());

  Replay cast;  // a move to another device, then the end of the link, during the backoff
  morning(cast);
  cast.phone(420000, message(PhoneState::Playing, "Menagerie", "Lovely Day", 20000, true));
  cast.phone(430000, message(PhoneState::Gone, "", ""));
  cast.run(1200000);
  TEST_ASSERT_TRUE(r.requests == cast.requests);

  Replay back;  // Wi-Fi comes back
  morning(back);
  back.wifiBackMs = 470000;
  back.errorsUntilMs = 460000;
  back.run(600000);
  TEST_ASSERT_EQUAL_INT(1, back.requestsIn(470000, 470250));
  TEST_ASSERT_FALSE(back.planner.inBackoff());
  assertBetween(470000, 471000, back.shownAt("Poison"));
}

// ---- one rule at a time ----

void test_a_missed_song_end_is_checked_now_or_at_the_floor() {
  Bench b;
  b.trust(30000);
  TEST_ASSERT_EQUAL_INT64(141000, b.due(34900));
  TEST_ASSERT_EQUAL_INT64(35000, b.due(35000));
  TEST_ASSERT_EQUAL_STRING("phone missed a song end", b.planner.why());
  TEST_ASSERT_EQUAL_INT64(35000, b.due(35250));  // it does not drift
  b.answered(35250, plays("A", "a", 298000, 300000));  // Spotify is behind: the song-end steps
  TEST_ASSERT_EQUAL_INT64(35250 + REPLY_MS + 3000, b.due(36000));
  TEST_ASSERT_EQUAL_STRING("re-check", b.planner.why());

  Bench slow;
  slow.trust(30000);
  slow.lim.floorMs = 60000;
  slow.lim.extras = false;
  TEST_ASSERT_EQUAL_INT64(21000 + 60000, slow.due(35000));
  TEST_ASSERT_EQUAL_INT64(21000 + 60000, slow.due(50000));  // and is not forgotten
}

void test_a_song_end_missed_in_a_backoff_is_left_to_its_check() {
  for (const bool cut : {false, true}) {
    Bench b;
    b.trust(130000);
    b.unanswered(120000, 1);
    TEST_ASSERT_TRUE(b.planner.inBackoff());
    const int64_t backoff = 120000 + REPLY_MS + 30000;
    TEST_ASSERT_EQUAL_INT64(backoff, b.due(121000));
    TEST_ASSERT_EQUAL_INT64(backoff, b.due(136000));  // missed at 135000
    TEST_ASSERT_EQUAL_STRING("backoff", b.planner.why());
    int64_t at = backoff;
    if (cut) {
      at = 140000;
      b.planner.cutBackoff(T0 + at, b.lim);
      TEST_ASSERT_FALSE(b.planner.inBackoff());
      TEST_ASSERT_EQUAL_INT64(at, b.due(at));
    }
    b.answered(at, plays("A", "a", 290000, 300000));
    // At its time it is the song-end check, so the 3 s step follows. Sooner, it is an ordinary one.
    TEST_ASSERT_EQUAL_INT64(at + REPLY_MS + (cut ? 11000 : 3000), b.due(at + 1000));
    TEST_ASSERT_EQUAL_STRING(cut ? "song end" : "re-check", b.planner.why());
  }
}

void test_another_device_counts_from_the_last_request() {
  Bench b;
  b.trust();
  b.send(25000, message(PhoneState::Playing, "A", "a", -1, true));
  TEST_ASSERT_EQUAL_INT64(36000, b.due(25000));
  for (int64_t at = 26000; at < 36000; at += 1000) {  // back and forth: adds nothing, moves nothing
    b.send(at, message(PhoneState::Playing, "A", "a", -1, at % 2000 != 0));
    TEST_ASSERT_EQUAL_INT64(36000, b.due(at));
  }
  Bench late;  // the last request is long ago: now
  late.trust();
  late.send(90000, message(PhoneState::Playing, "A", "a", -1, true));
  TEST_ASSERT_LESS_OR_EQUAL_INT64(90000, late.due(90000));
  Bench slow;
  slow.trust();
  slow.lim.floorMs = 60000;
  slow.send(40000, message(PhoneState::Playing, "A", "a", -1, true));
  TEST_ASSERT_EQUAL_INT64(81000, slow.due(40000));
}

void test_the_end_of_a_live_link_is_checked_at_once() {
  const PhoneMessage gone = message(PhoneState::Gone, "", "");
  Bench b;
  b.trust();
  b.send(30000, gone);
  TEST_ASSERT_EQUAL_INT64(30000, b.due(30000));
  TEST_ASSERT_EQUAL_INT64(30000, b.due(31000));
  b.answered(31000, plays("A", "a", 31000, 300000));
  b.send(32000, gone);  // it was not live
  TEST_ASSERT_EQUAL_INT64(46000, b.due(32000));

  Bench watched;
  watched.send(0, message(PhoneState::Playing, "A", "a", -1, true));
  watched.due(0);
  watched.answered(0, plays("A", "a", 0, 300000));
  TEST_ASSERT_EQUAL_INT64(15000, watched.due(5000));
  watched.send(6000, gone);
  TEST_ASSERT_EQUAL_INT64(6000, watched.due(6000));

  Bench quiet;  // ten quiet minutes
  quiet.trust();
  quiet.answered(599000, plays("A", "a", 100000, 300000));
  TEST_ASSERT_EQUAL_INT64(719000, quiet.due(599750));
  TEST_ASSERT_EQUAL_INT64(600000, quiet.due(600000));

  Bench during;  // it ended while a check was under way
  during.trust();
  during.send(30100, gone);
  during.answered(30000, plays("A", "a", 30000, 300000));
  TEST_ASSERT_EQUAL_INT64(30500, during.due(30500));

  Bench woken;  // it ended while the display could not check: restart() has its own check
  woken.trust();
  woken.planner.notReady();
  woken.send(30000, gone);
  woken.planner.restart(T0 + 40000, woken.link, woken.lim);
  woken.answered(40000, plays("A", "a", 40000, 300000));
  TEST_ASSERT_EQUAL_INT64(55000, woken.due(40500));

  Bench slow;
  slow.trust();
  slow.lim.floorMs = 60000;
  slow.send(30000, gone);
  TEST_ASSERT_EQUAL_INT64(81000, slow.due(30000));
}

void test_a_restart_checks_at_once_and_resets_trust() {
  Bench b;
  b.trust();
  b.planner.restart(T0 + 30000, b.link, b.lim);
  assertStood(Standing::Watched, b.link.standing(T0 + 30000));
  TEST_ASSERT_EQUAL_INT64(30000, b.due(30000));
  b.unanswered(30000, 1);
  b.lim.floorMs = 60000;
  b.planner.restart(T0 + 40000, b.link, b.lim);
  TEST_ASSERT_FALSE(b.planner.inBackoff());
  TEST_ASSERT_EQUAL_INT64(90000, b.due(40000));
  b.lim.floorMs = 0;
  b.answered(90000, plays("B", "b", 0, 300000));  // another song after a wake is not a skip: no follow-up
  TEST_ASSERT_EQUAL_INT64(105000, b.due(90500));
}

void test_trust_lost_by_an_answer_adds_no_check() {
  Bench b;
  b.trust();
  b.answered(141000, plays("Hub", "h", 50000, 300000));
  assertStood(Standing::Overruled, b.link.standing(T0 + 141300));
  // A new song found by an ordinary check: the schedule's own follow-up.
  TEST_ASSERT_EQUAL_INT64(141000 + REPLY_MS + 5000, b.due(141500));
  TEST_ASSERT_EQUAL_STRING("follow-up", b.planner.why());
  b.answered(146500, plays("Hub", "h", 55500, 300000));
  TEST_ASSERT_EQUAL_INT64(161500, b.due(147000));
  TEST_ASSERT_EQUAL_STRING("rhythm", b.planner.why());

  Bench slow;  // no extra checks: no follow-up either
  slow.trust();
  slow.lim.floorMs = 60000;
  slow.lim.extras = false;
  slow.answered(141000, plays("Hub", "h", 50000, 300000));
  TEST_ASSERT_EQUAL_INT64(201000, slow.due(141500));
  TEST_ASSERT_EQUAL_STRING("rhythm", slow.planner.why());

  Bench paused;  // watched: the paused schedule, not the 15 s of a message
  paused.trust();
  NowPlaying np = plays("A", "a", 141000, 300000);
  np.state = PlayState::Paused;
  paused.answered(141000, np);
  assertStood(Standing::Watched, paused.link.standing(T0 + 141300));
  TEST_ASSERT_EQUAL_INT64(171000, paused.due(141500));
}

void test_the_phones_own_check_needs_extras_or_a_missing_cover() {
  const PhoneMessage next = message(PhoneState::Playing, "B", "b");
  Bench b;
  b.trust();
  b.send(30000, next);
  TEST_ASSERT_EQUAL_INT64(34000, b.due(30000));
  TEST_ASSERT_EQUAL_INT64(T0 + 141000, b.planner.nextAtMs());  // for the log, with why(): what the last check planned
  TEST_ASSERT_EQUAL_STRING("phone backup", b.planner.why());
  b.link.pictureTaken(T0 + 31000);
  TEST_ASSERT_EQUAL_INT64(51000, b.due(31000));
  b.lim.floorMs = 60000;
  TEST_ASSERT_EQUAL_INT64(81000, b.due(31000));
  b.lim.extras = false;
  TEST_ASSERT_EQUAL_INT64(141000, b.due(31000));  // the picture is up: the backup does for it
  b.send(32000, message(PhoneState::Playing, "C", "c"));
  TEST_ASSERT_EQUAL_INT64(81000, b.due(32000));  // no cover yet
  b.lim = LimitNow();
  b.unanswered(36000, 1);
  b.send(37000, next);
  TEST_ASSERT_EQUAL_INT64(36000 + REPLY_MS + 30000, b.due(37000));  // never in a backoff

  Bench overruled;
  overruled.trust();
  overruled.answered(141000, plays("Hub", "h", 50000, 300000));
  overruled.answered(146500, plays("Hub", "h", 55500, 300000));
  overruled.send(150000, next);
  TEST_ASSERT_EQUAL_INT64(152000, overruled.due(150000));
  overruled.lim.extras = false;
  TEST_ASSERT_EQUAL_INT64(161500, overruled.due(150000));
}

void test_the_phones_check_that_finds_another_album_gets_one_recheck() {
  Bench b;
  b.trust();
  b.send(30000, message(PhoneState::Playing, "B", "b"));
  b.answered(34000, plays("A", "a", 34000, 300000), false);
  assertStood(Standing::Trusted, b.link.standing(T0 + 34300));  // Spotify is behind, not the phone
  TEST_ASSERT_EQUAL_INT64(37000, b.due(34500));
  TEST_ASSERT_EQUAL_STRING("phone re-check", b.planner.why());
  b.send(35000, message(PhoneState::Playing, "B", "b", -1, true));
  TEST_ASSERT_EQUAL_INT64(37000, b.due(35000));  // the move to another device does not put it off
  b.answered(37000, plays("A", "a", 37000, 300000), false);
  TEST_ASSERT_EQUAL_INT64(52000, b.due(37500));  // hidden: watched, on the full schedule

  Bench moved;  // a newer album came while the check was under way: that one gets its own check
  moved.trust();
  moved.send(30000, message(PhoneState::Playing, "B", "b"));
  moved.planner.started(T0 + 34000, moved.link);
  moved.send(34100, message(PhoneState::Playing, "C", "c"));
  CheckDone c;
  c.answered = true;
  c.startMs = c.lastRequestMs = T0 + 34000;
  c.endMs = T0 + 34300;
  moved.planner.finished(T0 + 34300, c, plays("A", "a", 34000, 300000), moved.link, moved.lim);
  TEST_ASSERT_EQUAL_INT64(38100, moved.due(34500));

  Bench found;
  found.trust();
  found.send(30000, message(PhoneState::Playing, "B", "b"));
  found.answered(34000, plays("B", "b", 4000, 300000));
  TEST_ASSERT_EQUAL_INT64(154000, found.due(34500));
  TEST_ASSERT_FALSE(found.link.coverMissing());

  Bench noCover;  // found, but its cover could not be fetched
  noCover.trust();
  noCover.send(30000, message(PhoneState::Playing, "B", "b"));
  noCover.answered(34000, plays("B", "b", 4000, 300000), false);
  TEST_ASSERT_EQUAL_INT64(154000, noCover.due(34500));
  TEST_ASSERT_TRUE(noCover.link.coverMissing());

  Bench held;  // the recently-played after it got a 429
  held.trust();
  held.send(30000, message(PhoneState::Playing, "B", "b"));
  held.lim.heldMs = 30000;
  held.answered(34000, plays("A", "a", 34000, 300000), false);
  TEST_ASSERT_EQUAL_STRING("phone backup", held.planner.why());
}

void test_a_check_that_fails_frees_an_overruled_phone() {
  auto afterFailure = [](uint8_t errors, uint32_t heldMs) {
    Bench b;
    b.trust();
    b.answered(141000, plays("Hub", "h", 50000, 300000));
    b.send(150000, message(PhoneState::Playing, "B", "b"));
    b.unanswered(152000, errors, heldMs);
    return b.link.standing(T0 + 152300);
  };
  assertStood(Standing::Watched, afterFailure(1, 0));
  assertStood(Standing::Watched, afterFailure(0, 30000));
  assertStood(Standing::Overruled, afterFailure(0, 0));  // an update began: Spotify was not asked
}

void test_what_follows_a_check_without_an_answer() {
  Bench b;
  b.trust();
  b.unanswered(141000, 0);  // no error either
  TEST_ASSERT_EQUAL_INT64(141000 + REPLY_MS + 15000, b.due(141500));
  TEST_ASSERT_EQUAL_STRING("none", b.planner.why());
  TEST_ASSERT_FALSE(b.planner.inBackoff());
  b.unanswered(157000, 2);
  TEST_ASSERT_EQUAL_INT64(157000 + REPLY_MS + 60000, b.due(157500));
  TEST_ASSERT_EQUAL_STRING("backoff", b.planner.why());
  // Currently-playing answered, the recently-played after it failed: the schedule stays.
  b.answered(218000, plays("A", "a", 218000, 300000), true, 3);
  TEST_ASSERT_FALSE(b.planner.inBackoff());
  TEST_ASSERT_EQUAL_INT64(338000, b.due(218500));
}

void test_the_floor_and_the_gap_count_from_the_last_request() {
  Bench b;
  b.trust();
  CheckDone c;  // currently-playing at 141000, a recently-played at 143000
  c.answered = c.shown = true;
  c.startMs = T0 + 141000;
  c.endMs = T0 + 141300;
  c.lastRequestMs = T0 + 143000;
  b.planner.started(T0 + 141000, b.link);
  b.planner.finished(T0 + 144000, c, plays("A", "a", 141000, 300000), b.link, b.lim);
  TEST_ASSERT_EQUAL_INT64(143000 + 120000, b.due(144000));
  b.send(145000, message(PhoneState::Gone, "", ""));
  b.lim.floorMs = 60000;
  TEST_ASSERT_EQUAL_INT64(203000, b.due(145000));

  Bench plan;  // the full schedule counts from the check, the floor from the last request
  plan.planner.started(T0, plan.link);
  c.startMs = T0;
  c.endMs = T0 + 300;
  c.lastRequestMs = T0 + 2000;
  plan.lim.floorMs = 60000;
  plan.planner.finished(T0 + 3000, c, plays("A", "a", 0, 300000), plan.link, plan.lim);
  TEST_ASSERT_EQUAL_INT64(62000, plan.due(3000));

  Bench slow;  // the schedule's time has passed when a slow download is over: still a short gap
  c.lastRequestMs = T0;
  slow.planner.started(T0, slow.link);
  slow.planner.finished(T0 + 20000, c, plays("A", "a", 0, 300000), slow.link, slow.lim);
  TEST_ASSERT_EQUAL_INT64(20000 + MIN_GAP_MS, slow.due(20000));
}

void test_the_song_end_counts_from_the_answer_not_from_the_download() {
  Bench b;
  b.trust();  // no leftMs: Spotify's answer gives the end
  CheckDone c;
  c.answered = c.shown = true;
  c.startMs = c.lastRequestMs = T0 + 141000;
  c.endMs = T0 + 141300;
  b.planner.started(T0 + 141000, b.link);
  b.planner.finished(T0 + 145000, c, plays("A", "a", 270000, 300000), b.link, b.lim);
  TEST_ASSERT_EQUAL_INT64(261000, b.due(176000));
  TEST_ASSERT_EQUAL_INT64(176300, b.due(176300));  // 141300 + 30000 + 5000
}

void test_an_exception_backs_off() {
  Bench b;
  b.trust();
  b.planner.started(T0 + 141000, b.link);
  b.planner.failed(T0 + 142000, 2, b.lim);
  TEST_ASSERT_TRUE(b.planner.inBackoff());
  TEST_ASSERT_EQUAL_STRING("backoff", b.planner.why());
  TEST_ASSERT_EQUAL_INT64(T0 + 202000, b.planner.nextAtMs());
  TEST_ASSERT_EQUAL_INT64(202000, b.due(142000));
  b.lim.floorMs = 60000;
  b.planner.failed(T0 + 142000, 1, b.lim);
  TEST_ASSERT_EQUAL_INT64(202000, b.due(142000));  // a request may have gone out just before
  b.planner.cutBackoff(T0 + 150000, b.lim);
  TEST_ASSERT_EQUAL_INT64(202000, b.due(150000));
  b.lim.floorMs = 0;
  b.planner.cutBackoff(T0 + 150000, b.lim);
  TEST_ASSERT_EQUAL_INT64(150000, b.due(150000));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_replay_phone_goes_quiet);
  RUN_TEST(test_replay_quiet_old_app);
  RUN_TEST(test_replay_phone_says_paused);
  RUN_TEST(test_replay_paused_right_after_a_new_album);
  RUN_TEST(test_replay_paused_then_the_hub_starts_late);
  RUN_TEST(test_replay_a_long_pause_on_the_phone_alone);
  RUN_TEST(test_replay_phone_repeats_old_news);
  RUN_TEST(test_replay_another_device_phone_silent);
  RUN_TEST(test_song_end_with_spotify_behind);
  RUN_TEST(test_skip_on_the_hub_while_trusted_and_quiet);
  RUN_TEST(test_skips_while_trusted_cost_what_they_did);
  RUN_TEST(test_an_hour_on_another_device);
  RUN_TEST(test_a_burst_while_overruled_gets_one_check);
  RUN_TEST(test_limits_are_kept);
  RUN_TEST(test_errors_back_off);
  RUN_TEST(test_a_missed_song_end_is_checked_now_or_at_the_floor);
  RUN_TEST(test_a_song_end_missed_in_a_backoff_is_left_to_its_check);
  RUN_TEST(test_another_device_counts_from_the_last_request);
  RUN_TEST(test_the_end_of_a_live_link_is_checked_at_once);
  RUN_TEST(test_a_restart_checks_at_once_and_resets_trust);
  RUN_TEST(test_trust_lost_by_an_answer_adds_no_check);
  RUN_TEST(test_the_phones_own_check_needs_extras_or_a_missing_cover);
  RUN_TEST(test_the_phones_check_that_finds_another_album_gets_one_recheck);
  RUN_TEST(test_a_check_that_fails_frees_an_overruled_phone);
  RUN_TEST(test_what_follows_a_check_without_an_answer);
  RUN_TEST(test_the_floor_and_the_gap_count_from_the_last_request);
  RUN_TEST(test_the_song_end_counts_from_the_answer_not_from_the_download);
  RUN_TEST(test_an_exception_backs_off);
  return UNITY_END();
}
