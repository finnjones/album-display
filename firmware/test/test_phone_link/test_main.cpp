#include <unity.h>

#include <stdint.h>

#include <string>

#include "core/phone_link.h"

void setUp() {}
void tearDown() {}

namespace {
constexpr int64_t T0 = 5000000;

PhoneMessage msg(PhoneState s, const char* album, const char* artist = "Artist", const char* title = "Song") {
  PhoneMessage m;
  m.state = s;
  m.album = album;
  m.artist = artist;
  m.title = title;
  return m;
}
PhoneMessage playing(const char* album, const char* artist = "Artist", const char* title = "Song") {
  return msg(PhoneState::Playing, album, artist, title);
}
PhoneMessage paused(const char* album, const char* artist = "Artist", const char* title = "Song") {
  return msg(PhoneState::Paused, album, artist, title);
}

// Spotify's answer. The song is unknown unless given: playing() always has the title "Song", so a default title here
// would make every album match.
SpotifyAnswer answer(PlayState state, std::string_view album, std::string_view song = "", int64_t progress = -1,
                     int64_t duration = -1) {
  SpotifyAnswer a;
  a.state = state;
  a.hasCover = state != PlayState::Nothing;
  a.album = album;
  a.song = song;
  a.progressMs = progress;
  a.durationMs = duration;
  return a;
}
SpotifyAnswer plays(std::string_view album, std::string_view song = "") {
  return answer(PlayState::Playing, album, song);
}

// The phone's message, its picture, and Spotify's agreeing answer to the album's check, 20.5 s after the message.
constexpr int64_t TRUST_MS = 20500;
void trust(PhoneLink& l, int64_t t, const PhoneMessage& m) {
  l.onMessage(t, m, true);
  l.pictureTaken(t + 500);
  TEST_ASSERT_TRUE(l.checkStarted(t + TRUST_MS));
  const PlayState state = m.state == PhoneState::Playing ? PlayState::Playing : PlayState::Paused;
  l.spotifyAnswered(t + TRUST_MS, answer(state, m.album, m.title), true);
  TEST_ASSERT_TRUE(l.checkDone());
}
void trust(PhoneLink& l, int64_t t, const char* album) { trust(l, t, playing(album)); }

// The phone says "Old" and is trusted; at T0 + 100000 a backup check finds "Hub" instead.
constexpr int64_t T1 = T0 + 100000;
void overrule(PhoneLink& l) {
  trust(l, T0, "Old");
  l.spotifyAnswered(T1, plays("Hub"), true);
  l.checkDone();
}

void assertStanding(Standing want, const PhoneLink& l, int64_t t) {
  TEST_ASSERT_EQUAL_STRING(standingName(want), standingName(l.standing(t)));
}
}  // namespace

void test_parse_message() {
  PhoneMessage m;
  TEST_ASSERT_TRUE(parsePhoneMessage(R"({"state":"playing","album":"A","artist":"B","title":"C"})", m));
  TEST_ASSERT_TRUE(m.state == PhoneState::Playing);
  TEST_ASSERT_EQUAL_STRING("A", m.album.c_str());
  TEST_ASSERT_EQUAL_STRING("B", m.artist.c_str());
  TEST_ASSERT_EQUAL_STRING("C", m.title.c_str());
  TEST_ASSERT_FALSE(parsePhoneMessage(R"({"state":"loud","album":"A"})", m));
  TEST_ASSERT_FALSE(parsePhoneMessage("not json", m));
  PhoneMessage n;
  TEST_ASSERT_TRUE(parsePhoneMessage(R"({"state":"gone","album":"A","artist":"B"})", n));
  TEST_ASSERT_TRUE(n.state == PhoneState::Gone);
  TEST_ASSERT_EQUAL_STRING("", n.title.c_str());
}

void test_parse_remote_and_left() {
  PhoneMessage m;
  TEST_ASSERT_TRUE(parsePhoneMessage(R"({"state":"playing","album":"A","remote":true,"leftMs":90000})", m));
  TEST_ASSERT_TRUE(m.remote);
  TEST_ASSERT_EQUAL_INT64(90000, m.leftMs);
  PhoneMessage old;
  TEST_ASSERT_TRUE(parsePhoneMessage(R"({"state":"playing","album":"A"})", old));
  TEST_ASSERT_FALSE(old.remote);
  TEST_ASSERT_EQUAL_INT64(-1, old.leftMs);
  PhoneMessage odd;  // wrong types and out-of-range times count as not given
  TEST_ASSERT_TRUE(parsePhoneMessage(R"({"state":"playing","remote":"yes","leftMs":-5})", odd));
  TEST_ASSERT_FALSE(odd.remote);
  TEST_ASSERT_EQUAL_INT64(-1, odd.leftMs);
  TEST_ASSERT_TRUE(parsePhoneMessage(R"({"state":"playing","leftMs":86400001})", odd));
  TEST_ASSERT_EQUAL_INT64(-1, odd.leftMs);
  PhoneMessage limits;
  TEST_ASSERT_TRUE(parsePhoneMessage(R"({"state":"playing","leftMs":0})", limits));
  TEST_ASSERT_EQUAL_INT64(0, limits.leftMs);
  TEST_ASSERT_TRUE(parsePhoneMessage(R"({"state":"playing","leftMs":86400000})", limits));
  TEST_ASSERT_EQUAL_INT64(86400000, limits.leftMs);
}

void test_normalize_and_id() {
  TEST_ASSERT_EQUAL_STRING("the album", normalizeText("  The  Album ").c_str());
  const std::string id = phoneCoverId("The Album", "X");
  TEST_ASSERT_TRUE(id == phoneCoverId("the album ", "x"));
  TEST_ASSERT_TRUE(id != phoneCoverId("The Album", "Y"));
  TEST_ASSERT_EQUAL_INT(0, id.compare(0, 6, "phone:"));
  TEST_ASSERT_EQUAL_UINT32(14, id.size());
}

// ---- the phone comes first: every new album is asked of it ----

void test_every_new_album_is_asked_of_the_phone() {
  PhoneLink l;
  TEST_ASSERT_TRUE(l.onMessage(T0, playing("A"), true));
  TEST_ASSERT_TRUE(l.pictureWanted("a ", "ARTIST"));
  TEST_ASSERT_TRUE(l.onMessage(T0 + 200000, playing("B"), true));  // a song ended, long after
  TEST_ASSERT_TRUE(l.onMessage(T0 + 201000, playing("C"), true));  // skips
  TEST_ASSERT_TRUE(l.onMessage(T0 + 201300, playing("D"), true));
  TEST_ASSERT_TRUE(l.onMessage(T0 + 202000, playing("D", "Someone else"), true));
}

void test_the_same_album_is_asked_for_until_its_picture_came() {
  PhoneLink l;
  l.onMessage(T0, playing("A", "X", "1"), true);
  // Refused (memory) or lost: the same message again, or the next song of the album, asks again.
  TEST_ASSERT_TRUE(l.onMessage(T0 + 5000, playing("A", "X", "1"), true));
  TEST_ASSERT_TRUE(l.onMessage(T0 + 9000, playing("  a ", " x", "2"), true));
  l.pictureTaken(T0 + 9500);
  TEST_ASSERT_FALSE(l.onMessage(T0 + 12000, playing("A", "X", "3"), true));
  TEST_ASSERT_FALSE(l.pictureWanted("A", "X"));
}

void test_a_repeated_message_does_not_renew_the_link() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  TEST_ASSERT_TRUE(l.onMessage(T0 + 400000, playing("A"), true));  // still without a cover: asked for
  TEST_ASSERT_FALSE(l.live(T0 + 600000));
  TEST_ASSERT_FALSE(l.onMessage(T0 + 700000, playing("A"), true));  // and does not start it again
  TEST_ASSERT_FALSE(l.live(T0 + 700000));
  TEST_ASSERT_TRUE(l.onMessage(T0 + 701000, playing("A", "Artist", "Next"), true));
  TEST_ASSERT_TRUE(l.live(T0 + 701000));
}

void test_only_remote_changed_is_a_new_message() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  l.pictureTaken(T0 + 500);
  PhoneMessage r = playing("A");
  r.remote = true;
  TEST_ASSERT_FALSE(l.onMessage(T0 + 500000, r, true));  // renewed, but the same album: no new album check
  TEST_ASSERT_TRUE(l.live(T0 + 1000000 - 1));
  TEST_ASSERT_EQUAL_INT64(T0 + 20500, l.checkDueAtMs(T0 + 500000));
  TEST_ASSERT_FALSE(l.onMessage(T0 + 600000, r, true));  // now it is a repeat
  TEST_ASSERT_TRUE(l.live(T0 + 1099999));
  TEST_ASSERT_FALSE(l.live(T0 + 1100000));
}

void test_a_message_after_the_end_is_always_new() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  l.onMessage(T0 + 1000, msg(PhoneState::Gone, "A"), true);
  TEST_ASSERT_TRUE(l.onMessage(T0 + 2000, playing("A"), true));
  TEST_ASSERT_TRUE(l.live(T0 + 2000));
  l.onMessage(T0 + 3000, msg(PhoneState::Gone, "A"), true);
  l.onMessage(T0 + 4000, msg(PhoneState::Gone, "A"), true);  // also when the end was sent twice
  TEST_ASSERT_TRUE(l.onMessage(T0 + 5000, playing("A"), true));
  TEST_ASSERT_TRUE(l.live(T0 + 604999));
}

void test_state_change_alone_asks_for_no_picture_but_renews_the_link() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  l.pictureTaken(T0 + 500);
  TEST_ASSERT_FALSE(l.onMessage(T0 + 300000, paused("A"), true));
  TEST_ASSERT_TRUE(l.live(T0 + 899999));
  TEST_ASSERT_FALSE(l.live(T0 + 900000));
}

void test_live_window_lapses_after_10_min() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  l.pictureTaken(T0 + 500);
  l.spotifyAnswered(T0 + 20500, plays("A"), false);  // trusted, but Spotify's cover did not download
  TEST_ASSERT_TRUE(l.live(T0 + 599999));
  TEST_ASSERT_EQUAL_UINT32(120000, l.backupMs(T0 + 599999));
  TEST_ASSERT_EQUAL_UINT32(0, l.backupMs(T0 + 600000));
  TEST_ASSERT_FALSE(l.live(T0 + 600000));
  // The link lapsed: the same album afterwards is new to it (a different title: an equal message renews nothing).
  TEST_ASSERT_TRUE(l.onMessage(T0 + 700000, playing("A", "Artist", "Next"), true));
}

void test_stopped_and_gone_end_the_link() {
  for (PhoneState end : {PhoneState::Stopped, PhoneState::Gone}) {
    PhoneLink l;
    l.onMessage(T0, playing("A"), true);
    TEST_ASSERT_FALSE(l.onMessage(T0 + 1000, msg(end, "A"), true));
    TEST_ASSERT_FALSE(l.live(T0 + 1000));
    TEST_ASSERT_EQUAL_UINT32(0, l.backupMs(T0 + 1000));
    TEST_ASSERT_FALSE(l.pictureWanted("A", "Artist"));
    TEST_ASSERT_EQUAL_INT64(-1, l.checkDueAtMs(T0 + 1000));
    TEST_ASSERT_FALSE(l.matches(plays("A", "Song")));
    TEST_ASSERT_TRUE(l.onMessage(T0 + 2000, playing("A"), true));
    TEST_ASSERT_TRUE(l.live(T0 + 2000));
  }
}

void test_picture_for_an_old_album_is_refused() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  l.onMessage(T0 + 1000, playing("B"), true);
  TEST_ASSERT_FALSE(l.pictureWanted("A", "Artist"));
  TEST_ASSERT_TRUE(l.pictureWanted("B", "Artist"));
  l.pictureTaken(T0 + 1500);
  TEST_ASSERT_FALSE(l.pictureWanted("B", "Artist"));
  TEST_ASSERT_EQUAL_UINT32(1, l.readout(T0 + 1500).pictures);
}

void test_an_album_first_seen_with_the_panel_off_is_asked_for_later() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  l.pictureNotWanted();  // the panel was off: the answer was "no"
  TEST_ASSERT_FALSE(l.pictureWanted("A", "Artist"));
  l.pictureTaken(T0 + 500);  // nothing was wanted: not counted
  TEST_ASSERT_EQUAL_UINT32(0, l.readout(T0 + 500).pictures);
  TEST_ASSERT_TRUE(l.onMessage(T0 + 15000, playing("A"), true));
  l.pictureTaken(T0 + 15500);
  l.pictureNotWanted();  // a settled album stays settled
  TEST_ASSERT_FALSE(l.onMessage(T0 + 16000, playing("A"), true));
}

void test_a_picture_that_could_not_be_shown_is_asked_for_again() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  l.pictureTaken(T0 + 500);
  l.pictureFailed(T0 + 600, phoneCoverId("B", "Artist"));  // another album's: nothing changes
  TEST_ASSERT_FALSE(l.onMessage(T0 + 1000, playing("A"), true));
  TEST_ASSERT_EQUAL_INT64(T0 + 20500, l.checkDueAtMs(T0 + 1000));
  l.pictureFailed(T0 + 1100, phoneCoverId("A", "Artist"));
  TEST_ASSERT_EQUAL_INT64(T0 + 1100, l.checkDueAtMs(T0 + 1100));  // and Spotify is asked at once
  TEST_ASSERT_TRUE(l.onMessage(T0 + 2000, playing("A"), true));
}

// ---- Spotify: one check per album, sooner without a picture ----

void test_spotify_is_asked_after_4_s_without_a_picture() {
  PhoneLink l;
  TEST_ASSERT_EQUAL_INT64(-1, l.checkDueAtMs(T0));
  l.onMessage(T0, playing("A"), true);
  TEST_ASSERT_EQUAL_INT64(T0 + 4000, l.checkDueAtMs(T0));
  TEST_ASSERT_TRUE(l.coverMissing());
  l.onMessage(T0 + 3000, playing("A", "Artist", "2"), true);  // the same album: the 4 s do not start again
  TEST_ASSERT_EQUAL_INT64(T0 + 4000, l.checkDueAtMs(T0 + 3000));
}

void test_spotify_confirms_20_s_after_the_picture() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  l.pictureTaken(T0 + 800);
  TEST_ASSERT_FALSE(l.coverMissing());
  TEST_ASSERT_EQUAL_INT64(T0 + 20800, l.checkDueAtMs(T0 + 800));
}

void test_a_burst_of_skips_gets_one_check() {
  PhoneLink l;
  const char* albums[] = {"a", "b", "c", "d", "e", "f"};
  int64_t t = T0;
  for (const char* a : albums) {
    t += 3000;
    TEST_ASSERT_TRUE(l.onMessage(t, playing(a), true));
    l.pictureTaken(t + 500);
    TEST_ASSERT_FALSE(l.checkStarted(t + 600));  // nothing is due in between
  }
  TEST_ASSERT_EQUAL_INT64(t + 20500, l.checkDueAtMs(t + 600));
  TEST_ASSERT_TRUE(l.checkStarted(t + 20500));
  l.spotifyAnswered(t + 20900, plays("f"), true);
  TEST_ASSERT_TRUE(l.checkDone());
  TEST_ASSERT_EQUAL_INT64(-1, l.checkDueAtMs(t + 21000));
  TEST_ASSERT_FALSE(l.checkStarted(t + 30000));  // once
}

void test_a_check_that_got_no_answer_goes_out_again() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  TEST_ASSERT_TRUE(l.checkStarted(T0 + 4000));
  TEST_ASSERT_EQUAL_INT64(-1, l.checkDueAtMs(T0 + 4500));  // under way, so it cannot pull the next one forward
  // An error, a 429 or an upload: checkDone is not called. The next check that goes out is this album's.
  TEST_ASSERT_TRUE(l.checkStarted(T0 + 9000));
  TEST_ASSERT_TRUE(l.checkDone());
  TEST_ASSERT_FALSE(l.checkStarted(T0 + 12000));
}

void test_a_check_under_way_does_not_count_for_the_next_album() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  TEST_ASSERT_TRUE(l.checkStarted(T0 + 4000));
  l.onMessage(T0 + 5000, playing("B"), true);
  l.spotifyAnswered(T0 + 5200, plays("A"), false);
  TEST_ASSERT_FALSE(l.checkDone());  // no re-check for A
  TEST_ASSERT_TRUE(l.pictureWanted("B", "Artist"));
  TEST_ASSERT_EQUAL_INT64(T0 + 9000, l.checkDueAtMs(T0 + 5500));
}

void test_a_picture_after_the_check_gets_its_own_confirmation() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  l.checkStarted(T0 + 4000);
  l.spotifyAnswered(T0 + 4500, plays("Z"), false);
  l.checkDone();
  TEST_ASSERT_EQUAL_INT64(-1, l.checkDueAtMs(T0 + 5000));
  TEST_ASSERT_TRUE(l.onMessage(T0 + 5500, playing("A"), true));  // still without a cover: the picture may yet come
  l.pictureTaken(T0 + 6000);
  TEST_ASSERT_EQUAL_INT64(T0 + 26000, l.checkDueAtMs(T0 + 6000));
}

void test_no_check_due_once_the_link_lapsed() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);  // a long hold: no check could go out
  TEST_ASSERT_EQUAL_INT64(T0 + 4000, l.checkDueAtMs(T0 + 599999));
  TEST_ASSERT_EQUAL_INT64(-1, l.checkDueAtMs(T0 + 600000));
  TEST_ASSERT_FALSE(l.lateAnswer(T0 + 600000, plays("Z")));  // and Spotify's word counts again
}

// ---- Spotify's answers ----

void test_the_first_answer_for_another_album_is_not_shown_the_second_is() {
  PhoneLink l;
  TEST_ASSERT_FALSE(l.lateAnswer(T0, plays("Z")));  // no link
  l.onMessage(T0, playing("B"), true);
  TEST_ASSERT_TRUE(l.lateAnswer(T0 + 100, plays("A")));   // a backup check from before the change answers now
  TEST_ASSERT_FALSE(l.lateAnswer(T0 + 100, plays("b")));  // the right album: Spotify's original may come up
  l.pictureTaken(T0 + 500);
  TEST_ASSERT_TRUE(l.lateAnswer(T0 + 600, plays("A")));
  l.checkStarted(T0 + 20500);
  TEST_ASSERT_TRUE(l.lateAnswer(T0 + 21000, plays("A")));  // Spotify may still be behind
  l.checkDone();
  TEST_ASSERT_FALSE(l.lateAnswer(T0 + 24000, plays("A")));  // the re-check: the names differ, or the phone is wrong
}

void test_spotifys_cover_settles_the_phones_album_only() {
  PhoneLink l;
  l.onMessage(T0, playing("The  Album"), true);
  TEST_ASSERT_TRUE(l.matches(plays("the album")));
  TEST_ASSERT_FALSE(l.matches(plays("the")));
  TEST_ASSERT_FALSE(l.matches(plays("the album 2")));
  l.spotifyAnswered(T0 + 700, plays("Other"), true);
  TEST_ASSERT_TRUE(l.pictureWanted("The Album", "Artist"));
  l.spotifyAnswered(T0 + 800, plays("the album"), false);  // did not download: the phone's is still wanted
  TEST_ASSERT_TRUE(l.pictureWanted("The Album", "Artist"));
  TEST_ASSERT_EQUAL_INT64(T0 + 4000, l.checkDueAtMs(T0 + 800));
  l.spotifyAnswered(T0 + 900, plays("the album"), true);
  TEST_ASSERT_FALSE(l.pictureWanted("The Album", "Artist"));
  TEST_ASSERT_EQUAL_INT64(-1, l.checkDueAtMs(T0 + 1000));  // a backup check came first: no other needed
  TEST_ASSERT_FALSE(l.onMessage(T0 + 1000, playing("The Album"), true));
}

void test_a_recheck_that_still_finds_the_album_just_left_is_not_shown() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  l.onMessage(T0 + 200000, playing("B"), true);
  l.pictureTaken(T0 + 201000);
  l.checkStarted(T0 + 221000);
  l.checkDone();
  TEST_ASSERT_TRUE(l.lateAnswer(T0 + 224000, plays("a")));    // Spotify is far behind: B's picture stays
  TEST_ASSERT_FALSE(l.lateAnswer(T0 + 224000, plays("B (Deluxe)")));  // the names simply differ
  TEST_ASSERT_TRUE(l.lateAnswer(T0 + 244999, plays("A")));
  TEST_ASSERT_FALSE(l.lateAnswer(T0 + 245000, plays("A")));  // a backup check: the phone may be wrong after all
}

void test_an_album_whose_original_is_on_the_panel_needs_no_picture() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  l.spotifyAnswered(T0 + 1000, plays("A"), true);
  // Paused for long, or the link gone for a while, then play again.
  TEST_ASSERT_FALSE(l.onMessage(T0 + 700000, playing("a", "Artist", "Next"), true));
  TEST_ASSERT_EQUAL_INT64(T0 + 720000, l.checkDueAtMs(T0 + 700000));  // still confirmed
  l.onMessage(T0 + 701000, msg(PhoneState::Gone, "A"), true);
  l.spotifyAnswered(T0 + 702000, plays("a"), true);  // the display's own checks
  TEST_ASSERT_FALSE(l.onMessage(T0 + 800000, playing("A", "Artist", "Later"), true));
  // Another artist's album of the same name is another album.
  TEST_ASSERT_TRUE(l.onMessage(T0 + 801000, playing("A", "Someone else"), true));
  // Another album's picture replaces it: from then on A is asked for again.
  l.onMessage(T0 + 802000, playing("B"), true);
  l.pictureTaken(T0 + 802500);
  TEST_ASSERT_TRUE(l.onMessage(T0 + 900000, playing("A"), true));
}

void test_a_cover_whose_artist_is_not_known_does_not_count() {
  PhoneLink l;
  l.spotifyAnswered(T0 - 1000, plays("A"), true);  // before the first message: only the album's name is known
  TEST_ASSERT_TRUE(l.onMessage(T0, playing("A"), true));
}

void test_an_answer_not_on_the_panel_is_not_remembered_as_shown() {
  PhoneLink l;
  l.onMessage(T0 - 700000, playing("A"), true);
  l.spotifyAnswered(T0 - 699000, plays("A"), true);
  l.spotifyAnswered(T0 - 60000, answer(PlayState::Nothing, ""), false);  // the history may have changed the panel
  TEST_ASSERT_TRUE(l.onMessage(T0, playing("A", "Artist", "Again"), true));
  l.onMessage(T0 + 1000, playing("B"), true);
  l.spotifyAnswered(T0 + 1500, plays("A"), true);  // from before the change, and B's picture may be waiting to be shown
  TEST_ASSERT_TRUE(l.onMessage(T0 + 2000, playing("A"), true));
}

void test_readout() {
  PhoneLink l;
  PhoneLinkReadout r = l.readout(T0);
  TEST_ASSERT_FALSE(r.hasLast);
  TEST_ASSERT_FALSE(r.live);
  TEST_ASSERT_EQUAL_UINT32(0, r.messages);
  l.onMessage(T0, playing("A"), true);
  l.onMessage(T0 + 1000, playing("A"), true);
  r = l.readout(T0 + 4999);
  TEST_ASSERT_TRUE(r.hasLast);
  TEST_ASSERT_TRUE(r.live);
  TEST_ASSERT_EQUAL_UINT32(2, r.messages);
  TEST_ASSERT_EQUAL_UINT32(3, r.lastS);
  TEST_ASSERT_EQUAL_UINT32(0, r.pictures);
}

// ---- the three standings ----

void test_a_new_link_is_watched_until_spotify_agrees() {
  PhoneLink l;
  assertStanding(Standing::Off, l, T0);
  l.onMessage(T0, playing("A"), true);
  assertStanding(Standing::Watched, l, T0);
  TEST_ASSERT_EQUAL_UINT32(0, l.backupMs(T0));
  l.pictureTaken(T0 + 500);
  l.checkStarted(T0 + 20500);
  l.spotifyAnswered(T0 + 20900, plays("Z"), false);  // Spotify is behind: says nothing about the phone
  assertStanding(Standing::Watched, l, T0 + 20900);
  l.checkDone();
  l.spotifyAnswered(T0 + 23500, plays(" a"), true);
  assertStanding(Standing::Trusted, l, T0 + 23500);
  TEST_ASSERT_EQUAL_UINT32(120000, l.backupMs(T0 + 23500));
  TEST_ASSERT_EQUAL_STRING("agrees", l.why());
}

void test_the_title_alone_agrees() {
  PhoneLink l;
  l.onMessage(T0, playing("Abbey Road", "The Beatles", "Something"), true);
  const SpotifyAnswer a = plays("Abbey Road (Remastered)", "something ");
  TEST_ASSERT_TRUE(l.matches(a));
  TEST_ASSERT_FALSE(l.lateAnswer(T0 + 100, a));
  l.spotifyAnswered(T0 + 4500, a, true);
  assertStanding(Standing::Trusted, l, T0 + 4500);
  TEST_ASSERT_FALSE(l.coverMissing());  // Spotify's cover settles the album
}

void test_missing_names_never_match() {
  PhoneLink l;
  l.onMessage(T0, playing("A", "Artist", ""), true);
  TEST_ASSERT_FALSE(l.matches(plays("B", "")));
  l.onMessage(T0 + 1000, playing("", "Artist", "One"), true);
  TEST_ASSERT_FALSE(l.matches(plays("", "Two")));
  TEST_ASSERT_TRUE(l.matches(plays("", "One")));
}

void test_the_title_does_not_match_on_the_album_just_left() {
  PhoneLink l;
  trust(l, T0, playing("A", "Artist", "Intro"));
  l.onMessage(T1, playing("B", "Artist", "Intro"), true);
  l.pictureTaken(T1 + 500);
  TEST_ASSERT_FALSE(l.matches(plays("a", "Intro")));
  TEST_ASSERT_TRUE(l.matches(plays("B", "Intro")));
  TEST_ASSERT_TRUE(l.matches(plays("B (Deluxe)", "Intro")));
  TEST_ASSERT_TRUE(l.lateAnswer(T1 + 1000, plays("A", "Intro")));  // Spotify is behind: B's picture stays
  l.spotifyAnswered(T1 + 1000, plays("A", "Intro"), false);
  TEST_ASSERT_EQUAL_INT64(T1 + 20500, l.checkDueAtMs(T1 + 1000));
  TEST_ASSERT_FALSE(l.matches(plays("A", "Intro")));  // no time limit
  l.onMessage(T1 + 60000, playing("A", "Artist", "Intro"), true);  // back again: the album's name comes first
  TEST_ASSERT_TRUE(l.matches(plays("A", "Intro")));
}

void test_answer_of_a_parsed_answer() {
  NowPlaying np;
  np.state = PlayState::Paused;
  np.hasCover = true;
  np.title = "Album";
  np.song = "Track";
  np.progressMs = 1;
  np.durationMs = 2;
  const SpotifyAnswer a = answerOf(np);
  TEST_ASSERT_TRUE(a.state == PlayState::Paused);
  TEST_ASSERT_TRUE(a.hasCover);
  TEST_ASSERT_TRUE(a.album == "Album");
  TEST_ASSERT_TRUE(a.song == "Track");
  TEST_ASSERT_EQUAL_INT64(1, a.progressMs);
  TEST_ASSERT_EQUAL_INT64(2, a.durationMs);
}

void test_skips_keep_trust() {
  PhoneLink l;
  trust(l, T0, "A");
  int64_t t = T0 + 30000;
  for (const char* album : {"b", "c", "d", "e", "f"}) {
    TEST_ASSERT_TRUE(l.onMessage(t, playing(album), true));
    assertStanding(Standing::Trusted, l, t);
    l.spotifyAnswered(t + 300, plays("A"), false);  // a check from before the skip
    assertStanding(Standing::Trusted, l, t + 300);
    l.pictureTaken(t + 500);
    t += 3000;
  }
  TEST_ASSERT_TRUE(l.checkStarted(t + 17500));
  l.spotifyAnswered(t + 17500, plays("e"), false);  // Spotify still behind: the re-check decides
  TEST_ASSERT_TRUE(l.checkDone());
  assertStanding(Standing::Trusted, l, t + 17500);
  l.spotifyAnswered(t + 20500, plays("f"), true);
  assertStanding(Standing::Trusted, l, t + 20500);
}

void test_paused_backup_is_30_s() {
  PhoneLink l;
  trust(l, T0, paused("A"));
  assertStanding(Standing::Trusted, l, T0 + TRUST_MS);
  TEST_ASSERT_EQUAL_UINT32(30000, l.backupMs(T0 + TRUST_MS));
  TEST_ASSERT_EQUAL_UINT32(30000, PhoneLink::BACKUP_PAUSED_MS);
  TEST_ASSERT_EQUAL_UINT32(120000, PhoneLink::BACKUP_PLAYING_MS);
  // Playing again: the long backup is back (a new state is a new message, and Spotify's answer must agree).
  l.onMessage(T0 + 50000, playing("A", "Artist", "Song"), true);
  l.spotifyAnswered(T0 + 55000, plays("A", "Song"), true);
  assertStanding(Standing::Trusted, l, T0 + 55000);
  TEST_ASSERT_EQUAL_UINT32(120000, l.backupMs(T0 + 55000));
}

void test_another_device_is_watched() {
  PhoneLink l;
  PhoneMessage m = playing("A");
  m.remote = true;
  trust(l, T0, m);
  assertStanding(Standing::Watched, l, T0 + TRUST_MS);
  TEST_ASSERT_EQUAL_UINT32(0, l.backupMs(T0 + TRUST_MS));
  TEST_ASSERT_EQUAL_STRING("another device", l.why());
  TEST_ASSERT_TRUE(l.readout(T0 + TRUST_MS).remote);
  l.spotifyAnswered(T0 + 36000, plays("A"), true);
  assertStanding(Standing::Watched, l, T0 + 36000);
  l.onMessage(T0 + 40000, playing("A"), true);
  l.spotifyAnswered(T0 + 51000, plays("A"), true);
  assertStanding(Standing::Trusted, l, T0 + 51000);
  TEST_ASSERT_FALSE(l.readout(T0 + 51000).remote);
  l.onMessage(T0 + 60000, m, true);  // moved while trusted: watched at once
  assertStanding(Standing::Watched, l, T0 + 60000);
}

void test_nothing_playing_or_no_cover_is_not_agreement() {
  SpotifyAnswer ad = plays("");
  ad.hasCover = false;
  SpotifyAnswer sameSongNoCover = plays("", "Song");
  sameSongNoCover.hasCover = false;
  for (const SpotifyAnswer& a : {answer(PlayState::Nothing, ""), ad, sameSongNoCover}) {
    PhoneLink l;
    trust(l, T0, "A");
    l.spotifyAnswered(T1, a, false);
    assertStanding(Standing::Watched, l, T1);
    TEST_ASSERT_EQUAL_STRING("play state differs", l.why());
    l.spotifyAnswered(T1 + 15000, plays("A"), true);
    assertStanding(Standing::Trusted, l, T1 + 15000);
  }
  // Also while an album's check is waiting: nothing is playing is not another album, so it is not a late answer.
  PhoneLink l;
  trust(l, T0, "A");
  l.onMessage(T1, playing("B"), true);
  l.spotifyAnswered(T1 + 1000, answer(PlayState::Nothing, ""), false);
  assertStanding(Standing::Watched, l, T1 + 1000);
  TEST_ASSERT_EQUAL_INT64(T1 + 4000, l.checkDueAtMs(T1 + 1000));
}

void test_reset_trust() {
  PhoneLink l;
  PhoneMessage m = playing("A");
  m.leftMs = 100000;
  trust(l, T0, m);
  l.resetTrust();
  assertStanding(Standing::Watched, l, T0 + 30000);
  TEST_ASSERT_FALSE(l.takeMissedEnd(T0 + 105000));
  l.spotifyAnswered(T0 + 106000, plays("A"), true);
  assertStanding(Standing::Trusted, l, T0 + 106000);
  // A missed end is forgotten too.
  m.title = "Next";
  l.onMessage(T0 + 110000, m, true);
  TEST_ASSERT_TRUE(l.takeMissedEnd(T0 + 215000));
  l.resetTrust();
  l.spotifyAnswered(T0 + 216000, plays("A"), true);
  assertStanding(Standing::Trusted, l, T0 + 216000);
  // The phone's end is gone, so Spotify's answers may give one.
  l.spotifyAnswered(T0 + 217000, answer(PlayState::Playing, "A", "Next", 0, 10000), true);
  TEST_ASSERT_TRUE(l.takeMissedEnd(T0 + 232000));
}

void test_leaving_the_link_is_off() {
  for (PhoneState end : {PhoneState::Gone, PhoneState::Stopped}) {
    PhoneLink l;
    PhoneMessage m = playing("A");
    m.leftMs = 100000;
    trust(l, T0, m);
    l.onMessage(T0 + 50000, msg(end, "A"), true);
    assertStanding(Standing::Off, l, T0 + 50000);
    TEST_ASSERT_FALSE(l.takeMissedEnd(T0 + 105000));
    l.spotifyAnswered(T0 + 106000, plays("Z"), true);  // no phone to overrule
    TEST_ASSERT_EQUAL_UINT32(0, l.readout(T0 + 106000).overruled);
    l.onMessage(T0 + 110000, playing("A"), true);
    assertStanding(Standing::Watched, l, T0 + 110000);  // trust is earned afresh
  }
  PhoneLink l;  // 10 quiet minutes, with a missed end and Spotify's contradiction
  PhoneMessage m = playing("A");
  m.leftMs = 100000;
  m.remote = true;
  trust(l, T0, m);
  l.takeMissedEnd(T0 + 105000);
  l.spotifyAnswered(T0 + 120000, plays("Z"), true);
  assertStanding(Standing::Overruled, l, T0 + 599999);
  assertStanding(Standing::Off, l, T0 + 600000);
  TEST_ASSERT_FALSE(l.readout(T0 + 600000).remote);
  l.spotifyAnswered(T0 + 610000, plays("A"), true);  // no link: says nothing about the phone
  TEST_ASSERT_TRUE(l.onMessage(T0 + 700000, playing("B"), true));  // not overruled any more
  assertStanding(Standing::Watched, l, T0 + 700000);
  l.spotifyAnswered(T0 + 704000, plays("B"), true);
  assertStanding(Standing::Trusted, l, T0 + 704000);
}

// ---- the song-end watch ----

void test_missed_song_end() {
  PhoneLink l;
  PhoneMessage m = playing("A", "Artist", "One");
  m.leftMs = 100000;
  trust(l, T0, m);
  TEST_ASSERT_FALSE(l.takeMissedEnd(T0 + 104999));
  TEST_ASSERT_TRUE(l.takeMissedEnd(T0 + 105000));
  TEST_ASSERT_FALSE(l.takeMissedEnd(T0 + 105001));  // once
  assertStanding(Standing::Watched, l, T0 + 105001);
  TEST_ASSERT_EQUAL_STRING("song end missed", l.why());
  l.spotifyAnswered(T0 + 106000, plays("A", "Two"), true);
  assertStanding(Standing::Watched, l, T0 + 106000);  // agreeing is not enough: the phone is silent
  l.onMessage(T0 + 106500, m, true);  // old news again
  assertStanding(Standing::Watched, l, T0 + 106500);
  TEST_ASSERT_FALSE(l.takeMissedEnd(T0 + 300000));
  l.onMessage(T0 + 307000, playing("A", "Artist", "Two"), true);
  l.spotifyAnswered(T0 + 308000, plays("A", "Two"), true);
  assertStanding(Standing::Trusted, l, T0 + 308000);
  TEST_ASSERT_EQUAL_UINT32(1, l.readout(T0 + 308000).missedEnds);
}

void test_a_song_end_missed_while_watched_asks_for_no_check() {
  PhoneLink l;
  PhoneMessage m = playing("A");
  m.leftMs = 0;  // delivered after its song had ended
  l.onMessage(T0, m, true);
  TEST_ASSERT_FALSE(l.takeMissedEnd(T0 + 5000));
  l.spotifyAnswered(T0 + 6000, plays("A"), true);
  assertStanding(Standing::Watched, l, T0 + 6000);  // but it was missed all the same
  TEST_ASSERT_EQUAL_UINT32(1, l.readout(T0 + 6000).missedEnds);
}

// The phone is trusted and tells of B when B's song is over; at T1 + 5000 the end counts as missed.
void missTheEndOfALateMessage(PhoneLink& l) {
  trust(l, T0, "A");
  PhoneMessage late = playing("B");
  late.leftMs = 0;
  l.onMessage(T1, late, true);
  l.pictureTaken(T1 + 500);
  TEST_ASSERT_EQUAL_INT64(T1 + 20500, l.checkDueAtMs(T1 + 500));
  TEST_ASSERT_TRUE(l.takeMissedEnd(T1 + 5000));
}

void test_a_missed_song_end_replaces_the_albums_waiting_check() {
  PhoneLink l;
  missTheEndOfALateMessage(l);
  TEST_ASSERT_EQUAL_INT64(-1, l.checkDueAtMs(T1 + 5000));
  TEST_ASSERT_FALSE(l.checkStarted(T1 + 5000));
  TEST_ASSERT_FALSE(l.lateAnswer(T1 + 5300, plays("C")));  // Spotify has moved on: shown at once
  l.spotifyAnswered(T1 + 5300, plays("C"), true);
  assertStanding(Standing::Overruled, l, T1 + 5300);

  PhoneLink b;  // Spotify is behind: the album just left stays hidden
  missTheEndOfALateMessage(b);
  TEST_ASSERT_TRUE(b.lateAnswer(T1 + 5300, plays("A")));
  b.spotifyAnswered(T1 + 5300, plays("A"), false);
  assertStanding(Standing::Watched, b, T1 + 5300);
}

void test_a_missed_song_end_drops_the_check_whatever_the_standing_but_not_one_under_way() {
  PhoneMessage late = playing("A");
  late.leftMs = 0;
  PhoneLink l;
  l.onMessage(T0, late, true);  // watched
  l.pictureTaken(T0 + 500);
  TEST_ASSERT_FALSE(l.takeMissedEnd(T0 + 5000));
  TEST_ASSERT_EQUAL_INT64(-1, l.checkDueAtMs(T0 + 5000));

  PhoneLink u;
  u.onMessage(T0, late, true);
  TEST_ASSERT_TRUE(u.checkStarted(T0 + 4900));
  u.takeMissedEnd(T0 + 5000);
  TEST_ASSERT_TRUE(u.lateAnswer(T0 + 5300, plays("Z")));
  TEST_ASSERT_TRUE(u.checkDone());
}

void test_a_picture_after_a_missed_song_end_hides_no_answers() {
  PhoneLink l;
  PhoneMessage late = playing("B");
  late.leftMs = 0;
  trust(l, T0, "A");
  l.onMessage(T1, late, true);
  l.takeMissedEnd(T1 + 5000);
  TEST_ASSERT_TRUE(l.onMessage(T1 + 5100, late, true));  // the app's follow-up brings the picture only now
  l.pictureTaken(T1 + 6000);
  TEST_ASSERT_EQUAL_INT64(-1, l.checkDueAtMs(T1 + 6000));  // the full schedule confirms it
  TEST_ASSERT_FALSE(l.lateAnswer(T1 + 8300, plays("C")));
}

void test_song_end_from_spotify_when_the_phone_gives_none() {
  PhoneLink l;
  trust(l, T0, playing("A", "Artist", "One"));
  TEST_ASSERT_FALSE(l.takeMissedEnd(T0 + 90000));  // no end known
  l.spotifyAnswered(T1, answer(PlayState::Playing, "A", "one", 60000, 100000), true);
  TEST_ASSERT_FALSE(l.takeMissedEnd(T1 + 44999));
  TEST_ASSERT_TRUE(l.takeMissedEnd(T1 + 45000));
  // Spotify is still on the old song: the same end is not missed twice.
  l.spotifyAnswered(T1 + 46000, answer(PlayState::Playing, "A", "One", 99000, 100000), true);
  l.takeMissedEnd(T1 + 60000);
  TEST_ASSERT_EQUAL_UINT32(1, l.readout(T1 + 60000).missedEnds);
}

void test_spotify_never_moves_the_phones_song_end() {
  PhoneLink l;
  PhoneMessage m = playing("A");
  m.leftMs = 100000;
  trust(l, T0, m);
  l.spotifyAnswered(T0 + 30000, answer(PlayState::Playing, "A", "Song", 0, 500000), true);
  TEST_ASSERT_TRUE(l.takeMissedEnd(T0 + 105000));
}

void test_answers_that_tell_no_song_end() {
  const SpotifyAnswer useless[] = {
      answer(PlayState::Playing, "A", "Other", 90000, 100000),   // another song of the album: Spotify is behind
      answer(PlayState::Playing, "A", "", 90000, 100000),        // no song name
      answer(PlayState::Playing, "A", "Song", 100001, 100000),   // beyond the end
      answer(PlayState::Playing, "A", "Song", -1, 100000),       // not given
      answer(PlayState::Paused, "A", "Song", 90000, 100000),     // does not agree
      answer(PlayState::Playing, "Z", "Other", 90000, 100000)};  // nor does this
  for (const SpotifyAnswer& a : useless) {
    PhoneLink l;
    trust(l, T0, "A");
    l.spotifyAnswered(T1, a, true);
    l.takeMissedEnd(T1 + 200000);
    TEST_ASSERT_EQUAL_UINT32(0, l.readout(T1 + 200000).missedEnds);
  }
  PhoneLink l;  // both paused: the song will not end
  trust(l, T0, paused("A"));
  l.spotifyAnswered(T1, answer(PlayState::Paused, "A", "Song", 90000, 100000), true);
  TEST_ASSERT_FALSE(l.takeMissedEnd(T1 + 200000));
}

void test_pause_and_the_next_song_clear_the_song_end() {
  PhoneMessage m = playing("A", "Artist", "One");
  m.leftMs = 100000;
  PhoneLink l;
  trust(l, T0, m);
  PhoneMessage p = paused("A", "Artist", "One");
  p.leftMs = 50000;  // means nothing while paused
  l.onMessage(T0 + 50000, p, true);
  TEST_ASSERT_FALSE(l.takeMissedEnd(T0 + 105000));
  PhoneLink n;
  trust(n, T0, m);
  m.title = "Two";
  m.leftMs = 200000;
  n.onMessage(T0 + 99000, m, true);
  TEST_ASSERT_FALSE(n.takeMissedEnd(T0 + 303999));
  TEST_ASSERT_TRUE(n.takeMissedEnd(T0 + 304000));
}

void test_a_repeat_does_not_move_the_song_end() {
  PhoneLink l;
  PhoneMessage m = playing("A");
  m.leftMs = 100000;
  trust(l, T0, m);
  l.onMessage(T0 + 90000, m, true);
  TEST_ASSERT_TRUE(l.takeMissedEnd(T0 + 105000));
}

// ---- paused ----

void test_pause_check_after_5_s() {
  PhoneLink l;
  trust(l, T0, "A");
  l.onMessage(T1, paused("A"), true);
  assertStanding(Standing::Trusted, l, T1);
  TEST_ASSERT_EQUAL_INT64(T1 + 5000, l.checkDueAtMs(T1));
  l.onMessage(T1 + 3000, paused("A"), true);  // a repeat does not move it
  TEST_ASSERT_EQUAL_INT64(T1 + 5000, l.checkDueAtMs(T1 + 3000));
  TEST_ASSERT_TRUE(l.checkStarted(T1 + 5000));
  l.spotifyAnswered(T1 + 5400, plays("A"), true);  // the music moved to another device
  TEST_ASSERT_TRUE(l.checkDone());
  assertStanding(Standing::Watched, l, T1 + 5400);
  TEST_ASSERT_EQUAL_INT64(-1, l.checkDueAtMs(T1 + 6000));

  PhoneLink p;  // play again before it went out: no check
  trust(p, T0, "A");
  p.onMessage(T1, paused("A"), true);
  p.onMessage(T1 + 4000, playing("A"), true);
  TEST_ASSERT_EQUAL_INT64(-1, p.checkDueAtMs(T1 + 4000));
  assertStanding(Standing::Trusted, p, T1 + 4000);
  p.onMessage(T1 + 6000, paused("A"), true);  // and the next pause gets its own
  TEST_ASSERT_EQUAL_INT64(T1 + 11000, p.checkDueAtMs(T1 + 6000));
}

void test_an_earlier_answer_does_for_the_pause_check_only_when_it_agrees() {
  PhoneLink l;
  trust(l, T0, "A");
  l.onMessage(T1, paused("A"), true);
  l.spotifyAnswered(T1 + 200, plays("A"), true);  // asked before the pause
  TEST_ASSERT_EQUAL_INT64(T1 + 5000, l.checkDueAtMs(T1 + 200));
  l.spotifyAnswered(T1 + 2000, answer(PlayState::Paused, "A"), true);
  TEST_ASSERT_EQUAL_INT64(-1, l.checkDueAtMs(T1 + 2000));
  assertStanding(Standing::Trusted, l, T1 + 2000);
}

void test_pause_with_a_new_album_keeps_the_albums_check() {
  PhoneLink l;
  trust(l, T0, "A");
  TEST_ASSERT_TRUE(l.onMessage(T1, paused("B"), true));
  TEST_ASSERT_EQUAL_INT64(T1 + 4000, l.checkDueAtMs(T1));
  l.pictureTaken(T1 + 500);
  TEST_ASSERT_EQUAL_INT64(T1 + 20500, l.checkDueAtMs(T1 + 500));
  l.onMessage(T1 + 1000, playing("B"), true);  // the play does not touch it
  TEST_ASSERT_EQUAL_INT64(T1 + 20500, l.checkDueAtMs(T1 + 1000));

  PhoneLink n;  // a new album right after a pause: its check is not a pause check
  trust(n, T0, "A");
  n.onMessage(T1, paused("A"), true);
  n.onMessage(T1 + 1000, playing("B"), true);
  n.onMessage(T1 + 2000, playing("B", "Artist", "Next"), true);
  TEST_ASSERT_EQUAL_INT64(T1 + 5000, n.checkDueAtMs(T1 + 2000));
}

void test_a_pause_brings_the_albums_waiting_check_forward() {
  PhoneLink l;
  trust(l, T0, "A");
  l.onMessage(T1, playing("B"), true);
  l.pictureTaken(T1 + 1000);
  l.onMessage(T1 + 2000, paused("B"), true);
  TEST_ASSERT_EQUAL_INT64(T1 + 7000, l.checkDueAtMs(T1 + 2000));
  l.onMessage(T1 + 3000, paused("B"), true);  // a repeat does not move it
  TEST_ASSERT_EQUAL_INT64(T1 + 7000, l.checkDueAtMs(T1 + 3000));
  l.onMessage(T1 + 4000, playing("B"), true);  // still the album's check: the play does not cancel it
  TEST_ASSERT_EQUAL_INT64(T1 + 7000, l.checkDueAtMs(T1 + 4000));
  l.onMessage(T1 + 5000, paused("B"), true);  // nor does the next pause put it off
  TEST_ASSERT_EQUAL_INT64(T1 + 7000, l.checkDueAtMs(T1 + 5000));
  TEST_ASSERT_TRUE(l.checkStarted(T1 + 7000));
  l.onMessage(T1 + 7100, playing("B"), true);
  l.onMessage(T1 + 7200, paused("B"), true);  // under way: left alone
  TEST_ASSERT_EQUAL_INT64(-1, l.checkDueAtMs(T1 + 7200));
  TEST_ASSERT_TRUE(l.checkDone());

  PhoneLink soon;  // no picture yet: the check is due sooner than the pause would have it
  soon.onMessage(T0, playing("B"), true);
  soon.onMessage(T0 + 1000, paused("B"), true);
  TEST_ASSERT_EQUAL_INT64(T0 + 4000, soon.checkDueAtMs(T0 + 1000));
}

void test_a_picture_after_a_pause_keeps_the_pauses_time() {
  PhoneLink l;
  l.onMessage(T0, playing("B"), true);
  l.onMessage(T0 + 2000, paused("B"), true);
  TEST_ASSERT_EQUAL_INT64(T0 + 4000, l.checkDueAtMs(T0 + 2000));
  l.onMessage(T0 + 2500, paused("B"), true);  // a repeat changes nothing
  l.pictureTaken(T0 + 3000);
  TEST_ASSERT_EQUAL_INT64(T0 + 7000, l.checkDueAtMs(T0 + 3000));

  PhoneLink again;  // playing again: nothing to look for before the confirming time
  again.onMessage(T0, playing("B"), true);
  again.onMessage(T0 + 1000, paused("B"), true);
  again.onMessage(T0 + 2000, playing("B"), true);
  again.pictureTaken(T0 + 3000);
  TEST_ASSERT_EQUAL_INT64(T0 + 23000, again.checkDueAtMs(T0 + 3000));

  PhoneLink ended;  // the link ended after the pause
  ended.onMessage(T0, playing("B"), true);
  ended.onMessage(T0 + 1000, paused("B"), true);
  ended.onMessage(T0 + 2000, msg(PhoneState::Gone, "B"), true);
  ended.onMessage(T0 + 3000, paused("B"), true);  // a new link: the pause comes with the album
  ended.pictureTaken(T0 + 4000);
  TEST_ASSERT_EQUAL_INT64(T0 + 24000, ended.checkDueAtMs(T0 + 4000));

  PhoneLink early;  // a check before the pause's time does not do for it: Spotify may still be behind
  early.onMessage(T0, playing("B"), true);
  early.onMessage(T0 + 3000, paused("B"), true);
  TEST_ASSERT_TRUE(early.checkStarted(T0 + 4000));
  early.pictureTaken(T0 + 4500);
  TEST_ASSERT_EQUAL_INT64(T0 + 8000, early.checkDueAtMs(T0 + 4500));
  TEST_ASSERT_TRUE(early.checkStarted(T0 + 8000));

  PhoneLink checked;  // one at its time does
  checked.onMessage(T0, playing("B"), true);
  checked.checkStarted(T0 + 4000);
  checked.checkDone();
  checked.onMessage(T0 + 5000, paused("B"), true);
  TEST_ASSERT_TRUE(checked.checkStarted(T0 + 10000));
  checked.pictureTaken(T0 + 10200);
  TEST_ASSERT_EQUAL_INT64(T0 + 30200, checked.checkDueAtMs(T0 + 10200));

  PhoneLink late;  // the limits let none out by then: due at once
  late.onMessage(T0, playing("B"), true);
  late.onMessage(T0 + 1000, paused("B"), true);
  late.pictureTaken(T0 + 9000);
  TEST_ASSERT_EQUAL_INT64(T0 + 6000, late.checkDueAtMs(T0 + 9000));
}

void test_a_picture_taken_during_a_pause_check_makes_it_the_albums() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  l.checkStarted(T0 + 4000);
  l.spotifyAnswered(T0 + 4300, plays("Z"), false);
  l.checkDone();
  TEST_ASSERT_TRUE(l.onMessage(T0 + 5000, paused("A"), true));
  TEST_ASSERT_EQUAL_INT64(T0 + 10000, l.checkDueAtMs(T0 + 5000));
  l.pictureTaken(T0 + 5500);
  TEST_ASSERT_EQUAL_INT64(T0 + 10000, l.checkDueAtMs(T0 + 5500));
  l.onMessage(T0 + 7000, playing("A"), true);  // empties a pause check, not this one
  TEST_ASSERT_EQUAL_INT64(T0 + 10000, l.checkDueAtMs(T0 + 7000));
}

// ---- overruled ----

void test_another_album_overrules_after_the_recheck() {
  PhoneLink l;
  trust(l, T0, "A");
  l.onMessage(T1, playing("B"), true);
  l.pictureTaken(T1 + 500);
  l.checkStarted(T1 + 20500);
  TEST_ASSERT_TRUE(l.lateAnswer(T1 + 21000, plays("Z")));
  l.spotifyAnswered(T1 + 21000, plays("Z"), false);
  l.checkDone();
  assertStanding(Standing::Trusted, l, T1 + 21000);
  TEST_ASSERT_FALSE(l.lateAnswer(T1 + 23500, plays("Z")));  // the re-check
  l.spotifyAnswered(T1 + 23500, plays("Z"), true);
  assertStanding(Standing::Overruled, l, T1 + 23500);
  TEST_ASSERT_EQUAL_UINT32(0, l.backupMs(T1 + 23500));
  TEST_ASSERT_EQUAL_STRING("another album", l.why());
  l.spotifyAnswered(T1 + 38500, plays("Y"), true);  // the display follows Spotify; still the same episode
  assertStanding(Standing::Overruled, l, T1 + 38500);
  TEST_ASSERT_EQUAL_UINT32(1, l.readout(T1 + 38500).overruled);
}

void test_while_overruled_spotify_comes_first() {
  PhoneLink l;
  overrule(l);
  assertStanding(Standing::Overruled, l, T1);
  const int64_t t = T1 + 10000;
  TEST_ASSERT_FALSE(l.onMessage(t, playing("B"), true));
  TEST_ASSERT_EQUAL_INT64(t + 2000, l.checkDueAtMs(t));
  TEST_ASSERT_FALSE(l.onMessage(t + 1000, playing("C"), true));  // a burst gets one check
  TEST_ASSERT_EQUAL_INT64(t + 3000, l.checkDueAtMs(t + 1000));
  TEST_ASSERT_FALSE(l.onMessage(t + 1500, playing("C", "Artist", "2"), true));  // also the same album's next song
  TEST_ASSERT_EQUAL_INT64(t + 3500, l.checkDueAtMs(t + 1500));
  TEST_ASSERT_FALSE(l.onMessage(t + 2500, playing("C", "Artist", "2"), true));  // a repeat: no picture, nothing moves
  TEST_ASSERT_EQUAL_INT64(t + 3500, l.checkDueAtMs(t + 2500));
  TEST_ASSERT_FALSE(l.pictureWanted("C", "Artist"));
  TEST_ASSERT_FALSE(l.coverMissing());  // so this check goes out only while the limits allow extras
  TEST_ASSERT_TRUE(l.checkStarted(t + 3500));
  for (const char* album : {"Hub", "Old", "B", "Z"}) TEST_ASSERT_FALSE(l.lateAnswer(t + 3600, plays(album)));
  l.spotifyAnswered(t + 3700, plays("Hub"), true);  // Spotify behind: C is not contradicted before the re-check
  TEST_ASSERT_TRUE(l.checkDone());
  assertStanding(Standing::Overruled, l, t + 3700);
  l.spotifyAnswered(t + 6500, plays("C"), true);
  assertStanding(Standing::Trusted, l, t + 6500);
  TEST_ASSERT_EQUAL_UINT32(1, l.readout(t + 6500).overruled);
  TEST_ASSERT_TRUE(l.onMessage(t + 20000, playing("D"), true));  // the phone comes first again
}

void test_an_overruled_phone_on_another_device_becomes_watched() {
  PhoneLink l;
  overrule(l);
  PhoneMessage m = playing("B");
  m.remote = true;
  l.onMessage(T1 + 1000, m, true);
  l.spotifyAnswered(T1 + 3500, plays("B"), true);
  assertStanding(Standing::Watched, l, T1 + 3500);
}

void test_a_contradicted_message_never_gets_its_picture() {
  PhoneLink l;
  overrule(l);
  const PhoneMessage old = playing("Old");
  TEST_ASSERT_FALSE(l.onMessage(T1 + 1000, old, true));
  l.spotifyFailed();
  assertStanding(Standing::Overruled, l, T1 + 1500);
  TEST_ASSERT_FALSE(l.onMessage(T1 + 2000, old, true));
  TEST_ASSERT_FALSE(l.onMessage(T1 + 3000, old, false));
  assertStanding(Standing::Overruled, l, T1 + 3000);
  l.spotifyAnswered(T1 + 4000, answer(PlayState::Nothing, ""), false);
  TEST_ASSERT_FALSE(l.onMessage(T1 + 5000, old, true));
  l.resetTrust();  // the display could not check for a while
  TEST_ASSERT_FALSE(l.onMessage(T1 + 6000, old, false));
  TEST_ASSERT_FALSE(l.pictureWanted("Old", "Artist"));
  TEST_ASSERT_FALSE(l.coverMissing());
  // A new message may ask again, also for the same album: its cover is not on the panel.
  TEST_ASSERT_TRUE(l.onMessage(T1 + 7000, playing("Old", "Artist", "Next"), true));
}

void test_contradicted_after_a_new_message_and_its_recheck() {
  PhoneLink l;
  overrule(l);
  l.onMessage(T1 + 10000, playing("B"), true);
  l.checkStarted(T1 + 12000);
  l.spotifyAnswered(T1 + 12300, plays("Hub"), true);
  l.checkDone();
  l.spotifyAnswered(T1 + 15300, plays("Hub"), true);
  l.spotifyFailed();
  assertStanding(Standing::Overruled, l, T1 + 16000);
  TEST_ASSERT_FALSE(l.onMessage(T1 + 17000, playing("B"), false));
  l.resetTrust();
  TEST_ASSERT_FALSE(l.coverMissing());  // nothing is wanted for it

  PhoneLink f;  // the re-check fails: Spotify was perhaps only behind, so the phone's picture is asked for
  overrule(f);
  f.onMessage(T1 + 10000, playing("B"), true);
  f.checkStarted(T1 + 12000);
  f.spotifyAnswered(T1 + 12300, plays("Hub"), true);
  f.checkDone();
  f.spotifyFailed();
  assertStanding(Standing::Watched, f, T1 + 16000);
  TEST_ASSERT_TRUE(f.onMessage(T1 + 17000, playing("B"), false));
}

void test_a_picture_of_a_contradicted_message_that_fails_is_not_asked_for_again() {
  PhoneLink l;
  overrule(l);
  l.resetTrust();
  l.pictureFailed(T1 + 1000, phoneCoverId("Old", "Artist"));
  TEST_ASSERT_FALSE(l.coverMissing());
  TEST_ASSERT_FALSE(l.onMessage(T1 + 2000, playing("Old"), true));
}

void test_a_contradicted_album_that_spotify_has_shown_since_needs_nothing() {
  PhoneLink l;
  overrule(l);
  l.spotifyAnswered(T1 + 15000, plays("Old"), true);
  assertStanding(Standing::Trusted, l, T1 + 15000);
  l.spotifyAnswered(T1 + 18000, answer(PlayState::Nothing, ""), false);  // an ad: the cover stays on the panel
  TEST_ASSERT_FALSE(l.onMessage(T1 + 20000, playing("Old", "Artist", "Next"), true));
  TEST_ASSERT_EQUAL_INT64(-1, l.checkDueAtMs(T1 + 20000));
}

void test_agreement_after_a_contradiction_without_its_cover_asks_the_phone() {
  PhoneLink l;
  overrule(l);
  TEST_ASSERT_FALSE(l.onMessage(T1 + 1000, playing("Old"), true));
  l.spotifyAnswered(T1 + 15000, plays("Old"), false);  // agrees, but its cover did not download: "Hub" is still up
  assertStanding(Standing::Trusted, l, T1 + 15000);
  TEST_ASSERT_TRUE(l.coverMissing());
  TEST_ASSERT_TRUE(l.onMessage(T1 + 16000, playing("Old"), true));  // no longer contradicted
  l.spotifyAnswered(T1 + 30000, plays("Hub"), true);  // contradicted once more
  TEST_ASSERT_FALSE(l.coverMissing());
  TEST_ASSERT_FALSE(l.onMessage(T1 + 31000, playing("Old"), true));
}

void test_overruled_and_spotify_cannot_be_asked() {
  PhoneLink l;
  overrule(l);
  TEST_ASSERT_TRUE(l.onMessage(T1 + 1000, playing("Old", "Artist", "Next"), false));  // the same album even
  assertStanding(Standing::Watched, l, T1 + 1000);
  TEST_ASSERT_TRUE(l.pictureWanted("Old", "Artist"));
  TEST_ASSERT_EQUAL_INT64(T1 + 5000, l.checkDueAtMs(T1 + 1000));

  PhoneLink f;  // its check fails
  overrule(f);
  TEST_ASSERT_FALSE(f.onMessage(T1 + 1000, playing("B"), true));
  f.checkStarted(T1 + 3000);
  f.spotifyFailed();
  assertStanding(Standing::Watched, f, T1 + 3500);
  TEST_ASSERT_TRUE(f.coverMissing());
  TEST_ASSERT_TRUE(f.onMessage(T1 + 6000, playing("B"), true));

  PhoneLink g;  // a hold begins before its check went out
  overrule(g);
  TEST_ASSERT_FALSE(g.onMessage(T1 + 1000, playing("B"), true));
  TEST_ASSERT_TRUE(g.onMessage(T1 + 6000, playing("B"), false));
  assertStanding(Standing::Watched, g, T1 + 6000);
}

void test_a_failed_check_changes_nothing_otherwise() {
  PhoneLink l;
  trust(l, T0, "A");
  l.spotifyFailed();
  assertStanding(Standing::Trusted, l, T1);
  TEST_ASSERT_FALSE(l.coverMissing());
}

void test_a_recheck_that_finds_the_album_left_makes_it_watched() {
  PhoneLink l;
  trust(l, T0, "A");
  l.onMessage(T1, playing("B"), true);
  l.pictureTaken(T1 + 500);
  l.checkStarted(T1 + 20500);
  l.spotifyAnswered(T1 + 21000, plays("A"), false);
  l.checkDone();
  assertStanding(Standing::Trusted, l, T1 + 21000);
  TEST_ASSERT_TRUE(l.lateAnswer(T1 + 24000, plays("A")));
  l.spotifyAnswered(T1 + 24000, plays("A"), false);
  assertStanding(Standing::Watched, l, T1 + 24000);
  TEST_ASSERT_EQUAL_UINT32(0, l.readout(T1 + 24000).overruled);
  l.spotifyAnswered(T1 + 45000, plays("A"), true);  // a real skip back on another device
  assertStanding(Standing::Overruled, l, T1 + 45000);
}

void test_only_the_album_just_left_is_hidden() {
  PhoneLink l;
  trust(l, T0, "A");
  l.onMessage(T0 + 30000, playing("B"), true);
  l.spotifyAnswered(T0 + 34000, plays("B"), true);
  l.spotifyAnswered(T1, plays("A"), true);  // skipped back on the hub
  assertStanding(Standing::Overruled, l, T1);
  l.onMessage(T1 + 1000, playing("B", "Artist", "Next"), false);  // B again: A was not left just now
  l.checkStarted(T1 + 5000);
  l.checkDone();
  TEST_ASSERT_FALSE(l.lateAnswer(T1 + 8000, plays("A")));
}

// ---- the re-check ----

void test_recheck_when_the_phones_check_finds_another_album() {
  PhoneRecheck r;
  r.asked();
  TEST_ASSERT_TRUE(r.pending());
  // The check went out at T0 and found another album: one re-check 3 s after that request.
  TEST_ASSERT_EQUAL_INT64(T0 + 3000, r.afterCheck(T0, true, false, 0, T0, 0));
  TEST_ASSERT_FALSE(r.pending());
  // The re-check itself finds another album again: no second re-check.
  TEST_ASSERT_EQUAL_INT64(-1, r.afterCheck(T0 + 3000, true, false, 0, T0 + 3000, 0));
}

void test_no_recheck_when_the_answer_is_the_phones_album_or_not_asked() {
  PhoneRecheck r;
  TEST_ASSERT_EQUAL_INT64(-1, r.afterCheck(T0, true, false, 0, T0, 0));  // not the phone's check
  r.asked();
  TEST_ASSERT_EQUAL_INT64(-1, r.afterCheck(T0, true, true, 0, T0, 0));  // the phone's album
  TEST_ASSERT_EQUAL_INT64(-1, r.afterCheck(T0, true, false, 0, T0, 0));  // used up
  r.asked();
  TEST_ASSERT_EQUAL_INT64(-1, r.afterCheck(T0, false, false, 0, T0, 0));  // no answer (error, hold, upload)
  TEST_ASSERT_EQUAL_INT64(-1, r.afterCheck(T0, true, false, 0, T0, 0));
}

void test_recheck_respects_hold_and_floor() {
  PhoneRecheck r;
  r.asked();
  TEST_ASSERT_EQUAL_INT64(-1, r.afterCheck(T0, true, false, 30000, T0, 60000));  // never during a hold
  r.asked();
  // One check a minute (slow, capped, after a hold): the re-check waits for the floor, never sooner.
  TEST_ASSERT_EQUAL_INT64(T0 + 60000, r.afterCheck(T0, true, false, 0, T0, 60000));
  r.asked();
  // A recently-played request after the check counts for the floor.
  TEST_ASSERT_EQUAL_INT64(T0 + 500 + 30000, r.afterCheck(T0, true, false, 0, T0 + 500, 30000));
}

// saysPlaying: for the clock when nothing is playing.
void test_says_playing_follows_the_last_message() {
  PhoneLink l;
  TEST_ASSERT_FALSE(l.saysPlaying(T0));
  trust(l, T0, "A");
  const int64_t t = T0 + 30000;
  TEST_ASSERT_TRUE(l.saysPlaying(t));
  l.onMessage(t, paused("A"), true);
  TEST_ASSERT_FALSE(l.saysPlaying(t));
  l.onMessage(t + 1000, playing("A"), true);
  TEST_ASSERT_TRUE(l.saysPlaying(t + 1000));
  TEST_ASSERT_TRUE(l.saysPlaying(t + 1000 + PhoneLink::LIVE_MS - 1));
  TEST_ASSERT_FALSE(l.saysPlaying(t + 1000 + PhoneLink::LIVE_MS));  // no word for 10 minutes
  l.onMessage(t + 2000, msg(PhoneState::Stopped, "A"), true);
  TEST_ASSERT_FALSE(l.saysPlaying(t + 2000));
}

void test_says_playing_counts_another_device() {
  PhoneLink l;
  PhoneMessage m = playing("A");
  m.remote = true;
  l.onMessage(T0, m, true);
  l.pictureTaken(T0 + 500);
  TEST_ASSERT_TRUE(l.saysPlaying(T0 + 500));
}

void test_says_playing_not_while_overruled() {
  PhoneLink l;
  trust(l, T0, "Old");
  l.spotifyAnswered(T1, plays("Hub"), true);
  TEST_ASSERT_TRUE(l.standing(T1) == Standing::Overruled);
  TEST_ASSERT_FALSE(l.saysPlaying(T1));
}

// A new album: not before its cover can be shown, so the old cover does not flash up, but no longer than that.
void test_says_playing_waits_for_the_new_albums_picture() {
  PhoneLink l;
  TEST_ASSERT_TRUE(l.onMessage(T0, playing("A"), true));
  TEST_ASSERT_FALSE(l.saysPlaying(T0));
  TEST_ASSERT_FALSE(l.saysPlaying(T0 + PhoneLink::NO_PICTURE_MS - 1));
  TEST_ASSERT_TRUE(l.saysPlaying(T0 + PhoneLink::NO_PICTURE_MS));
  l.onMessage(T0 + 60000, playing("B"), true);
  TEST_ASSERT_FALSE(l.saysPlaying(T0 + 60000));
  l.pictureTaken(T0 + 60300);
  TEST_ASSERT_TRUE(l.saysPlaying(T0 + 60300));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_parse_message);
  RUN_TEST(test_parse_remote_and_left);
  RUN_TEST(test_normalize_and_id);
  RUN_TEST(test_every_new_album_is_asked_of_the_phone);
  RUN_TEST(test_the_same_album_is_asked_for_until_its_picture_came);
  RUN_TEST(test_a_repeated_message_does_not_renew_the_link);
  RUN_TEST(test_only_remote_changed_is_a_new_message);
  RUN_TEST(test_a_message_after_the_end_is_always_new);
  RUN_TEST(test_state_change_alone_asks_for_no_picture_but_renews_the_link);
  RUN_TEST(test_live_window_lapses_after_10_min);
  RUN_TEST(test_stopped_and_gone_end_the_link);
  RUN_TEST(test_picture_for_an_old_album_is_refused);
  RUN_TEST(test_an_album_first_seen_with_the_panel_off_is_asked_for_later);
  RUN_TEST(test_a_picture_that_could_not_be_shown_is_asked_for_again);
  RUN_TEST(test_spotify_is_asked_after_4_s_without_a_picture);
  RUN_TEST(test_spotify_confirms_20_s_after_the_picture);
  RUN_TEST(test_a_burst_of_skips_gets_one_check);
  RUN_TEST(test_a_check_that_got_no_answer_goes_out_again);
  RUN_TEST(test_a_check_under_way_does_not_count_for_the_next_album);
  RUN_TEST(test_a_picture_after_the_check_gets_its_own_confirmation);
  RUN_TEST(test_no_check_due_once_the_link_lapsed);
  RUN_TEST(test_the_first_answer_for_another_album_is_not_shown_the_second_is);
  RUN_TEST(test_spotifys_cover_settles_the_phones_album_only);
  RUN_TEST(test_a_recheck_that_still_finds_the_album_just_left_is_not_shown);
  RUN_TEST(test_an_album_whose_original_is_on_the_panel_needs_no_picture);
  RUN_TEST(test_a_cover_whose_artist_is_not_known_does_not_count);
  RUN_TEST(test_an_answer_not_on_the_panel_is_not_remembered_as_shown);
  RUN_TEST(test_readout);
  RUN_TEST(test_a_new_link_is_watched_until_spotify_agrees);
  RUN_TEST(test_the_title_alone_agrees);
  RUN_TEST(test_missing_names_never_match);
  RUN_TEST(test_the_title_does_not_match_on_the_album_just_left);
  RUN_TEST(test_answer_of_a_parsed_answer);
  RUN_TEST(test_skips_keep_trust);
  RUN_TEST(test_paused_backup_is_30_s);
  RUN_TEST(test_another_device_is_watched);
  RUN_TEST(test_nothing_playing_or_no_cover_is_not_agreement);
  RUN_TEST(test_reset_trust);
  RUN_TEST(test_leaving_the_link_is_off);
  RUN_TEST(test_missed_song_end);
  RUN_TEST(test_a_song_end_missed_while_watched_asks_for_no_check);
  RUN_TEST(test_a_missed_song_end_replaces_the_albums_waiting_check);
  RUN_TEST(test_a_missed_song_end_drops_the_check_whatever_the_standing_but_not_one_under_way);
  RUN_TEST(test_a_picture_after_a_missed_song_end_hides_no_answers);
  RUN_TEST(test_song_end_from_spotify_when_the_phone_gives_none);
  RUN_TEST(test_spotify_never_moves_the_phones_song_end);
  RUN_TEST(test_answers_that_tell_no_song_end);
  RUN_TEST(test_pause_and_the_next_song_clear_the_song_end);
  RUN_TEST(test_a_repeat_does_not_move_the_song_end);
  RUN_TEST(test_pause_check_after_5_s);
  RUN_TEST(test_an_earlier_answer_does_for_the_pause_check_only_when_it_agrees);
  RUN_TEST(test_pause_with_a_new_album_keeps_the_albums_check);
  RUN_TEST(test_a_pause_brings_the_albums_waiting_check_forward);
  RUN_TEST(test_a_picture_after_a_pause_keeps_the_pauses_time);
  RUN_TEST(test_a_picture_taken_during_a_pause_check_makes_it_the_albums);
  RUN_TEST(test_another_album_overrules_after_the_recheck);
  RUN_TEST(test_while_overruled_spotify_comes_first);
  RUN_TEST(test_an_overruled_phone_on_another_device_becomes_watched);
  RUN_TEST(test_a_contradicted_message_never_gets_its_picture);
  RUN_TEST(test_contradicted_after_a_new_message_and_its_recheck);
  RUN_TEST(test_a_picture_of_a_contradicted_message_that_fails_is_not_asked_for_again);
  RUN_TEST(test_a_contradicted_album_that_spotify_has_shown_since_needs_nothing);
  RUN_TEST(test_agreement_after_a_contradiction_without_its_cover_asks_the_phone);
  RUN_TEST(test_overruled_and_spotify_cannot_be_asked);
  RUN_TEST(test_a_failed_check_changes_nothing_otherwise);
  RUN_TEST(test_a_recheck_that_finds_the_album_left_makes_it_watched);
  RUN_TEST(test_only_the_album_just_left_is_hidden);
  RUN_TEST(test_recheck_when_the_phones_check_finds_another_album);
  RUN_TEST(test_no_recheck_when_the_answer_is_the_phones_album_or_not_asked);
  RUN_TEST(test_recheck_respects_hold_and_floor);
  RUN_TEST(test_says_playing_follows_the_last_message);
  RUN_TEST(test_says_playing_counts_another_device);
  RUN_TEST(test_says_playing_not_while_overruled);
  RUN_TEST(test_says_playing_waits_for_the_new_albums_picture);
  return UNITY_END();
}
