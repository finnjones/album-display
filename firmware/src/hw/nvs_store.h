#pragma once
#include <Preferences.h>

#include "../core/ports.h"

// KeyValueStore over ESP32 NVS (Preferences). One namespace per instance.
class NvsStore : public KeyValueStore {
 public:
  explicit NvsStore(const char* ns) : ns_(ns) {}

  bool getString(const char* key, std::string& out) override;
  bool putString(const char* key, const std::string& v) override;
  bool remove(const char* key) override;

 private:
  const char* ns_;
  Preferences prefs_;
};
