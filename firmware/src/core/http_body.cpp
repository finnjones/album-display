#include "http_body.h"

const char* bodyStatusName(BodyStatus s) {
  switch (s) {
    case BodyStatus::Ok: return "ok";
    case BodyStatus::TooLarge: return "too large";
    case BodyStatus::Truncated: return "truncated";
    case BodyStatus::Timeout: return "timeout";
    case BodyStatus::NoMemory: return "no memory";
  }
  return "?";
}

int32_t expectedBodyLength(int status, int32_t contentLength) {
  if ((status >= 100 && status < 200) || status == 204 || status == 304) return 0;
  return contentLength;
}
