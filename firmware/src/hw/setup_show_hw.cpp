#include "hw/setup_show_hw.h"

#include <Arduino.h>
#include <esp_heap_caps.h>

#include <atomic>

#include "core/display_policy.h"
#include "core/setup_show.h"
#include "core/show_render.h"
#include "hw/panel.h"
#include "hw/provisioning.h"
#include "hw/setup_qr_hw.h"
#ifdef DEV_LOG_KEY
#include "hw/ota.h"
#include "hw/update_receiver.h"
#endif

namespace setup_show_hw {
namespace {

using setup_show::Link;
using setup_show::State;

constexpr uint32_t FRAME_MS = 33;
constexpr uint32_t WAIT_STEP_MS = 50;         // presentCover re-checks this often
constexpr uint32_t COVER_WAIT_MAX_MS = 6000;  // and gives up after this long

// Everything below is read and written only under panel::Lock, except gActive and gForcesOn, which
// are written under it and may be read by anyone.
setup_show::Show gShow;
SharedState* gState = nullptr;
const uint16_t* gCoverPx = nullptr;  // held for the sleeve slide; valid from offerCover until Sleeve ends, the 6 s cap, or Done (update, power)
const std::string* gCoverId = nullptr;
const std::string* gCoverTitle = nullptr;
bool gCoverPublished = false;  // publishCover drew and published the held cover; presentCover consumes it
uint32_t gLastFrameMs = 0;
State gLastState = State::Idle;  // the state last logged and acted on
uint16_t gSlowestMs = 0;
bool gFrameFresh = false;  // the next frame is the show's first: draw it at once
std::atomic<bool> gActive{false};    // the show is neither Idle nor Done
std::atomic<bool> gForcesOn{false};  // mirror of gShow.forcesOn(), for any task with any lock held

#ifdef DEV_LOG_KEY
// The development replay (startReplay). Fields other than `on` are read and written only under
// panel::Lock; `on` is written under it and read by the main loop before it takes the lock.
constexpr uint32_t REPLAY_QR_MS = 2000;        // the code, still, before the swirl
constexpr uint32_t REPLAY_JOIN_OK_MS = 1000;   // after the swirl starts
constexpr uint32_t REPLAY_JOIN_FAIL_MS = 3000;
constexpr uint32_t REPLAY_LINK_MS = 8000;
struct Replay {
  std::atomic<bool> on{false};
  bool fail = false;
  bool running = false;      // credsReceived sent: startMs is now the swirl's start
  bool joinSent = false;
  bool linked = false;       // the scripted link level
  bool reloadAsked = false;  // the saved cover has been asked for
  uint32_t startMs = 0;      // the request, then the swirl's start
};
Replay gReplay;

#endif
struct RowCtx {
  const show_render::Scene* scene;
  const show_render::Source* src;
};

void rowFn(void* ctx, int y, uint8_t* rgb) {
  const RowCtx* c = static_cast<const RowCtx*>(ctx);
  show_render::renderRow(*c->scene, *c->src, y, rgb);
}

// What happened in one step, for logging after the panel lock is released.
struct Note {
  bool changed = false;
  State state = State::Idle;
  uint16_t slowestMs = 0;
};

void clearCover() { gCoverPx = nullptr; gCoverId = gCoverTitle = nullptr; }

// Leaving Sleeve for Lit with the cover held: the panel gets exactly the frame draw565 draws, and
// the cover is published as showCover does. Panel lock held.
void publishCover() {
  if (!gCoverPx || !gCoverId || !gCoverTitle) return;
  panel::draw565(gCoverPx);
  StateLock lock(*gState);
  gState->hasCover = true;
  gState->coverId = *gCoverId;
  gState->title = *gCoverTitle;
  gCoverPublished = true;
}

// Brings the device in line with the show's state after anything may have changed it. wasHeld is
// holdsCover() from before the call that may have changed the state. Panel lock held.
Note settle(bool wasHeld) {
  Note n;
  const State st = gShow.state();
  if (st != gLastState) {
    gLastState = st;
    n.changed = true;
    n.state = st;
    n.slowestMs = gSlowestMs;
    if (wasHeld && !gShow.holdsCover() && st == State::Lit) publishCover();
    if ((st == State::Idle || st == State::Done) && panel::shown() == panel::Shown::Show) {
      // The last thing on the panel is a show frame: put back what belongs there. Anything else on
      // the panel (a cover the Spotify task has just drawn) is left alone.
#ifdef DEV_LOG_KEY
      // A replay is not a real setup: tick() repaints the normal content instead of the code.
      if (st == State::Idle && !gReplay.on.load()) {  // wind down finished: the code again
#else
      if (st == State::Idle) {  // wind down finished: the code again
#endif
        if (setup_qr_hw::modules() > 0) panel::showSetupQr(setup_qr_hw::bits(), setup_qr_hw::modules());
        panel::setBrightnessPct(SETUP_BRIGHTNESS_PCT);
      } else {  // done: the next tick() repaints the cover, placeholder or code
        panel::blank();
      }
    }
  }
  if (!gShow.holdsCover()) clearCover();
  gActive = st != State::Idle && st != State::Done;
  const bool on = gShow.forcesOn();
  if (on && !gForcesOn.load()) wakeWorker(*gState);  // false -> true: the Spotify task polls at once
  gForcesOn = on;
  return n;
}

#ifdef DEV_LOG_KEY
// One step of the replay script. Panel lock held; the show is Idle until the code has been shown.
void replayStep(uint32_t now) {
  Replay& r = gReplay;
  if (!r.running) {
    if (now - r.startMs < REPLAY_QR_MS) return;
    gShow.credsReceived(now);  // the first swirl frame comes from the same code bits
    gFrameFresh = true;
    gSlowestMs = 0;
    r.running = true;
    r.startMs = now;
    return;
  }
  const uint32_t t = now - r.startMs;
  if (!r.joinSent && t >= (r.fail ? REPLAY_JOIN_FAIL_MS : REPLAY_JOIN_OK_MS)) {
    r.joinSent = true;
    if (r.fail) gShow.joinFailed();
    else gShow.joinOk();
  }
  if (!r.fail && t >= REPLAY_LINK_MS) r.linked = true;
  if (!r.reloadAsked && gShow.state() == State::Playing) {
    r.reloadAsked = true;  // the Spotify task redraws the saved cover; presentCover hands it to the show
    {
      StateLock sl(*gState);
      gState->coverReloadPending = true;
    }
    wakeWorker(*gState);
  }
}

#endif
void report(const Note& n) {
  if (!n.changed) return;
  Serial.printf("show: %s\n", setup_show::name(n.state));
  if (n.state == State::Done)
    Serial.printf("show: done, heap min %u, slowest frame %u ms\n",
                  (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT), (unsigned)n.slowestMs);
}

}  // namespace

void begin(SharedState& state) { gState = &state; }

bool loop(uint32_t nowMs) {
  (void)nowMs;  // the show is driven by a millis() read under the panel lock
  // Consumed every iteration so no event waits for a frame (the show remembers them).
#ifdef DEV_LOG_KEY
  const bool replaying = gReplay.on.load();
  // Consumed either way so they cannot fire later; during a replay they are not forwarded.
  const bool creds = prov::takeCredsReceived() && !replaying;
  const bool joinOk = prov::takeJoinOk() && !replaying;
  const bool joinFailed = prov::takeJoinFailed() && !replaying;
#else
  const bool creds = prov::takeCredsReceived();
  const bool joinOk = prov::takeJoinOk();
  const bool joinFailed = prov::takeJoinFailed();
#endif
  const bool events = creds || joinOk || joinFailed;
  if (!gState) return false;
#ifdef DEV_LOG_KEY
  if (!events && !gActive && !replaying) return false;  // nothing arrived, no show, no replay
#else
  if (!events && !gActive) return false;  // Idle or Done, nothing arrived: exactly as before the show
#endif

  Note note;
  bool owns;
#ifdef DEV_LOG_KEY
  Note note2;
  bool replayEnded = false;
#endif
  {
    panel::Lock lock;
    const uint32_t now = millis();  // read under the lock: the Spotify task uses the same clock under it
    const bool wasHeld = gShow.holdsCover();
#ifdef DEV_LOG_KEY
    if (gReplay.on.load()) replayStep(now);
#endif
    if (creds) {
      // A show starts from the code; a second attempt during Wind down is remembered by the show,
      // which restarts itself when Wind down ends. Otherwise the event is consumed and ignored: the show is for
      // first-time setup, not for new Wi-Fi details on a display that is already set up.
      const State st = gShow.state();
      const bool starts = st == State::Idle && !prov::fallbackHotspot() && panel::shown() == panel::Shown::Setup &&
                          setup_qr_hw::modules() > 0;
      if (starts || st == State::WindDown) {
        gShow.credsReceived(now);
        if (starts && gShow.state() != State::Idle) {
          gFrameFresh = true;
          gSlowestMs = 0;
        }
      }
    }
    if (joinOk) gShow.joinOk();
    if (joinFailed) gShow.joinFailed();
    if (gShow.state() != State::Idle && gShow.state() != State::Done) {
      Link l = Link::None;
#ifdef DEV_LOG_KEY
      if (gReplay.on.load()) {
        if (gReplay.linked) l = Link::Linked;  // the script's link, not the real one
      } else
#endif
      {
        StateLock sl(*gState);  // only copies the link value
        if (gState->link == LinkStatus::Linked) l = Link::Linked;
        else if (gState->link == LinkStatus::NeedsRelink) l = Link::Rejected;
      }
      gShow.setLink(l);
      gShow.advance(now);
      if (gShow.drawing() && (gFrameFresh || now - gLastFrameMs >= FRAME_MS)) {
        uint8_t saved;
        {
          StateLock sl(*gState);
          saved = gState->settings.brightness;
        }
        show_render::Scene sc = gShow.scene(now);
        // Read the cover only while the show holds it and the pointer is set (the buffer rule).
        const uint16_t* cover = gShow.holdsCover() ? gCoverPx : nullptr;
        if (!cover) sc.sleeve = 0;
        const show_render::Source src{setup_qr_hw::bits(), setup_qr_hw::modules(), cover};
        panel::setBrightnessPct(gShow.brightnessPct(now, saved));
        RowCtx ctx{&sc, &src};
        panel::drawFrame(rowFn, &ctx);
        gLastFrameMs = now;
        gFrameFresh = false;
        const uint32_t took = millis() - now;
        if (took > gSlowestMs) gSlowestMs = took > 0xFFFF ? 0xFFFF : (uint16_t)took;
      }
    }
    note = settle(wasHeld);
    owns = gShow.drawing();
#ifdef DEV_LOG_KEY
    if (gReplay.on.load() && gReplay.running) {
      State st = gShow.state();
      if (st == State::Lit) {  // the slide is over and the cover is published: no 2 lit minutes
        gShow.updateStarted();  // Lit -> Done; settle leaves the cover on the panel
        note2 = settle(false);
        st = gShow.state();
      }
      if (st == State::Idle || st == State::Done) {
        gReplay.on = false;
        gReplay.running = false;
        replayEnded = true;
      }
    } else if (gReplay.on.load()) {
      owns = true;  // the code is on the panel for its 2000 ms: tick() must not repaint over it
    }
#endif
  }
  report(note);
#ifdef DEV_LOG_KEY
  report(note2);
  if (replayEnded) Serial.println("show: replay ended");
#endif
  return owns;
}

bool forcesOn() { return gForcesOn.load(); }

bool busy() {
#ifdef DEV_LOG_KEY
  if (gReplay.on.load()) return true;
#endif
  return gActive.load();
}

bool presentCover(const uint16_t* px, const std::string& id, const std::string& title) {
  if (!gState) return false;
  Note note;
  bool taken = false;
  {
    panel::Lock lock;
    const uint32_t now = millis();  // read under the lock, like every call into the show
    const bool wasHeld = gShow.holdsCover();
    taken = gShow.offerCover(now);
    if (taken) {
      gCoverPx = px;
      gCoverId = &id;
      gCoverTitle = &title;
      gCoverPublished = false;
    }
    // A refusal may have ended the show (and blanked a show frame); the caller draws the cover.
    note = settle(wasHeld);
  }
  report(note);
  note = Note();  // reported once; the normal return below must not log it again
  if (!taken) return false;

  // From here the main loop draws the slide from px and publishes the cover when it ends. It reads px
  // only in a panel::Lock section with gCoverPx set and holdsCover() true; gCoverPx is cleared only in a
  // panel::Lock section (settle, or here), so once this function returns the main loop cannot read px.
  // The wait is vTaskDelay, not ulTaskNotifyTake: taking the notification would swallow a wake-up
  // (a link request, a power change) meant for the Spotify task's own loop.
  const uint32_t start = millis();
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(WAIT_STEP_MS));
    bool done = false, published = false;
    {
      panel::Lock lock;
      const uint32_t now = millis();
      if (!gCoverPx) {  // the slide ended, or an update, the end of the show or the like cleared it
        done = true;
        published = gCoverPublished;
        gCoverPublished = false;
      } else if (now - start >= COVER_WAIT_MAX_MS) {
        // Gave up: Lit without a publish (wasHeld false, so settle does not draw the cover), pointers
        // cleared in this section, and the caller draws the cover as it always has.
        gShow.abandonCover(now);
        note = settle(false);
        clearCover();
        gCoverPublished = false;
        done = true;
      }
    }
    if (done) {
      report(note);
      return published;
    }
  }
}

void onUpdateStarted() {
  if (!gState) return;
  Note note;
  {
    panel::Lock lock;
#ifdef DEV_LOG_KEY
    gReplay.on = false;  // updateStarted below ends a running show; a replay still on the code just stops
    gReplay.running = false;
#endif
    const bool wasHeld = gShow.holdsCover();
    gShow.updateStarted();
    note = settle(wasHeld);
  }
  report(note);
}

void onPowerCommand() {
  if (!gState) return;
  Note note;
  {
    panel::Lock lock;
    const uint32_t now = millis();
    const bool wasHeld = gShow.holdsCover();
    gShow.powerCommand(now);
    note = settle(wasHeld);
  }
  report(note);
}

#ifdef DEV_LOG_KEY
bool startReplay(bool fail) {
  if (!gState) return false;
  {
    panel::Lock lock;
    if (gReplay.on.load() || gActive.load()) return false;
    if (prov::hotspotUp() || update_receiver::active() || ota::uploading()) return false;
    if (setup_qr_hw::modules() <= 0) return false;
    gShow = setup_show::Show();  // a finished show stays Done: start from a fresh one
    gLastState = State::Idle;
    clearCover();
    gCoverPublished = false;
    gReplay.fail = fail;
    gReplay.running = gReplay.joinSent = gReplay.linked = gReplay.reloadAsked = false;
    gReplay.startMs = millis();  // read under the lock, like every call into the show
    gReplay.on = true;
    panel::showSetupQr(setup_qr_hw::bits(), setup_qr_hw::modules());  // drawn once; loop() owns the panel
    panel::setBrightnessPct(SETUP_BRIGHTNESS_PCT);
  }
  Serial.printf("show: replay started%s\n", fail ? " (failing join)" : "");
  return true;
}

#endif
}  // namespace setup_show_hw
