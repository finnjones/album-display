#pragma once
#include <string>

// Cover images come from Spotify's CDN, which also serves them over plain HTTP. A plain fetch
// skips a ~2 s TLS handshake on a board with no hardware crypto to spare. Pure logic, no Arduino.

// The plain-HTTP form of a cover URL, only when it is exactly "https://i.scdn.co/<path>": scheme
// https, host exactly i.scdn.co (lowercase), no port, no userinfo. Anything else returns "" and
// must be fetched as given.
std::string plainCoverUrl(const std::string& url);

// True only for the exact plain-HTTP URL plainCoverUrl produces ("http://i.scdn.co/<path>", same
// restrictions). The transport fetches nothing else over plain HTTP.
bool plainFetchAllowed(const std::string& url);
