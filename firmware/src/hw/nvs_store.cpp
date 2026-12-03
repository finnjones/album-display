#include "nvs_store.h"

bool NvsStore::getString(const char* key, std::string& out) {
  if (!prefs_.begin(ns_, true)) return false;  // read-only; fails if namespace does not exist yet
  bool found = prefs_.isKey(key);
  if (found) out = prefs_.getString(key, "").c_str();
  prefs_.end();
  return found;
}

bool NvsStore::putString(const char* key, const std::string& v) {
  if (!prefs_.begin(ns_, false)) return false;
  // putString returns the byte count written, 0 on failure (and for an empty string).
  size_t n = prefs_.putString(key, v.c_str());
  prefs_.end();
  return n == v.size();
}

bool NvsStore::remove(const char* key) {
  if (!prefs_.begin(ns_, false)) return false;
  bool ok = !prefs_.isKey(key) || prefs_.remove(key);
  prefs_.end();
  return ok;
}
