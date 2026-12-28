// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// key=value files, shared with the nexopass script. Nothing secret goes here.
#pragma once

#include "core/files.h"

#include <string>
#include <vector>

namespace nexopass {

class Settings {
 public:
  explicit Settings(fs::path file) : file_(std::move(file)) {}
  std::string get(std::string_view key, std::string_view fallback) const;
  int get_int(std::string_view key, int fallback) const;
  bool get_bool(std::string_view key, bool fallback) const;
  /// Keeps every other line, comments and unknown keys too.
  void set(std::string_view key, std::string_view value);
  void save() const;

 private:
  friend Settings read_settings(const fs::path &file);
  fs::path file_;
  std::vector<std::string> lines_;
};

/// An absent file has no settings.
Settings read_settings(const fs::path &file);

/// Where everything lives. The same folders as the script and the Kotlin app.
struct Paths {
  fs::path data, config, window_config;
  fs::path accounts() const { return data / "accounts"; }
  fs::path breaches() const { return data / "breaches.tsv"; }
  static Paths standard();
};

}  // namespace nexopass
