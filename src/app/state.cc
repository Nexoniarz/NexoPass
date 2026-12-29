// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "app/state.h"

#include "core/openpgp.h"

#include <algorithm>
#include <array>

namespace nexopass {

namespace {

#ifdef __ANDROID__
constexpr Format kFormat = Format::Aes;  // as the Kotlin app on phones; exports are the same everywhere
#else
constexpr Format kFormat = Format::Pgp;
#endif
constexpr std::size_t kMaxAccountName = 32;

BreachIndex newest(std::string_view bundled, const fs::path &downloaded) {
  BreachIndex index(bundled);
  try {
    if (const auto data = read_file(downloaded)) {
      BreachIndex other(text(*data));
      if (other.updated() > index.updated()) return other;
    }
  } catch (const std::exception &) {
    // A damaged download is replaced by the next one.
  }
  return index;
}

}  // namespace

AppState::AppState(Paths paths, std::string_view word_list, std::string_view bundled, Hardware hardware)
    : paths_(std::move(paths)), words_(load_words(word_list)), hardware_(std::move(hardware)),
      keyring_(paths_.data, hardware_.key.get()), config_(read_settings(paths_.config)),
      window_config_(read_settings(paths_.window_config)), breaches_(newest(bundled, paths_.breaches())) {
  move_single_vault();
  refresh_accounts();
}

/// The first versions had one vault and no accounts: it becomes the account "main".
void AppState::move_single_vault() {
  for (const char *end : {"", ".bak"}) {
    const std::string name = vault_file_name(kFormat) + std::string(end);
    const fs::path from = paths_.data / name, to = paths_.accounts() / "main" / name;
    if (!fs::is_regular_file(from) || fs::exists(to)) continue;
    fs::create_directories(to.parent_path());
    fs::permissions(to.parent_path(), fs::perms::owner_all);
    fs::rename(from, to);
  }
}

const Settings &AppState::file_for(std::string_view key) const {
  constexpr std::array<std::string_view, 4> kScript = {"clip_seconds", "default_mode", "max_attempts", "current_account"};
  return std::ranges::find(kScript, key) != kScript.end() ? config_ : window_config_;
}

void AppState::set_setting(std::string_view key, std::string_view value) {
  Settings &s = &file_for(key) == &config_ ? config_ : window_config_;
  s.set(key, value);
  s.save();
}

void AppState::refresh_accounts() {
  accounts_.clear();
  if (fs::is_directory(paths_.accounts())) {
    for (const auto &entry : fs::directory_iterator(paths_.accounts())) {
      const fs::path file = entry.path() / vault_file_name(kFormat);
      fs::path backup = file;
      backup += ".bak";
      if (fs::exists(file) || fs::exists(backup)) accounts_.push_back(entry.path().filename().string());
    }
  }
  std::ranges::sort(accounts_);
  account_ = text_setting("current_account", "main");
  if (!accounts_.empty() && std::ranges::find(accounts_, account_) == accounts_.end()) account_ = accounts_.front();
}

AppState::Stage AppState::stage() const {
  if (!unlocked_) {
    if (accounts_.empty()) return Stage::FirstRun;
    if (keyring_.exists()) return Stage::Password;
    return keyring_.old_method() == "password" ? Stage::OldSecret : Stage::Master;
  }
  if (!keyring_.unlocked()) return Stage::NewPassword;
  return vault_ ? Stage::Open : Stage::AccountMaster;
}

bool AppState::valid_account_name(std::string_view n) {
  const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
  return !n.empty() && n.size() <= kMaxAccountName && letter(n[0]) &&
         std::ranges::all_of(n, [&](char c) { return letter(c) || c == '-' || c == '_'; });
}

Vault::Opened AppState::open_vault(const std::string &name, View master, bool known) {
  auto v = std::make_unique<Vault>(paths_.accounts() / name, vault_key(master), kFormat);
  const auto opened = v->open(known);
  if (opened != Vault::Opened::Ok && opened != Vault::Opened::Restored) return opened;
  restored_ = restored_ || opened == Vault::Opened::Restored;
  vault_ = std::move(v);
  account_ = name;
  set_setting("current_account", name);
  try {
    options_ = vault_->read_options();
  } catch (const std::exception &) {
    options_.clear();  // Favorites are lost, the sites are not.
  }
  return opened;
}

void AppState::choose_account(const std::string &name) {
  vault_.reset();
  options_.clear();
  account_ = name;
  const auto at = keyring_.masters().find(name);
  if (at != keyring_.masters().end()) open_vault(name, at->second, true);
}

Keyring::Result AppState::unlock(const std::string &secret) {
  const bool old = !keyring_.exists();
  const auto r = old ? keyring_.unlock_old(secret, max_attempts()) : keyring_.unlock(secret, max_attempts());
  if (r != Keyring::Result::Ok) return r;
  // A good old password moves on by itself. A PIN doesn't: a password must be set.
  if (old && keyring_.old_method() == "password" && Keyring::password_problem(secret) == Keyring::Problem::None) keyring_.create(secret);
  unlocked_ = true;
  choose_account(account_);
  return r;
}

Touch AppState::unlock_touch(const TouchPrompt &prompt) {
  const Touch t = keyring_.unlock_touch(prompt);
  if (t != Touch::Ok) return t;
  unlocked_ = true;
  choose_account(account_);
  return t;
}

Vault::Opened AppState::unlock_with_master(const std::string &name, const std::string &typed) {
  const Secret m = secret(normalize_master(typed));
  const auto opened = open_vault(name, m, false);
  if (opened != Vault::Opened::Ok && opened != Vault::Opened::Restored) return opened;
  keyring_.set(name, m);
  unlocked_ = true;
  return opened;
}

void AppState::create_account(const std::string &name, const std::string &typed) {
  const Secret m = secret(normalize_master(typed));
  Vault v(paths_.accounts() / name, vault_key(m), kFormat);
  if (!v.create()) throw std::runtime_error("The account exists already");
  keyring_.set(name, m);
  unlocked_ = true;
  open_vault(name, m, true);
  refresh_accounts();
}

void AppState::set_password(const std::string &password) { keyring_.create(password); }

Keyring::Result AppState::confirm(const std::string &password) {
  Keyring check(paths_.data, hardware_.key.get());
  return check.unlock(password, max_attempts());
}

Bytes AppState::export_list() const {
  return openpgp::encrypt(export_passphrase(master()), view(records_text(vault_->records())));
}

std::optional<int> AppState::import_list(View file) {
  const auto clear = openpgp::decrypt(export_passphrase(master()), file);
  if (!clear) return std::nullopt;
  return vault_->merge_in(parse_records(text(*clear)));
}

void AppState::lock() {
  vault_.reset();
  options_.clear();
  keyring_.lock();
  unlocked_ = false;
  refresh_accounts();
}

void AppState::rename_account(const std::string &name) {
  const fs::path from = paths_.accounts() / account_, to = paths_.accounts() / name;
  if (fs::exists(to)) throw std::runtime_error("The account exists already");
  const Secret m = master();
  // First the new name in the keyring: a crash in the middle then loses no master.
  keyring_.set(name, m);
  try {
    fs::rename(from, to);
  } catch (...) {
    keyring_.set(name, std::nullopt);
    throw;
  }
  keyring_.set(account_, std::nullopt);
  set_setting("current_account", name);
  refresh_accounts();
  choose_account(name);
}

void AppState::detach_account() {
  const std::string gone = account_;
  vault_.reset();
  fs::remove_all(paths_.accounts() / gone);
  keyring_.set(gone, std::nullopt);
  refresh_accounts();
  if (accounts_.empty()) lock();
  else choose_account(accounts_.front());
}

void AppState::toggle_option(const std::string &id) {
  vault_->toggle_option(id);
  options_ = vault_->read_options();
}

std::vector<BreachReport> AppState::alerts(const Record &r) const {
  std::vector<BreachReport> out;
  if (!bool_setting("breach_alerts", true)) return out;
  for (const auto &b : breaches_.reports(r.site)) if (b.concerns(r) && !dismissed(r, b)) out.push_back(b);
  return out;
}

void AppState::set_breaches(const std::string &tsv) {
  breaches_ = BreachIndex(tsv);
  write_file(paths_.breaches(), view(tsv));
}

}  // namespace nexopass
