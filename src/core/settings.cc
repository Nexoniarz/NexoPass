// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "core/settings.h"

#include <charconv>
#include <cstdlib>
#include <stdexcept>
#include <utility>

namespace nexopass {

namespace {

bool is_key(std::string_view line, std::string_view key) {
  return line.size() > key.size() && line.starts_with(key) && line[key.size()] == '=';
}

/// An environment variable as a path; empty when unset.
fs::path env(const char *name) {
#ifdef _WIN32
  const std::wstring wide(name, name + std::char_traits<char>::length(name));
  const wchar_t *v = _wgetenv(wide.c_str());
#else
  const char *v = std::getenv(name);
#endif
  return v ? fs::path(v) : fs::path();
}

}  // namespace

std::string Settings::get(std::string_view key, std::string_view fallback) const {
  for (const auto &line : lines_) if (is_key(line, key)) return line.substr(key.size() + 1);
  return std::string(fallback);
}

int Settings::get_int(std::string_view key, int fallback) const {
  const std::string v = get(key, "");
  int n = 0;
  const auto [end, error] = std::from_chars(v.data(), v.data() + v.size(), n);
  return error == std::errc{} && end == v.data() + v.size() ? n : fallback;
}

bool Settings::get_bool(std::string_view key, bool fallback) const {
  const std::string v = get(key, "");
  return v == "true" ? true : v == "false" ? false : fallback;
}

void Settings::set(std::string_view key, std::string_view value) {
  std::string line = std::string(key) + "=" + std::string(value);
  for (auto &l : lines_) if (is_key(l, key)) { l = std::move(line); return; }
  lines_.push_back(std::move(line));
}

void Settings::save() const {
  std::string all;
  for (const auto &l : lines_) (all += l) += '\n';
  write_file(file_, view(all));
}

Settings read_settings(const fs::path &file) {
  Settings s(file);
  if (const auto data = read_file(file)) {
    std::string line;
    for (const std::uint8_t b : *data) {
      if (b == '\n') s.lines_.push_back(std::exchange(line, {}));
      else if (b != '\r') line += static_cast<char>(b);
    }
    if (!line.empty()) s.lines_.push_back(line);
  }
  return s;
}

Paths Paths::standard() {
  Paths p;
  [[maybe_unused]] const auto first = [](fs::path a, fs::path b) { return a.empty() ? b : a; };
#ifdef _WIN32
  const fs::path base = first(env("APPDATA"), env("USERPROFILE"));
  if (base.empty()) throw std::runtime_error("No folder for application data");
  p.data = first(env("NEXOPASS_HOME"), base / "NexoPass");
  p.config = first(env("NEXOPASS_CONFIG"), p.data / "config");
#elif defined(__ANDROID__)
  const fs::path home = env("HOME");  // the app's private folder, set by NTK
  if (home.empty()) throw std::runtime_error("HOME is not set");
  p.data = home;  // where the Kotlin app had its accounts
  p.config = home / "nexopass.conf";
#else
  const fs::path home = env("HOME");
  if (home.empty() && (env("NEXOPASS_HOME").empty() || env("NEXOPASS_CONFIG").empty())) throw std::runtime_error("HOME is not set");
  p.data = first(env("NEXOPASS_HOME"), first(env("XDG_DATA_HOME"), home / ".local/share") / "nexopass");
  p.config = first(env("NEXOPASS_CONFIG"), first(env("XDG_CONFIG_HOME"), home / ".config") / "nexopass/config");
#endif
  p.window_config = p.config.parent_path() / "desktop.conf";
  return p;
}

}  // namespace nexopass
