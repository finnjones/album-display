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
  TEST_ASSERT_FALSE(l.onMessage(T0 + 4000, msg(PhoneState::Gone, "A"), true));  // a repeat after the end
  TEST_ASSERT_EQUAL_UINT32(5, l.readout(T0 + 4000).messages);
}

void test_state_change_alone_is_nothing() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  l.pictureTaken(T0 + 500);
  TEST_ASSERT_EQUAL_UINT32(120000, l.backupMs(T0 + 500));
  TEST_ASSERT_FALSE(l.onMessage(T0 + 1000, msg(PhoneState::Paused, "A"), true));
  TEST_ASSERT_EQUAL_UINT32(300000, l.backupMs(T0 + 1000));
}

void test_live_window_lapses_after_10_min() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  l.pictureTaken(T0 + 500);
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
    TEST_ASSERT_FALSE(l.albumIs("A"));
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
  l.spotifyAnswered("f", true);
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
  l.spotifyAnswered("A", false);
  TEST_ASSERT_FALSE(l.checkDone());  // no re-check for A
  TEST_ASSERT_TRUE(l.pictureWanted("B", "Artist"));
  TEST_ASSERT_EQUAL_INT64(T0 + 9000, l.checkDueAtMs(T0 + 5500));
}

void test_a_picture_after_the_check_gets_its_own_confirmation() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  l.checkStarted(T0 + 4000);
  l.spotifyAnswered("Z", false);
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
  TEST_ASSERT_FALSE(l.lateAnswer(T0 + 600000, "Z"));  // and Spotify's word counts again
}

// ---- Spotify's answers ----

void test_the_first_answer_for_another_album_is_not_shown_the_second_is() {
  PhoneLink l;
  TEST_ASSERT_FALSE(l.lateAnswer(T0, "Z"));  // no link
  l.onMessage(T0, playing("B"), true);
  TEST_ASSERT_TRUE(l.lateAnswer(T0 + 100, "A"));   // a backup check from before the change answers now
  TEST_ASSERT_FALSE(l.lateAnswer(T0 + 100, "b"));  // the right album: Spotify's original may come up
  l.pictureTaken(T0 + 500);
  TEST_ASSERT_TRUE(l.lateAnswer(T0 + 600, "A"));
  l.checkStarted(T0 + 20500);
  TEST_ASSERT_TRUE(l.lateAnswer(T0 + 21000, "A"));  // Spotify may still be behind
  l.checkDone();
  TEST_ASSERT_FALSE(l.lateAnswer(T0 + 24000, "A"));  // the re-check: the names differ, or the phone is wrong
}

void test_spotifys_cover_settles_the_phones_album_only() {
  PhoneLink l;
  l.onMessage(T0, playing("The  Album"), true);
  TEST_ASSERT_TRUE(l.albumIs("the album"));
  TEST_ASSERT_FALSE(l.albumIs("the"));
  TEST_ASSERT_FALSE(l.albumIs("the album 2"));
  l.spotifyAnswered("Other", true);
  TEST_ASSERT_TRUE(l.pictureWanted("The Album", "Artist"));
  l.spotifyAnswered("the album", false);  // did not download or decode: the phone's picture is still wanted
  TEST_ASSERT_TRUE(l.pictureWanted("The Album", "Artist"));
  l.spotifyAnswered("the album", true);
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
  TEST_ASSERT_TRUE(l.lateAnswer(T0 + 224000, "a"));    // Spotify is far behind: B's picture stays
  TEST_ASSERT_FALSE(l.lateAnswer(T0 + 224000, "B (Deluxe)"));  // the names simply differ
  TEST_ASSERT_TRUE(l.lateAnswer(T0 + 244999, "A"));
  TEST_ASSERT_FALSE(l.lateAnswer(T0 + 245000, "A"));  // a backup check: the phone may be wrong after all
}

void test_an_album_whose_original_is_on_the_panel_needs_no_picture() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  l.spotifyAnswered("A", true);
  // Paused for long, or the link gone for a while, then play again.
  TEST_ASSERT_FALSE(l.onMessage(T0 + 700000, playing("a", "Artist", "Next"), true));
  TEST_ASSERT_EQUAL_INT64(T0 + 720000, l.checkDueAtMs(T0 + 700000));  // still confirmed
  l.onMessage(T0 + 701000, msg(PhoneState::Gone, "A"), true);
  l.spotifyAnswered("a", true);  // the display's own checks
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
  l.spotifyAnswered("A", true);  // before the first message: Spotify's answer brings only the album's name here
  TEST_ASSERT_TRUE(l.onMessage(T0, playing("A"), true));
}

void test_an_answer_not_on_the_panel_is_not_remembered_as_shown() {
  PhoneLink l;
  l.onMessage(T0 - 700000, playing("A"), true);
  l.spotifyAnswered("A", true);
  l.spotifyAnswered("", false);  // nothing playing: the listening history may have changed the panel
  TEST_ASSERT_TRUE(l.onMessage(T0, playing("A", "Artist", "Again"), true));
  l.onMessage(T0 + 1000, playing("B"), true);
  l.spotifyAnswered("A", true);  // from before the change, and B's picture may be waiting to be shown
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
  RUN_TEST(test_state_change_alone_is_nothing);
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
  RUN_TEST(test_an_album_whose_original_is_on_the_panel_needs_no_picture);
  RUN_TEST(test_a_recheck_that_still_finds_the_album_just_left_is_not_shown);
  RUN_TEST(test_a_cover_whose_artist_is_not_known_does_not_count);
  RUN_TEST(test_an_answer_not_on_the_panel_is_not_remembered_as_shown);
  RUN_TEST(test_readout);
  RUN_TEST(test_recheck_when_the_phones_check_finds_another_album);
  RUN_TEST(test_no_recheck_when_the_answer_is_the_phones_album_or_not_asked);
  RUN_TEST(test_recheck_respects_hold_and_floor);
  return UNITY_END();
}
