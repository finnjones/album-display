#include <unity.h>

#include <stdint.h>

#include <string>

#include "core/phone_link.h"

void setUp() {}
void tearDown() {}

namespace {
constexpr int64_t T0 = 5000000;
constexpr int64_t NEVER = INT64_MAX;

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

void test_normalize_and_id() {
  TEST_ASSERT_EQUAL_STRING("the album", normalizeText("  The  Album ").c_str());
  const std::string id = phoneCoverId("The Album", "X");
  TEST_ASSERT_TRUE(id == phoneCoverId("the album ", "x"));
  TEST_ASSERT_TRUE(id != phoneCoverId("The Album", "Y"));
  TEST_ASSERT_EQUAL_INT(0, id.compare(0, 6, "phone:"));
  TEST_ASSERT_EQUAL_UINT32(14, id.size());
}

void test_first_message_checks_now() {
  PhoneLink l;
  TEST_ASSERT_TRUE(l.onMessage(T0, playing("A"), T0) == PhoneAction::CheckNow);
}

void test_same_album_twice_is_nothing() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), T0);
  TEST_ASSERT_TRUE(l.onMessage(T0 + 1000, playing("A", "Artist", "Other song"), T0) == PhoneAction::Nothing);
  PhoneLink k;
  k.onMessage(T0, playing("A", "X"), T0);
  TEST_ASSERT_TRUE(k.onMessage(T0 + 1000, playing("  a ", " x"), T0) == PhoneAction::Nothing);
}

void test_new_album_checks_now_when_spotify_free_within_5_s() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), T0);
  TEST_ASSERT_TRUE(l.onMessage(T0 + 20000, playing("B"), T0 + 20000 + 5000) == PhoneAction::CheckNow);
  TEST_ASSERT_TRUE(l.onMessage(T0 + 40000, playing("C"), T0 + 40000 + 5001) == PhoneAction::SendPicture);
}

void test_no_check_while_spotify_cannot_be_asked() {
  PhoneLink l;
  const char* albums[] = {"a", "b", "c", "d", "e", "f", "g", "h", "i", "j"};
  for (int i = 0; i < 10; i++) {
    TEST_ASSERT_TRUE(l.onMessage(T0 + i * 100, playing(albums[i]), NEVER) == PhoneAction::SendPicture);
  }
}

void test_state_change_alone_is_nothing() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), T0);
  TEST_ASSERT_EQUAL_UINT32(120000, l.backupMs(T0));
  TEST_ASSERT_TRUE(l.onMessage(T0 + 1000, msg(PhoneState::Paused, "A"), T0) == PhoneAction::Nothing);
  TEST_ASSERT_EQUAL_UINT32(300000, l.backupMs(T0 + 1000));
}

void test_live_window_lapses_after_10_min() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), T0);
  TEST_ASSERT_TRUE(l.live(T0 + 599999));
  TEST_ASSERT_EQUAL_UINT32(120000, l.backupMs(T0 + 599999));
  TEST_ASSERT_EQUAL_UINT32(0, l.backupMs(T0 + 600000));
  TEST_ASSERT_FALSE(l.live(T0 + 600000));
  // The link lapsed: the same album afterwards is new to it.
  TEST_ASSERT_TRUE(l.onMessage(T0 + 700000, playing("A"), T0 + 700000) == PhoneAction::CheckNow);
}

void test_stopped_and_gone_end_the_link() {
  for (PhoneState end : {PhoneState::Stopped, PhoneState::Gone}) {
    PhoneLink l;
    l.onMessage(T0, playing("A"), T0);
    TEST_ASSERT_TRUE(l.onMessage(T0 + 1000, msg(end, "A"), T0) == PhoneAction::Nothing);
    TEST_ASSERT_FALSE(l.live(T0 + 1000));
    TEST_ASSERT_EQUAL_UINT32(0, l.backupMs(T0 + 1000));
    TEST_ASSERT_TRUE(l.onMessage(T0 + 2000, playing("A"), T0) == PhoneAction::CheckNow);
    TEST_ASSERT_TRUE(l.live(T0 + 2000));
  }
}

void test_picture_for_an_old_album_is_refused() {
  PhoneLink l;
  TEST_ASSERT_TRUE(l.onMessage(T0, playing("A"), NEVER) == PhoneAction::SendPicture);
  TEST_ASSERT_TRUE(l.pictureWanted("a ", "ARTIST"));
  TEST_ASSERT_TRUE(l.onMessage(T0 + 1000, playing("B"), NEVER) == PhoneAction::SendPicture);
  TEST_ASSERT_FALSE(l.pictureWanted("A", "Artist"));
  TEST_ASSERT_TRUE(l.pictureWanted("B", "Artist"));
  l.pictureTaken();
  TEST_ASSERT_FALSE(l.pictureWanted("B", "Artist"));
  TEST_ASSERT_EQUAL_UINT32(1, l.readout(T0 + 1000).pictures);
}

void test_picture_not_wanted_after_a_forced_no() {
  PhoneLink l;
  TEST_ASSERT_TRUE(l.onMessage(T0, playing("A"), NEVER) == PhoneAction::SendPicture);
  l.pictureNotWanted();  // the panel was off: the answer was "no"
  TEST_ASSERT_FALSE(l.pictureWanted("A", "Artist"));
  l.pictureTaken();  // nothing was wanted: not counted
  TEST_ASSERT_EQUAL_UINT32(0, l.readout(T0).pictures);
  // The next new album that gets "send" is wanted again.
  TEST_ASSERT_TRUE(l.onMessage(T0 + 1000, playing("B"), NEVER) == PhoneAction::SendPicture);
  TEST_ASSERT_TRUE(l.pictureWanted("B", "Artist"));
}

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

// ---- the album stays open until its cover is on the panel ----

void test_a_picture_that_never_arrived_is_asked_for_again_on_the_same_album() {
  PhoneLink l;
  TEST_ASSERT_TRUE(l.onMessage(T0, playing("A"), NEVER) == PhoneAction::SendPicture);
  // Refused (memory) or lost: the next song of the same album asks again, until a picture is taken.
  TEST_ASSERT_TRUE(l.onMessage(T0 + 5000, playing("A", "Artist", "Song 2"), NEVER) == PhoneAction::SendPicture);
  TEST_ASSERT_TRUE(l.onMessage(T0 + 9000, playing("A", "Artist", "Song 3"), NEVER) == PhoneAction::SendPicture);
  TEST_ASSERT_TRUE(l.pictureWanted("A", "Artist"));
  l.pictureTaken();
  TEST_ASSERT_TRUE(l.onMessage(T0 + 12000, playing("A", "Artist", "Song 4"), NEVER) == PhoneAction::Nothing);
}

void test_a_picture_still_missing_when_spotify_is_free_again_becomes_a_check() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), NEVER);
  TEST_ASSERT_TRUE(l.onMessage(T0 + 5000, playing("A"), T0 + 5000) == PhoneAction::CheckNow);
  TEST_ASSERT_FALSE(l.pictureWanted("A", "Artist"));
}

void test_a_check_that_got_no_answer_is_replaced_by_a_picture() {
  PhoneLink l;
  TEST_ASSERT_TRUE(l.onMessage(T0, playing("A"), T0) == PhoneAction::CheckNow);
  // Still under way: no second check for the same album.
  TEST_ASSERT_TRUE(l.onMessage(T0 + 13999, playing("A"), T0 + 13999) == PhoneAction::Nothing);
  // Spotify answered it with a wait (429): 14 s after the ask the album counts as open again.
  TEST_ASSERT_TRUE(l.onMessage(T0 + 14000, playing("A"), NEVER) == PhoneAction::SendPicture);
}

void test_an_answered_check_settles_only_the_album_it_was_for() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), T0);
  const uint32_t askA = l.ask();
  l.onMessage(T0 + 16000, playing("B"), T0 + 16000);
  l.checkAnswered(askA);  // the answer to A's check comes after the phone moved on
  TEST_ASSERT_TRUE(l.onMessage(T0 + 36000, playing("B"), NEVER) == PhoneAction::SendPicture);
}

void test_an_answer_never_settles_an_album_waiting_for_its_picture() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), T0);
  // The re-check waits for the floor; meanwhile the phone moves on and the display asks for B's picture.
  TEST_ASSERT_TRUE(l.onMessage(T0 + 4000, playing("B"), NEVER) == PhoneAction::SendPicture);
  l.checkAnswered(l.ask());  // the re-check starts after that message, so it reads the latest ask
  TEST_ASSERT_TRUE(l.pictureWanted("B", "Artist"));
}

void test_answers_for_another_album_settle_it_only_the_second_time() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), T0);
  l.checkAnswered(l.ask());  // Spotify was still behind, twice: ask once more
  TEST_ASSERT_TRUE(l.onMessage(T0 + 15000, playing("A"), T0 + 15000) == PhoneAction::CheckNow);
  l.checkAnswered(l.ask());  // the names simply differ
  TEST_ASSERT_TRUE(l.onMessage(T0 + 60000, playing("A"), T0 + 60000) == PhoneAction::Nothing);
  // Counted per album.
  l.onMessage(T0 + 61000, playing("B"), T0 + 61000);
  l.checkAnswered(l.ask());
  TEST_ASSERT_TRUE(l.onMessage(T0 + 76000, playing("B"), T0 + 76000) == PhoneAction::CheckNow);
}

void test_a_cover_spotify_cannot_give_comes_from_the_phone() {
  PhoneLink l;
  TEST_ASSERT_TRUE(l.onMessage(T0, playing("A"), T0) == PhoneAction::CheckNow);
  l.spotifyCoverFailed("B");  // another album's: nothing changes
  TEST_ASSERT_TRUE(l.onMessage(T0 + 1000, playing("A"), T0 + 1000) == PhoneAction::Nothing);
  l.spotifyCoverFailed("a");  // did not download or decode
  // The phone's picture, although Spotify could be asked: asking again would not help.
  TEST_ASSERT_TRUE(l.onMessage(T0 + 2000, playing("A"), T0 + 2000) == PhoneAction::SendPicture);
  TEST_ASSERT_TRUE(l.onMessage(T0 + 3000, playing("A"), T0 + 3000) == PhoneAction::SendPicture);
  l.pictureTaken();
  l.spotifyCoverFailed("A");  // the next backup check fails the same way: the phone's picture is up, leave it
  TEST_ASSERT_TRUE(l.onMessage(T0 + 4000, playing("A"), T0 + 4000) == PhoneAction::Nothing);
  TEST_ASSERT_TRUE(l.onMessage(T0 + 20000, playing("B"), T0 + 20000) == PhoneAction::CheckNow);
}

// ---- skipping: a song change within 15 s of the one before ----

void test_a_quick_skip_takes_the_phones_picture_although_spotify_is_free() {
  PhoneLink l;
  int64_t t = T0;
  TEST_ASSERT_TRUE(l.onMessage(t, playing("A"), t) == PhoneAction::CheckNow);
  t += 200000;  // a song ended, or a first skip: Spotify as usual
  TEST_ASSERT_TRUE(l.onMessage(t, playing("B"), t) == PhoneAction::CheckNow);
  t += 14999;
  TEST_ASSERT_TRUE(l.onMessage(t, playing("C"), t) == PhoneAction::SendPicture);
  TEST_ASSERT_TRUE(l.pictureWanted("C", "Artist"));
  t += 2000;
  TEST_ASSERT_TRUE(l.onMessage(t, playing("D"), t) == PhoneAction::SendPicture);
  t += 15000;  // not quick any more
  TEST_ASSERT_TRUE(l.onMessage(t, playing("E"), t) == PhoneAction::CheckNow);
}

void test_skips_within_an_album_count_as_skipping() {
  PhoneLink l;
  l.onMessage(T0, playing("A", "Artist", "1"), T0);
  l.albumShown("A");
  TEST_ASSERT_TRUE(l.onMessage(T0 + 60000, playing("A", "Artist", "2"), T0 + 60000) == PhoneAction::Nothing);
  TEST_ASSERT_TRUE(l.onMessage(T0 + 63000, playing("B", "Artist", "1"), T0 + 63000) == PhoneAction::SendPicture);
}

void test_play_and_pause_are_not_skips() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), T0);
  l.onMessage(T0 + 60000, msg(PhoneState::Paused, "A"), T0 + 60000);
  l.onMessage(T0 + 61000, playing("A"), T0 + 61000);
  TEST_ASSERT_TRUE(l.onMessage(T0 + 62000, playing("B"), T0 + 62000) == PhoneAction::CheckNow);
}

void test_a_brief_stop_between_skips_is_still_skipping() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), T0);
  l.onMessage(T0 + 3000, msg(PhoneState::Stopped, "", ""), T0 + 3000);
  TEST_ASSERT_TRUE(l.onMessage(T0 + 3500, playing("B"), T0 + 3500) == PhoneAction::SendPicture);
}

void test_a_skip_picture_that_does_not_come_falls_back_to_spotify() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), T0);
  TEST_ASSERT_TRUE(l.onMessage(T0 + 3000, playing("B"), T0 + 3000) == PhoneAction::SendPicture);
  // The app says the same again 5 s later: the picture may just be late, keep asking for it.
  TEST_ASSERT_TRUE(l.onMessage(T0 + 8000, playing("B"), T0 + 8000) == PhoneAction::SendPicture);
  TEST_ASSERT_TRUE(l.pictureWanted("B", "Artist"));
  TEST_ASSERT_TRUE(l.onMessage(T0 + 18000, playing("B"), T0 + 18000) == PhoneAction::CheckNow);
  TEST_ASSERT_FALSE(l.fromPhone(T0 + 18000));
}

void test_one_song_change_arriving_in_two_parts_is_not_a_skip() {
  PhoneLink l;
  l.onMessage(T0, playing("A", "Artist", "1"), T0);
  const int64_t t = T0 + 200000;
  l.onMessage(t, playing("A", "Artist", "2"), t);  // the new title, still with the old album
  TEST_ASSERT_TRUE(l.onMessage(t + 1499, playing("B", "Artist", "2"), t + 1499) == PhoneAction::CheckNow);
  // Skips closer together than that are noticed as soon as they go on longer.
  TEST_ASSERT_TRUE(l.onMessage(t + 2400, playing("C", "Artist", "3"), t + 2400) == PhoneAction::SendPicture);
  // The parts of a skip are a skip.
  TEST_ASSERT_TRUE(l.onMessage(t + 3000, playing("D", "Artist", "3"), t + 3000) == PhoneAction::SendPicture);
}

void test_one_check_20_s_after_the_last_skip() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), T0);
  TEST_ASSERT_EQUAL_INT64(-1, l.skipCheckAtMs());
  l.onMessage(T0 + 3000, playing("B"), T0 + 3000);
  TEST_ASSERT_EQUAL_INT64(T0 + 23000, l.skipCheckAtMs());
  l.onMessage(T0 + 6000, playing("C"), T0 + 6000);
  l.pictureTaken();
  TEST_ASSERT_EQUAL_INT64(T0 + 26000, l.skipCheckAtMs());  // moves on with every skip
  TEST_ASSERT_FALSE(l.checkStarted(T0 + 7000));  // a check already under way does not count
  TEST_ASSERT_EQUAL_INT64(T0 + 26000, l.skipCheckAtMs());
  TEST_ASSERT_TRUE(l.checkStarted(T0 + 26000));
  TEST_ASSERT_EQUAL_INT64(-1, l.skipCheckAtMs());
  TEST_ASSERT_FALSE(l.checkStarted(T0 + 29000));  // once
}

void test_asking_again_for_the_picture_keeps_the_check_after_skipping() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), T0);
  l.onMessage(T0 + 3000, playing("B"), T0 + 3000);
  TEST_ASSERT_TRUE(l.onMessage(T0 + 19000, playing("B"), NEVER) == PhoneAction::SendPicture);
  TEST_ASSERT_EQUAL_INT64(T0 + 23000, l.skipCheckAtMs());
}

void test_no_skip_check_once_spotify_has_answered_or_the_link_ended() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), T0);
  l.onMessage(T0 + 3000, playing("B"), T0 + 3000);
  l.albumShown("B");
  TEST_ASSERT_EQUAL_INT64(-1, l.skipCheckAtMs());
  l.onMessage(T0 + 6000, playing("C"), T0 + 6000);
  l.onMessage(T0 + 7000, msg(PhoneState::Gone, "C"), T0 + 7000);
  TEST_ASSERT_EQUAL_INT64(-1, l.skipCheckAtMs());
}

void test_a_late_answer_does_not_replace_the_skipped_to_cover() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), T0);
  TEST_ASSERT_FALSE(l.fromPhone(T0));
  TEST_ASSERT_FALSE(l.lateAnswer(T0 + 1000, "Z"));  // Spotify is the source: its answer is shown whatever its name
  l.onMessage(T0 + 3000, playing("B"), T0 + 3000);
  TEST_ASSERT_TRUE(l.fromPhone(T0 + 3000));
  TEST_ASSERT_TRUE(l.lateAnswer(T0 + 4000, "A"));   // A's check answers now
  TEST_ASSERT_FALSE(l.lateAnswer(T0 + 4000, "b"));  // the right album: Spotify's original may replace the picture
  l.pictureTaken();
  TEST_ASSERT_TRUE(l.lateAnswer(T0 + 17999, "A"));
  TEST_ASSERT_FALSE(l.lateAnswer(T0 + 18000, "A"));  // 15 s after the change Spotify's word counts again
  TEST_ASSERT_FALSE(l.fromPhone(T0 + 18000));  // so the check after skipping may get its re-check
}

void test_album_shown_settles_the_phones_album_only() {
  PhoneLink l;
  TEST_ASSERT_FALSE(l.albumIs("A"));  // no link
  l.onMessage(T0, playing("The  Album"), NEVER);
  TEST_ASSERT_TRUE(l.albumIs("the album"));
  TEST_ASSERT_FALSE(l.albumIs("the"));
  TEST_ASSERT_FALSE(l.albumIs("the album 2"));
  l.albumShown("Other");
  TEST_ASSERT_TRUE(l.pictureWanted("The Album", "Artist"));
  l.albumShown("the album");  // Spotify's own cover for it is up: the phone's picture is no longer needed
  TEST_ASSERT_FALSE(l.pictureWanted("The Album", "Artist"));
  TEST_ASSERT_TRUE(l.onMessage(T0 + 1000, playing("The Album"), NEVER) == PhoneAction::Nothing);
  l.onMessage(T0 + 2000, msg(PhoneState::Gone, "The Album"), NEVER);
  TEST_ASSERT_FALSE(l.albumIs("the album"));
}

void test_a_picture_that_could_not_be_shown_is_asked_for_again() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), NEVER);
  l.pictureTaken();
  l.pictureFailed(phoneCoverId("B", "Artist"));  // another album's: nothing changes
  TEST_ASSERT_TRUE(l.onMessage(T0 + 1000, playing("A"), NEVER) == PhoneAction::Nothing);
  l.pictureFailed(phoneCoverId("A", "Artist"));
  TEST_ASSERT_TRUE(l.onMessage(T0 + 2000, playing("A"), NEVER) == PhoneAction::SendPicture);
}

void test_an_album_first_seen_with_the_panel_off_is_asked_for_later() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), T0);
  l.pictureNotWanted();
  TEST_ASSERT_TRUE(l.onMessage(T0 + 1000, playing("A"), NEVER) == PhoneAction::SendPicture);
  l.pictureTaken();
  l.pictureNotWanted();  // a settled album stays settled
  TEST_ASSERT_TRUE(l.onMessage(T0 + 2000, playing("A"), NEVER) == PhoneAction::Nothing);
}

void test_readout() {
  PhoneLink l;
  PhoneLinkReadout r = l.readout(T0);
  TEST_ASSERT_FALSE(r.hasLast);
  TEST_ASSERT_FALSE(r.live);
  TEST_ASSERT_EQUAL_UINT32(0, r.messages);
  l.onMessage(T0, playing("A"), T0);
  l.onMessage(T0 + 1000, playing("A"), T0);
  r = l.readout(T0 + 4999);
  TEST_ASSERT_TRUE(r.hasLast);
  TEST_ASSERT_TRUE(r.live);
  TEST_ASSERT_EQUAL_UINT32(2, r.messages);
  TEST_ASSERT_EQUAL_UINT32(3, r.lastS);
  TEST_ASSERT_EQUAL_UINT32(0, r.pictures);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_parse_message);
  RUN_TEST(test_normalize_and_id);
  RUN_TEST(test_first_message_checks_now);
  RUN_TEST(test_same_album_twice_is_nothing);
  RUN_TEST(test_new_album_checks_now_when_spotify_free_within_5_s);
  RUN_TEST(test_no_check_while_spotify_cannot_be_asked);
  RUN_TEST(test_state_change_alone_is_nothing);
  RUN_TEST(test_live_window_lapses_after_10_min);
  RUN_TEST(test_stopped_and_gone_end_the_link);
  RUN_TEST(test_picture_for_an_old_album_is_refused);
  RUN_TEST(test_picture_not_wanted_after_a_forced_no);
  RUN_TEST(test_recheck_when_the_phones_check_finds_another_album);
  RUN_TEST(test_no_recheck_when_the_answer_is_the_phones_album_or_not_asked);
  RUN_TEST(test_recheck_respects_hold_and_floor);
  RUN_TEST(test_a_picture_that_never_arrived_is_asked_for_again_on_the_same_album);
  RUN_TEST(test_a_picture_still_missing_when_spotify_is_free_again_becomes_a_check);
  RUN_TEST(test_a_check_that_got_no_answer_is_replaced_by_a_picture);
  RUN_TEST(test_an_answered_check_settles_only_the_album_it_was_for);
  RUN_TEST(test_album_shown_settles_the_phones_album_only);
  RUN_TEST(test_a_picture_that_could_not_be_shown_is_asked_for_again);
  RUN_TEST(test_an_album_first_seen_with_the_panel_off_is_asked_for_later);
  RUN_TEST(test_an_answer_never_settles_an_album_waiting_for_its_picture);
  RUN_TEST(test_answers_for_another_album_settle_it_only_the_second_time);
  RUN_TEST(test_a_cover_spotify_cannot_give_comes_from_the_phone);
  RUN_TEST(test_a_quick_skip_takes_the_phones_picture_although_spotify_is_free);
  RUN_TEST(test_skips_within_an_album_count_as_skipping);
  RUN_TEST(test_play_and_pause_are_not_skips);
  RUN_TEST(test_a_brief_stop_between_skips_is_still_skipping);
  RUN_TEST(test_a_skip_picture_that_does_not_come_falls_back_to_spotify);
  RUN_TEST(test_a_late_answer_does_not_replace_the_skipped_to_cover);
  RUN_TEST(test_one_song_change_arriving_in_two_parts_is_not_a_skip);
  RUN_TEST(test_one_check_20_s_after_the_last_skip);
  RUN_TEST(test_no_skip_check_once_spotify_has_answered_or_the_link_ended);
  RUN_TEST(test_asking_again_for_the_picture_keeps_the_check_after_skipping);
  RUN_TEST(test_readout);
  return UNITY_END();
}
