// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Have I Been Pwned, asked in a way that tells it nothing about the vault: the
// whole public list is matched here, and a password is looked up by the first
// 5 characters of its SHA-1, which it shares with about 2000 others.
#pragma once

#include "core/vault.h"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace nexopass {

inline constexpr const char *kCatalogueUrl = "https://haveibeenpwned.com/api/v3/breaches";
inline constexpr const char *kRangeUrl = "https://api.pwnedpasswords.com/range/";

struct BreachReport {
  std::string domain, date;
  /// Only the short site name matched. Older reports than the saved version don't matter.
  bool concerns(const Record &r) const;
};

class BreachIndex {
 public:
  BreachIndex() = default;
  /// The breaches.tsv form. Throws std::runtime_error when it isn't one.
  explicit BreachIndex(std::string_view tsv);
  const std::string &updated() const { return updated_; }
  const std::vector<BreachReport> &reports(const std::string &site) const;
  std::size_t size() const { return by_site_.size(); }

 private:
  std::string updated_;
  std::map<std::string, std::vector<BreachReport>> by_site_;
};

/// A shorter list would silently hide alerts. The one in the app has over 600 domains.
inline constexpr std::size_t kMinDomains = 300;
/// Turns the catalogue's JSON into breaches.tsv. Same filter as tools/update-breaches.py.
std::string catalogue_to_tsv(std::string_view json, std::string_view date, std::size_t min_domains = kMinDomains);

struct RangeQuery { std::string prefix, suffix; };
RangeQuery range_query(std::string_view password);
/// How often the password was seen. Throws std::runtime_error when the answer isn't one.
long count_in_range(std::string_view answer, std::string_view suffix);

}  // namespace nexopass
