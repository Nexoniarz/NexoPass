// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "core/passwords.h"

#include "core/lowercase.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <set>
#include <stdexcept>

namespace nexopass {

namespace {

// Changing any of these changes every password.
constexpr std::string_view kSaltPrefix = "nexopass:v1";
constexpr std::size_t kArgonIterations = 3;
constexpr unsigned kArgonMemPow = 16;  // 64 MiB
constexpr std::size_t kSiteBytes = 1024;
constexpr std::string_view kUpper = "ABCDEFGHJKLMNPQRSTUVWXYZ";
constexpr std::string_view kLower = "abcdefghijkmnopqrstuvwxyz";
constexpr std::string_view kDigits = "23456789";
constexpr std::string_view kSymbols = "!@#$%&*?-_+=";
constexpr std::string_view kWordsSha256 = "addd35536511597a02fa0a9ff1e5284677b8883b83e986e43f15a3db996b903e";
constexpr std::array<std::string_view, 13> kTwoPartTlds = {
    "com.pl", "net.pl", "org.pl", "edu.pl", "gov.pl", "info.pl", "biz.pl",
    "co.uk",  "org.uk", "ac.uk",  "com.au", "co.jp",  "com.br"};

// Only for distinct_site(): names many unrelated owners share.
constexpr std::array<std::string_view, 12> kSharedLabels = {"com", "co", "org", "edu", "net", "gov",
                                                            "ac",  "or", "ne",  "go",  "info", "biz"};
constexpr std::array<std::string_view, 12> kSharedHosts = {
    "github.io",     "gitlab.io",     "pages.dev", "workers.dev",     "netlify.app", "vercel.app",
    "herokuapp.com", "blogspot.com",  "wordpress.com", "web.app",     "firebaseapp.com", "duckdns.org"};

template <class List>
bool has(const List &list, std::string_view s) { return std::ranges::find(list, s) != std::end(list); }

bool ascii_space(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

std::string_view trim(std::string_view s) {
  while (!s.empty() && ascii_space(s.front())) s.remove_prefix(1);
  while (!s.empty() && ascii_space(s.back())) s.remove_suffix(1);
  return s;
}

std::vector<std::string_view> split(std::string_view s, char by) {
  std::vector<std::string_view> out;
  for (;;) {
    const auto at = s.find(by);
    out.push_back(s.substr(0, at));
    if (at == std::string_view::npos) return out;
    s.remove_prefix(at + 1);
  }
}

std::optional<int> number(std::string_view s) {
  int n = 0;
  const auto [end, error] = std::from_chars(s.data(), s.data() + s.size(), n);
  if (error != std::errc{} || end != s.data() + s.size() || s.empty()) return std::nullopt;
  return n;
}

/// The host part of an address, lower case, without "www." and a final dot.
std::string host_of(std::string_view raw) {
  std::string lower(raw);
  for (char &c : lower) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
  std::string_view s = trim(lower);
  if (const auto at = s.find("://"); at != s.npos) s.remove_prefix(at + 3);
  s = s.substr(0, s.find_first_of("/?#"));
  if (const auto at = s.rfind('@'); at != s.npos) s.remove_prefix(at + 1);
  s = s.substr(0, s.find(':'));
  if (s.starts_with("www.")) s.remove_prefix(4);
  if (s.ends_with('.')) s.remove_suffix(1);
  return std::string(s);
}

/// Takes 32-bit numbers from derived bytes, the same way the script does.
class Picker {
 public:
  explicit Picker(Secret data) : data_(std::move(data)) {}
  std::size_t pick(std::size_t n) {
    const std::uint64_t range = std::uint64_t{1} << 32;
    const std::uint64_t limit = range - range % n;
    while (pos_ + 4 <= data_.size()) {
      std::uint64_t x = 0;
      for (int k = 0; k < 4; k++) x = x << 8 | data_[pos_++];
      if (x < limit) return static_cast<std::size_t>(x % n);
    }
    throw std::runtime_error("Ran out of random data");
  }
  char pick(std::string_view from) { return from[pick(from.size())]; }

 private:
  Secret data_;
  std::size_t pos_ = 0;
};

Secret derive(View master, std::string_view what, std::size_t bytes) {
  return argon2id(master, std::string(kSaltPrefix) + ":" + std::string(what), kArgonIterations, kArgonMemPow, bytes);
}

}  // namespace

std::optional<Mode> Mode::parse(std::string_view s) {
  if (s == "words") return Mode{true, kMinWords};
  const bool words = s.starts_with("words");
  if (!words && !s.starts_with("chars")) return std::nullopt;
  const auto n = number(s.substr(5));
  if (!n || *n < (words ? kMinWords : kMinLength) || *n > (words ? kMaxWords : kMaxLength)) return std::nullopt;
  return Mode{words, *n};
}

std::string Mode::str() const {
  // 5 words stay "words", so older entries keep their passwords.
  if (words) return count == kMinWords ? "words" : "words" + std::to_string(count);
  return "chars" + std::to_string(count);
}

std::vector<std::string> load_words(std::string_view file) {
  std::string canonical;  // Git on Windows may turn LF into CRLF.
  canonical.reserve(file.size());
  for (std::size_t i = 0; i < file.size(); i++) {
    if (file[i] == '\r' && i + 1 < file.size() && file[i + 1] == '\n') continue;
    canonical += file[i];
  }
  if (hex(sha256(view(canonical))) != kWordsSha256) throw std::runtime_error("The word list differs from the EFF original");
  std::vector<std::string> words;
  for (const auto line : split(canonical, '\n')) {
    if (!line.empty()) words.emplace_back(line.substr(line.find('\t') + 1));
  }
  return words;
}

std::optional<std::string> normalize_site(std::string_view raw) {
  const std::string host = host_of(raw);
  if (host.empty() || host.front() == '.' || host.back() == '.' || host.find("..") != host.npos) return std::nullopt;
  const auto l = split(host, '.');
  const std::size_t n = l.size();
  std::string_view s = l[0];
  if (n >= 3 && has(kTwoPartTlds, std::string(l[n - 2]) + "." + std::string(l[n - 1]))) s = l[n - 3];
  else if (n >= 2) s = l[n - 2];
  const bool good = !s.empty() && std::ranges::all_of(s, [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
  });
  return good ? std::optional(std::string(s)) : std::nullopt;
}

std::optional<std::string> normalize_user(std::string_view raw) {
  const std::string lower = lowercase(raw);
  const std::string_view s = trim(lower);
  if (std::ranges::any_of(s, [](char c) { const auto u = static_cast<unsigned char>(c); return u < 0x20 || u == 0x7f; })) return std::nullopt;
  return std::string(s);
}

std::string normalize_master(std::string_view raw) {
  std::string lower = lowercase(raw), out;
  for (const char c : lower) {
    if (c != ' ' && c != '\t' && c != '\n') out += c;
    else if (!out.empty() && out.back() != ' ') out += ' ';
  }
  if (!out.empty() && out.back() == ' ') out.pop_back();
  wipe(lower);
  return out;
}

std::optional<std::string> distinct_site(std::string_view raw) {
  const auto name = normalize_site(raw);
  if (!name) return std::nullopt;
  std::string host = host_of(raw);
  const auto l = split(host, '.');
  const std::size_t n = l.size();
  const bool address = n == 4 && std::ranges::all_of(l, [](auto p) { const auto v = number(p); return v && *v >= 0 && *v <= 255; });
  const bool shared = n >= 3 && (has(kSharedLabels, *name) || has(kSharedHosts, std::string(l[n - 2]) + "." + std::string(l[n - 1])));
  if (!address && !shared) return std::nullopt;
  std::ranges::replace(host, '.', '-');
  return normalize_site(host) == host ? std::optional(host) : std::nullopt;
}

Strength master_strength(std::string_view master) {
  constexpr std::size_t kMinBytes = 12, kMinLetters = 3;
  // Repeated and one-letter words add length but hardly any guesses.
  std::set<std::string_view> words;
  for (const auto w : split(master, ' ')) if (w.size() >= kMinLetters) words.insert(w);
  if (words.size() < 3 || master.size() < kMinBytes) return Strength::TooShort;
  switch (words.size()) {
    case 3: return Strength::Minimum;
    case 4: return Strength::Recommended;
    case 5: return Strength::Strong;
    default: return Strength::Safest;
  }
}

Secret vault_key(View master) { return derive(master, "vault", kKeySize); }
std::string export_passphrase(View master) { return hex(derive(master, "export", kKeySize)); }

std::string make_password(View master, const std::vector<std::string> &words, std::string_view site,
                          std::string_view user, int version, const Mode &mode) {
  std::string salt = "site:";
  salt.append(site).append(":").append(std::to_string(version)).append(":").append(mode.str()).append(":").append(user);
  Picker p(derive(master, salt, kSiteBytes));
  std::string out;
  if (mode.words) {
    for (int i = 0; i < mode.count; i++) {
      std::string w = words.at(p.pick(words.size()));
      if (w[0] >= 'a' && w[0] <= 'z') w[0] = static_cast<char>(w[0] - ('a' - 'A'));
      if (i) out += '-';
      out += w;
    }
    return out + p.pick(kDigits);
  }
  const std::string all = std::string(kUpper).append(kLower).append(kDigits).append(kSymbols);
  for (const auto group : {kUpper, kLower, kDigits, kSymbols}) out += p.pick(group);
  while (out.size() < static_cast<std::size_t>(mode.count)) out += p.pick(all);
  for (std::size_t i = out.size() - 1; i >= 1; i--) std::swap(out[i], out[p.pick(i + 1)]);
  return out;
}

std::string check_words(View master, const std::vector<std::string> &words) {
  Picker p(derive(master, "check", kKeySize));
  const std::string first = words.at(p.pick(words.size()));
  return first + " " + words.at(p.pick(words.size()));
}

std::string new_master(const std::vector<std::string> &words, int count) {
  std::string out;
  for (int i = 0; i < count; i++) {
    if (i) out += ' ';
    out += words.at(random_below(static_cast<std::uint32_t>(words.size())));
  }
  return out;
}

}  // namespace nexopass
