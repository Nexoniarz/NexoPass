// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "core/vault.h"

#include "core/openpgp.h"

#include <botan/base64.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <ctime>
#include <map>
#include <tuple>

namespace nexopass {

namespace {

constexpr std::string_view kHeader = "# nexopass vault v1";
constexpr char kSeparator = '\x1f';
constexpr std::string_view kAesMagic = "NXP1";
constexpr std::string_view kOptionsLabel = "nexopass:site-options:v1";
constexpr int kMaxVersion = 1'000'000;

fs::path with(const fs::path &p, const char *suffix) {
  fs::path out = p;
  out += suffix;
  return out;
}

std::vector<std::string> split_lines(std::string_view s, char by) {
  std::vector<std::string> out(1);
  for (const char c : s) {
    if (c == by) out.emplace_back();
    else out.back() += c;
  }
  return out;
}

/// Edit distance; two swapped neighbours count as one mistake.
std::size_t distance(std::string_view a, std::string_view b) {
  std::vector<std::vector<std::size_t>> d(a.size() + 1, std::vector<std::size_t>(b.size() + 1));
  for (std::size_t i = 0; i <= a.size(); i++) d[i][0] = i;
  for (std::size_t j = 0; j <= b.size(); j++) d[0][j] = j;
  for (std::size_t i = 1; i <= a.size(); i++) {
    for (std::size_t j = 1; j <= b.size(); j++) {
      d[i][j] = std::min({d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + (a[i - 1] != b[j - 1])});
      if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) d[i][j] = std::min(d[i][j], d[i - 2][j - 2] + 1);
    }
  }
  return d[a.size()][b.size()];
}

std::string site_id(const Record &r) { return Botan::base64_encode(view(r.site + ":" + r.user)); }

}  // namespace

std::string Record::label() const {
  return (user.empty() ? site : site + " (" + user + ")") + " v" + std::to_string(version);
}

const char *vault_file_name(Format f) { return f == Format::Pgp ? "vault.gpg" : "vault.bin"; }

Bytes encode_vault(Format f, View key, std::string_view text) {
  if (f == Format::Pgp) return openpgp::encrypt(hex(key), view(text));
  Bytes out(kAesMagic.begin(), kAesMagic.end());
  const Bytes sealed = gcm_encrypt(key, view(kAesMagic), view(text));
  out.insert(out.end(), sealed.begin(), sealed.end());
  return out;
}

std::optional<Secret> decode_vault(Format f, View key, View data) {
  if (f == Format::Pgp) return openpgp::decrypt(hex(key), data);
  if (data.size() < kAesMagic.size() || !std::ranges::equal(data.first(kAesMagic.size()), view(kAesMagic))) return std::nullopt;
  return gcm_decrypt(key, view(kAesMagic), data.subspan(kAesMagic.size()));
}

std::string records_text(const Records &records) {
  std::string out(kHeader);
  out += '\n';
  for (const Record &r : records) {
    for (const std::string &field : {r.site, r.user, std::to_string(r.version), r.mode, r.since}) (out += field) += kSeparator;
    (out += r.until) += '\n';
  }
  return out;
}

Records parse_records(std::string_view text) {
  Records out;
  for (const std::string &line : split_lines(text, '\n')) {
    if (line.empty() || line[0] == '#') continue;
    const auto f = split_lines(line, kSeparator);
    if (f.size() < 5) continue;
    int version = 0;
    const auto [end, error] = std::from_chars(f[2].data(), f[2].data() + f[2].size(), version);
    if (error != std::errc{} || end != f[2].data() + f[2].size() || version < 0 || version > kMaxVersion) continue;
    if (normalize_site(f[0]) != f[0]) continue;
    // An unknown mode is kept, not dropped: a newer version may know it.
    out.push_back({f[0], f[1], version, f[3], f[4], f.size() > 5 ? f[5] : ""});
  }
  return out;
}

Records merge_records(const Records &a, const Records &b) {
  std::map<std::pair<std::string, std::string>, std::map<int, Record>> sites;
  for (const Records *list : {&a, &b}) {
    for (const Record &r : *list) {
      auto [at, added] = sites[{r.site, r.user}].try_emplace(r.version, r);
      if (added) continue;
      if (at->second.mode != r.mode) throw FormatConflict(r.label());
      if (at->second.current()) at->second = r;  // an archived copy knows when it ended
    }
  }
  Records out;
  for (auto &[site, versions] : sites) {
    for (auto at = versions.begin(); at != versions.end(); ++at) {
      Record r = at->second;
      const auto next = std::next(at);
      if (next == versions.end()) r.until.clear();
      else if (r.current()) r.until = next->second.since;
      out.push_back(std::move(r));
    }
  }
  return out;
}

Records similar_sites(std::string_view site, std::string_view user, const Records &current) {
  constexpr std::size_t kMost = 5, kShortName = 4;
  if (std::ranges::any_of(current, [&](const Record &r) { return r.site == site && r.user == user; })) return {};
  const std::size_t limit = site.size() <= kShortName ? 1 : 2;
  std::vector<std::pair<std::size_t, Record>> found;
  for (const Record &r : current) if (const auto d = distance(site, r.site); d <= limit) found.emplace_back(d, r);
  std::ranges::stable_sort(found, {}, [](const auto &p) { return p.first; });
  Records out;
  for (auto &[d, r] : found) if (out.size() < kMost) out.push_back(std::move(r));
  return out;
}

std::string today() {
  const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
  std::tm local{};
#ifdef _WIN32
  localtime_s(&local, &now);
#else
  localtime_r(&now, &local);
#endif
  char out[16];
  std::strftime(out, sizeof out, "%Y-%m-%d", &local);
  return out;
}

Vault::Vault(fs::path folder, Secret key, Format format)
    : folder_(std::move(folder)), file_(folder_ / vault_file_name(format)), backup_(with(file_, ".bak")),
      options_file_(folder_ / "site-options.bin"), key_(std::move(key)),
      options_key_(hmac_sha256(key_, view(kOptionsLabel))), format_(format) {}

bool Vault::create() { return create_file(file_, encode_vault(format_, key_, records_text({}))); }

std::optional<Records> Vault::read(const fs::path &path) const {
  const auto data = read_file(path);
  if (!data) return std::nullopt;
  const auto clear = decode_vault(format_, key_, *data);
  if (!clear) return std::nullopt;
  return parse_records(text(*clear));
}

Vault::Opened Vault::open(bool key_is_right) {
  records_.clear();
  if (!fs::exists(file_) && !fs::exists(backup_)) return Opened::Missing;
  if (auto now = read(file_)) {
    records_ = std::move(*now);
    return Opened::Ok;
  }
  if (auto before = read(backup_)) {
    restore_backup();
    records_ = std::move(*before);
    return Opened::Restored;
  }
  if (!key_is_right) {
    const auto options = read_file(options_file_);
    key_is_right = options && decode_vault(Format::Aes, options_key_, *options);
  }
  return key_is_right ? Opened::Damaged : Opened::WrongKey;
}

/// Keeps the damaged file aside: the next save would replace the good backup with it.
void Vault::restore_backup() {
  const FileLock lock(file_);
  if (fs::exists(file_)) fs::rename(file_, with(file_, ".damaged"));
  write_file(file_, read_file(backup_).value());
}

Records Vault::current() const {
  Records out;
  std::ranges::copy_if(records_, std::back_inserter(out), &Record::current);
  std::ranges::sort(out, {}, [](const Record &r) { return std::tie(r.site, r.user); });
  return out;
}

void Vault::edit(const std::function<Records(Records)> &change) {
  const FileLock lock(file_);
  Records latest = records_;
  const auto before = read_file(file_);
  if (before) {
    const auto clear = decode_vault(format_, key_, *before);
    if (!clear) throw std::runtime_error("The site list on the disk can't be read");
    latest = parse_records(text(*clear));
  }
  Records next = change(std::move(latest));
  if (before) write_file(backup_, *before);
  write_file(file_, encode_vault(format_, key_, records_text(next)));
  records_ = std::move(next);
}

Record Vault::add(const std::string &site, const std::string &user, int version, const Mode &mode) {
  const Record r{site, user, version, mode.str(), today(), ""};
  edit([&](Records list) {
    if (std::ranges::any_of(list, [&](const Record &o) { return o.same_site(r) && o.current(); })) throw ChangedElsewhere();
    list.push_back(r);
    return list;
  });
  return r;
}

Record Vault::rotate(const Record &old, const Mode &mode) {
  const Record r{old.site, old.user, old.version + 1, mode.str(), today(), ""};
  edit([&](Records list) {
    const auto at = std::ranges::find(list, old);
    if (at == list.end() || !old.current()) throw ChangedElsewhere();
    at->until = today();
    list.push_back(r);
    return list;
  });
  return r;
}

void Vault::remove_version(const Record &r) {
  if (r.current()) throw std::logic_error("The current version can't be removed alone");
  edit([&](Records list) { std::erase(list, r); return list; });
}

void Vault::remove_site(const Record &r) {
  edit([&](Records list) { std::erase_if(list, [&](const Record &o) { return o.same_site(r); }); return list; });
}

int Vault::merge_in(const Records &other) {
  int added = 0;
  edit([&](Records list) {
    std::set<std::tuple<std::string, std::string, int>> before;
    for (const Record &r : list) before.emplace(r.site, r.user, r.version);
    Records merged = merge_records(list, other);
    added = static_cast<int>(std::ranges::count_if(merged, [&](const Record &r) { return !before.contains({r.site, r.user, r.version}); }));
    return merged;
  });
  return added;
}

std::set<std::string> Vault::read_options() const {
  const auto data = read_file(options_file_);
  if (!data) return {};
  const auto clear = decode_vault(Format::Aes, options_key_, *data);
  if (!clear) throw std::runtime_error("Favorites and dismissed alerts can't be read");
  std::set<std::string> out;
  for (auto &line : split_lines(text(*clear), '\n')) if (!line.empty()) out.insert(std::move(line));
  return out;
}

void Vault::toggle_option(const std::string &id) {
  const FileLock lock(options_file_);
  auto options = read_options();
  if (!options.erase(id)) options.insert(id);
  std::string all;
  for (const auto &o : options) (all += all.empty() ? "" : "\n") += o;
  write_file(options_file_, encode_vault(Format::Aes, options_key_, all));
}

std::string Vault::favorite_id(const Record &r) { return "star:" + site_id(r); }
std::string Vault::dismissal_id(const Record &r, std::string_view domain, std::string_view date) {
  return "dismiss:" + site_id(r) + ":" + std::to_string(r.version) + ":" + r.mode + ":" + std::string(domain) + ":" + std::string(date);
}

}  // namespace nexopass
