#include "cover_url.h"

std::string plainCoverUrl(const std::string& url) {
  static const std::string HTTPS_PREFIX = "https://i.scdn.co/";
  if (url.size() <= HTTPS_PREFIX.size() || url.compare(0, HTTPS_PREFIX.size(), HTTPS_PREFIX) != 0) return std::string();
  // The prefix fixes scheme, host and port. Refuse anything in the path that a lenient parser
  // could read as userinfo or a different authority.
  for (size_t i = HTTPS_PREFIX.size(); i < url.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(url[i]);
    if (c == '@' || c == '\\'|| c <= ' ' || c == 0x7f) return std::string();
  }
  return "http://" + url.substr(8);
}

bool plainFetchAllowed(const std::string& url) {
  if (url.compare(0, 7, "http://") != 0) return false;
  return plainCoverUrl("https://" + url.substr(7)) == url;
}
