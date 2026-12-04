#include "core/setup_qr.h"

namespace setup_qr {

namespace {
constexpr int PANEL = 64;
constexpr int QUIET_PX = 4;  // minimum quiet zone each side, in pixels
const char NAME_PREFIX[] = "AlbumDisplay-";
constexpr size_t PREFIX_LEN = sizeof(NAME_PREFIX) - 1;
constexpr size_t SUFFIX_LEN = 4;
}  // namespace

std::string payload(const std::string& deviceName, const std::string& setupCode, const std::string& apPassword) {
  if (deviceName.size() != PREFIX_LEN + SUFFIX_LEN || deviceName.compare(0, PREFIX_LEN, NAME_PREFIX) != 0) return "";
  if (setupCode.empty() || apPassword.empty()) return "";
  if (setupCode.find(';') != std::string::npos || apPassword.find(';') != std::string::npos) return "";
  std::string suffix = deviceName.substr(PREFIX_LEN);
  if (suffix.find(';') != std::string::npos) return "";
  return "AD1;" + suffix + ";" + setupCode + ";" + apPassword;
}

Layout layout(int modules) {
  Layout l;
  l.scale = (PANEL - 2 * QUIET_PX) / modules;
  if (l.scale < 1) l.scale = 1;
  int side = modules * l.scale;
  l.origin = (PANEL - side) / 2;
  int quiet = QUIET_PX * l.scale;
  int start = l.origin - quiet;
  int end = l.origin + side + quiet;
  if (start < 0) start = 0;
  if (end > PANEL) end = PANEL;
  l.quietStart = start;
  l.quietSide = end - start;
  return l;
}

void setDark(uint8_t* bits, int modules, int x, int y) {
  int i = y * modules + x;
  bits[i >> 3] |= static_cast<uint8_t>(1u << (i & 7));
}

bool lit(const Layout& l, const uint8_t* bits, int modules, int px, int py) {
  int qEnd = l.quietStart + l.quietSide;
  if (px < l.quietStart || px >= qEnd || py < l.quietStart || py >= qEnd) return false;
  int codeEnd = l.origin + modules * l.scale;
  if (px < l.origin || px >= codeEnd || py < l.origin || py >= codeEnd) return true;
  int mx = (px - l.origin) / l.scale;
  int my = (py - l.origin) / l.scale;
  int i = my * modules + mx;
  return !(bits[i >> 3] & (1u << (i & 7)));
}

}  // namespace setup_qr
