#include "hw/off_clock_hw.h"

#include <Arduino.h>
#include <esp_timer.h>

#include <atomic>

#include "core/clock_render.h"
#include "core/display_policy.h"
#include "hw/ota.h"
#include "hw/panel.h"
#include "hw/provisioning.h"
#include "hw/setup_show_hw.h"
#include "hw/update_receiver.h"
#include "hw/wallclock.h"

namespace off_clock_hw {
namespace {

// Everything here is read and written only under panel::Lock, except `owns`, which is written under it
// and may be read by anyone.
struct Module {
  SharedState* state = nullptr;
  ClockRun run;
  uint32_t lastFrameMs = 0;
  uint32_t previewStartMs = 0;
  uint8_t pct = 0;          // the brightness while the clock was last wanted, kept through the fade-out
  bool previewOn = false;
  bool frameFresh = false;  // the next frame is the first of a run: draw it at once
  bool setupMode = false;   // as last given to loop(), for onUpdateStarted()
  bool offNote = false;     // the clock left outside loop() (a cover ended the preview): loop() logs it
  std::atomic<bool> owns{false};
};
Module gM;
static_assert(sizeof(Module) < 256, "the clock's static state stays under 256 bytes");

// What one loop() pass did, logged after the panel lock is released.
struct Note {
  bool off = false;
  bool started = false;
  ClockFace face = ClockFace::Flip;
  uint8_t pct = 0;
};

void report(const Note& n) {
  if (n.off) Serial.println("clock: off");
  if (n.started) Serial.printf("clock: showing %s %u%%\n", clockFaceName(n.face), (unsigned)n.pct);
}

void rowFn(void* ctx, int y, uint8_t* rgb) {
  clock_render::renderRow(*static_cast<const clock_render::Scene*>(ctx), y, rgb);
}

// The preview is on and its time has not run out (wrap-safe). Clears it once it has. Panel lock held.
bool previewActive(uint32_t now) {
  if (gM.previewOn && now - gM.previewStartMs >= CLOCK_PREVIEW_MS) gM.previewOn = false;
  return gM.previewOn;
}

// What decides between clock and cover. on: the power decision as tick() feeds it to panelTarget. idle: the clock when
// nothing is playing is on, and nothing has played for its wait (time spent off counts).
struct Look {
  bool on = false, idle = false, bootCoverDone = false;
  ClockSettings clk;
  uint8_t coverPct = 0;
};

// Panel lock held (StateLock taken inside). Also keeps the idle watch current.
Look look() {
  const bool forced = setup_show_hw::forcesOn();
  Look l;
  StateLock sl(*gM.state);
  SharedState& s = *gM.state;
  const int64_t now = esp_timer_get_time() / 1000;  // the phone link's clock
  l.on = s.lastPower.on || forced;
  l.clk = s.settings.clock;
  l.coverPct = s.settings.brightness;
  l.bootCoverDone = s.bootCoverDone;
  // Spotify is not asked while the display is off, so its last answer says nothing about now once it is on again.
  if (!l.on) s.spotifyPlaying = false;
  s.idle.update(now, s.spotifyPlaying || s.phone.saysPlaying(now));
  l.idle = s.idle.idle(now, l.clk.idleMinutes * 60000u, s.spotifyChecking) && l.clk.idleEnabled;
  return l;
}

}  // namespace

void begin(SharedState& state) { gM.state = &state; }

bool loop(uint32_t nowMs, bool showOwns, bool setupMode) {
  (void)nowMs;  // millis() is read under the panel lock, as beforeCover() does
  if (!gM.state) return false;
  Note note;
  bool owns;
  {
    panel::Lock lock;
    const uint32_t now = millis();
    gM.setupMode = setupMode;
    const Look l = look();
    const ClockSettings& clk = l.clk;
    const wallclock::LocalTime lt = wallclock::localNow();

    ClockPanelInputs in;
    in.enabled = clk.enabled;
    in.previewing = previewActive(now);
    in.powerOn = l.on;
    in.idle = l.idle;
    in.clockSynced = lt.synced;
    in.setupMode = setupMode;
    in.showOwns = showOwns;
    in.updateActive = update_receiver::active() || ota::uploading();
    in.bootCoverDone = l.bootCoverDone;

    const bool wasOwning = gM.run.owns();
    const bool wanted = clockWanted(in);
    if (wanted) gM.pct = clockPanelPct(in, clk.brightness, l.coverPct);
    const ClockRun::Event ev = gM.run.step(now, wanted, clockTaken(in));
    if (ev == ClockRun::Event::Started) {
      gM.frameFresh = true;
      note.started = true;
      note.face = clk.face;
      note.pct = gM.pct;
    } else if (ev == ClockRun::Event::Ended) {
      // Faded out: dark, then empty, so the next tick() repaints what belongs there (the cover from flash,
      // the placeholder) at brightness 0 before it sets the brightness.
      panel::setBrightnessPct(0);
      panel::blank();
      // Ask for the cover here, under the panel lock, so the Spotify task sees either leaving() or this request
      // and never starts a check (seconds of HTTPS) in between, with the panel dark.
      StateLock sl(*gM.state);
      if (gM.state->hasCover) {
        gM.state->coverReloadPending = true;
        wakeWorker(*gM.state);
      }
    }
    // Left because the panel was taken (setup code, setup show, update): the taker draws; touch nothing.
    if (wasOwning && !gM.run.owns()) note.off = true;
    if (gM.offNote) {
      note.off = true;
      gM.offNote = false;
    }

    if (gM.run.owns() && (gM.frameFresh || now - gM.lastFrameMs >= clockFrameMs(lt.second, gM.run.fading(now)))) {
      clock_render::Scene sc;
      sc.face = clk.face;
      sc.hour = lt.hour;
      sc.minute = lt.minute;
      sc.second = lt.second;
      sc.ms = lt.ms;
      sc.weekday = lt.weekday;
      sc.day = lt.day;
      sc.hour24 = clk.hour24;
      sc.fade = gM.run.fade(now);
      panel::drawFrame(rowFn, &sc);
      // After the frame: on entry the panel holds the first (black) frame before the brightness rises. Every
      // later frame follows a brightness change in the settings (a no-op when unchanged).
      panel::setBrightnessPct(gM.pct);
      gM.lastFrameMs = now;
      gM.frameFresh = false;
    }
    owns = gM.run.owns();
    gM.owns = owns;
  }
  report(note);
  return owns;
}

bool owns() { return gM.owns.load(); }

bool leaving() {
  panel::Lock lock;
  if (!gM.state || !gM.run.owns()) return false;
  const Look l = look();
  return clockLeaving(true, previewActive(millis()), l.on, l.idle);
}

Preview startPreview() {
  if (!gM.state) return Preview::Busy;
  {
    panel::Lock lock;
    if (prov::hotspotUp() || setup_show_hw::busy() || update_receiver::active() || ota::uploading())
      return Preview::Busy;
    if (!wallclock::localNow().synced) return Preview::ClockNotSet;
    gM.previewOn = true;
    gM.previewStartMs = millis();  // read under the lock, like every other time here
  }
  Serial.println("clock: preview");
  return Preview::Started;
}

CoverGate beforeCover() {
  panel::Lock lock;  // recursive: the caller already holds it
  if (!gM.state || !gM.run.owns()) return CoverGate::Free;
  const uint32_t now = millis();
  const Look l = look();
  const CoverGate g = coverGate(true, previewActive(now), l.on, l.idle);
  if (g == CoverGate::EndsPreview) {
    gM.run.drop();
    gM.previewOn = false;
    gM.owns = false;
    gM.offNote = true;
    panel::setBrightnessPct(0);
  }
  return g;
}

void coverDrawn() {
  panel::Lock lock;
  if (!gM.state) return;
  bool on;
  uint8_t brightness;
  {
    StateLock sl(*gM.state);
    on = gM.state->lastPower.on;
    brightness = gM.state->settings.brightness;
  }
  if (on || setup_show_hw::forcesOn()) panel::setBrightnessPct(brightness);
}

void onUpdateStarted() {
  if (!gM.state) return;
  bool left = false;
  {
    panel::Lock lock;
    gM.previewOn = false;
    if (gM.run.owns()) {
      gM.run.drop();
      gM.owns = false;
      left = true;
      bool on, hasCover;
      uint8_t brightness;
      {
        StateLock sl(*gM.state);
        on = gM.state->lastPower.on;
        hasCover = gM.state->hasCover;
        brightness = gM.state->settings.brightness;
      }
      on = on || setup_show_hw::forcesOn();
      panel::blank();
      panel::setBrightnessPct(panelTarget(gM.setupMode, on, hasCover, brightness).brightnessPct);
    }
  }
  if (left) Serial.println("clock: off");
}

}  // namespace off_clock_hw
