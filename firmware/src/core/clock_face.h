#pragma once
#include <stdint.h>
#include <string.h>

// The five clock faces, in wire order.
enum class ClockFace : uint8_t { Flip, Record, Tape, Hifi, Sunset };
constexpr int CLOCK_FACE_COUNT = 5;

// Wire name: "flip", "record", "tape", "hifi", "sunset".
inline const char* clockFaceName(ClockFace f) {
  switch (f) {
    case ClockFace::Flip: return "flip";
    case ClockFace::Record: return "record";
    case ClockFace::Tape: return "tape";
    case ClockFace::Hifi: return "hifi";
    case ClockFace::Sunset: return "sunset";
  }
  return "flip";
}

// False (and `out` untouched) for any other name.
inline bool clockFaceFromName(const char* name, ClockFace& out) {
  if (name == nullptr) return false;
  for (int i = 0; i < CLOCK_FACE_COUNT; i++) {
    const ClockFace f = static_cast<ClockFace>(i);
    if (strcmp(name, clockFaceName(f)) == 0) {
      out = f;
      return true;
    }
  }
  return false;
}
