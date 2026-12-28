// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "core/breaches.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>

namespace nexopass {

namespace {

bool is_date(std::string_view s) {
  constexpr std::string_view kShape = "0000-00-00";
  if (s.size() != kShape.size()) return false;
  int n[3] = {};
  int part = 0;
  for (std::size_t i = 0; i < s.size(); i++) {
    if (kShape[i] == '-') {
      if (s[i] != '-') return false;
      part++;
    } else {
      if (s[i] < '0' || s[i] > '9') return false;
      n[part] = n[part] * 10 + (s[i] - '0');
    }
  }
  return std::chrono::year_month_day(std::chrono::year(n[0]), std::chrono::month(static_cast<unsigned>(n[1])),
                                     std::chrono::day(static_cast<unsigned>(n[2]))).ok();
}

bool is_domain(std::string_view s) {
  if (s.empty() || s.front() == '.' || s.back() == '.' || s.find('.') == s.npos || s.find("..") != s.npos) return false;
  return std::ranges::all_of(s, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.'; });
}

template <class F>
void each_line(std::string_view s, F f) {
  while (!s.empty()) {
    const auto end = s.find('\n');
    std::string_view line = s.substr(0, end);
    if (line.ends_with('\r')) line.remove_suffix(1);
    f(line);
    if (end == s.npos) return;
    s.remove_prefix(end + 1);
  }
}

}  // namespace

bool BreachReport::concerns(const Record &r) const { return !is_date(r.since) || date >= r.since; }  // ISO dates sort as text

BreachIndex::BreachIndex(std::string_view tsv) {
  constexpr std::array<std::string_view, 7> kGeneric = {"com", "co", "org", "edu", "net", "gov", "ac"};
  bool first = true;
  each_line(tsv, [&](std::string_view line) {
    if (first) {
      first = false;
      if (!is_date(line)) throw std::runtime_error("Not a breach list");
      updated_ = line;
      return;
    }
    if (line.empty()) return;
    const auto tab = line.find('\t');
    if (tab == line.npos || !is_date(line.substr(tab + 1))) throw std::runtime_error("The breach list is damaged");
    const auto domain = line.substr(0, tab);
    const auto site = normalize_site(domain);
    if (!site || std::ranges::find(kGeneric, *site) != kGeneric.end()) return;
    by_site_[*site].push_back({std::string(domain), std::string(line.substr(tab + 1))});
  });
  if (first) throw std::runtime_error("The breach list is empty");
  for (auto &[site, reports] : by_site_) std::ranges::stable_sort(reports, std::greater{}, &BreachReport::date);
}

const std::vector<BreachReport> &BreachIndex::reports(const std::string &site) const {
  static const std::vector<BreachReport> none;
  const auto at = by_site_.find(site);
  return at == by_site_.end() ? none : at->second;
}

std::string catalogue_to_tsv(std::string_view json, std::string_view date, std::size_t min_domains) {
  constexpr std::array<const char *, 5> kSkipped = {"IsSpamList", "IsFabricated", "IsRetired", "IsMalware", "IsStealerLog"};
  std::map<std::string, std::string> latest;
  try {
    const auto reports = nlohmann::json::parse(json);
    if (!reports.is_array()) throw std::runtime_error("Unexpected answer from Have I Been Pwned");
    for (const auto &r : reports) {
      const auto &leaked = r.at("DataClasses");
      if (!r.at("IsVerified").get<bool>() || std::find(leaked.begin(), leaked.end(), "Passwords") == leaked.end()) continue;
      if (std::ranges::any_of(kSkipped, [&](const char *k) { return r.value(k, false); })) continue;
      const auto &name = r.at("Domain");
      if (!name.is_string()) continue;
      const std::string domain = normalize_user(name.get<std::string>()).value_or("");
      if (!is_domain(domain)) continue;
      const auto day = r.at("BreachDate").get<std::string>();
      if (!is_date(day)) throw std::runtime_error("Unexpected answer from Have I Been Pwned");
      auto &known = latest[domain];
      known = std::max(known, day);
    }
  } catch (const nlohmann::json::exception &) {
    throw std::runtime_error("Unexpected answer from Have I Been Pwned");
  }
  if (latest.size() < min_domains) throw std::runtime_error("The breach list is too short");
  std::string out(date);
  out += '\n';
  for (const auto &[domain, day] : latest) out += domain + '\t' + day + '\n';
  return out;
}

RangeQuery range_query(std::string_view password) {
  constexpr std::size_t kPrefix = 5;
  std::string sum = hex(sha1(view(password)));
  for (char &c : sum) if (c >= 'a') c = static_cast<char>(c - ('a' - 'A'));
  return {sum.substr(0, kPrefix), sum.substr(kPrefix)};
}

long count_in_range(std::string_view answer, std::string_view suffix) {
  bool any = false;
  long found = 0;
  each_line(answer, [&](std::string_view line) {
    if (line.empty()) return;
    constexpr std::size_t kSuffix = 35;  // 40 digits of SHA-1 without the 5 that were sent
    const auto name = line.substr(0, kSuffix);
    long n = -1;
    const char *const end = line.data() + line.size();
    const bool good = line.size() > kSuffix + 1 && line[kSuffix] == ':' &&
                      std::ranges::all_of(name, [](char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'); });
    // Anything odd counts as "not checked", never as "not found".
    if (!good || std::from_chars(line.data() + kSuffix + 1, end, n) != std::from_chars_result{end, std::errc{}} || n < 0) {
      throw std::runtime_error("Unexpected answer from Pwned Passwords");
    }
    any = true;
    if (name == suffix) found = n;  // 0 is padding that hides the size
  });
  if (!any) throw std::runtime_error("Unexpected answer from Pwned Passwords");
  return found;
}

}  // namespace nexopass
