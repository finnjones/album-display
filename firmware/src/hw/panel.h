#pragma once
#include <stdint.h>

// Thread safety: the main loop (core 1) and the Spotify task (core 0) both use the panel. Every
// function below takes the panel's recursive mutex, so two calls never interleave (the driver's
// pixel and brightness writes are read-modify-writes of the same DMA words). Hold a panel::Lock
// to make several calls, and the decision about them, one step. Never hold it across network or
// file I/O. Lock order: panel::Lock before SharedState::mutex, never the other way round.
namespace panel {

enum class Pattern { Placeholder, Setup };

// What the frame buffers hold (the last thing drawn).
enum class Shown { Nothing, Placeholder, Setup, Cover, Show };

class Lock {
 public:
  Lock();
  ~Lock();
  Lock(const Lock&) = delete;
  Lock& operator=(const Lock&) = delete;
};

// Starts the driver with brightness 0 (fail dark). Returns false if allocation/init fails.
bool begin();

// pct 0-100; mapped through panelBrightness8 (50% ceiling). Nothing else changes brightness.
// Brightness 0 disables the panel's output (OE) for every row and bitplane of both buffers, so
// the panel is fully dark while the frame is kept; drawing preserves OE, so it stays dark.
// Does nothing when pct is the value already set.
void setBrightnessPct(uint8_t pct);

// Clears the frame buffer(s): both when double-buffered (PANEL_DOUBLE_BUFFER in config.h).
void blank();

// px: 64x64 row-major RGB565. Double-buffered: draws to the back buffer, then flips (one clean
// frame). Single-buffered: draws straight into the shown buffer.
void draw565(const uint16_t* px);

// Draws a dim test/status pattern at the current brightness (then flips when double-buffered).
void showPattern(Pattern p);

// Draws the first-time setup QR (white code and quiet zone on black) from a row-major module bit
// array (see core/setup_qr.h), then flips when double-buffered. Sets Shown::Setup.
void showSetupQr(const uint8_t* bits, int modules);

// Fills one row: rgb points at 64 RGB triples.
using RowFn = void (*)(void* ctx, int y, uint8_t* rgb);

// Draws a whole frame row by row into the back buffer, then flips (double-buffered) so it appears in
// one clean frame. Takes the panel lock. Sets Shown::Show. Does nothing without a driver.
void drawFrame(RowFn fn, void* ctx);

Shown shown();

// Firmware update progress: a black frame with a 48x6 px outlined bar centred at y=29, filled left to
// right in white to pct (0-100) at the current brightness. Does nothing while the panel is dark
// (powered off or brightness 0). Afterwards shown() is Nothing, so the main loop's next tick repaints
// whatever belongs on the panel.
void showUpdateProgress(int pct);

}  // namespace panel
