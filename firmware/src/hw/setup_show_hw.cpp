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
const uint16_t* gCoverPx = nullptr;  // held for the sleeve slide; valid from offerCover until Sleeve ends
const std::string* gCoverId = nullptr;
const std::string* gCoverTitle = nullptr;
bool gCoverPublished = false;  // publishCover drew and published the held cover; presentCover consumes it
uint32_t gLastFrameMs = 0;
State gLastState = State::Idle;  // the state last logged and acted on
uint16_t gSlowestMs = 0;
bool gFrameFresh = false;  // the next frame is the show's first: draw it at once
std::atomic<bool> gActive{false};    // the show is neither Idle nor Done
std::atomic<bool> gForcesOn{false};  // mirror of gShow.forcesOn(), for any task with any lock held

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
      if (st == State::Idle) {  // wind down finished: the code again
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
  const bool creds = prov::takeCredsReceived();
  const bool joinOk = prov::takeJoinOk();
  const bool joinFailed = prov::takeJoinFailed();
  const bool events = creds || joinOk || joinFailed;
  if (!gState) return false;
  if (!events && !gActive) return false;  // Idle or Done, nothing arrived: exactly as before the show

  Note note;
  bool owns;
  {
    panel::Lock lock;
    const uint32_t now = millis();  // read under the lock: the Spotify task uses the same clock under it
    const bool wasHeld = gShow.holdsCover();
    if (creds) {
      // A show starts from the code; a second attempt during Wind down is remembered by the show,
      // which restarts itself when Wind down ends. Otherwise the event is consumed and ignored.
      const State st = gShow.state();
      const bool starts = st == State::Idle && panel::shown() == panel::Shown::Setup && setup_qr_hw::modules() > 0;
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
  }
  report(note);
  return owns;
}

bool forcesOn() { return gForcesOn.load(); }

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

}  // namespace setup_show_hw
