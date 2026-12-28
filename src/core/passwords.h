// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Passwords from a master. Must stay byte-for-byte compatible with the
// nexopass script and the older apps: any change here changes every password.
#pragma once

#include "core/crypto.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nexopass {

inline constexpr std::size_t kMaxMasterBytes = 127;
inline constexpr int kMinLength = 12, kMaxLength = 64;
inline constexpr int kMinWords = 5, kMaxWords = 15;

/// How a password looks: "words", "words<N>" or "chars<N>".
struct Mode {
  bool words = true;
  int count = kMinWords;
  /// Empty for anything this version can't make a password from.
  static std::optional<Mode> parse(std::string_view s);
  std::string str() const;
  bool operator==(const Mode &) const = default;
};

/// The EFF Large Wordlist. Throws std::runtime_error when it differs from the original.
std::vector<std::string> load_words(std::string_view file);

/// "https://www.Allegro.pl/konto" -> "allegro"; empty when it isn't a site name.
std::optional<std::string> normalize_site(std::string_view raw);
/// Trimmed and lower case; empty optional when it holds control characters.
std::optional<std::string> normalize_user(std::string_view raw);
/// Lower case, single spaces.
std::string normalize_master(std::string_view raw);

/// Some addresses shorten to a name that unrelated sites share: bank.co.nz and
/// forum.co.nz are both "co". The rules can't change without changing existing
/// passwords, so this gives a distinct name to offer ("bank-co-nz").
std::optional<std::string> distinct_site(std::string_view raw);

enum class Strength { TooShort, Minimum, Recommended, Strong, Safest };
/// Counts different words of 3 or more letters. Used only when an account is made.
Strength master_strength(std::string_view master);

Secret vault_key(View master);
/// OpenPGP passphrase of export files.
std::string export_passphrase(View master);
std::string make_password(View master, const std::vector<std::string> &words, std::string_view site,
                          std::string_view user, int version, const Mode &mode);
/// Two words that are the same for the same master on every device.
std::string check_words(View master, const std::vector<std::string> &words);
std::string new_master(const std::vector<std::string> &words, int count = 6);

}  // namespace nexopass
