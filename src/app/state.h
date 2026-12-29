// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The app without its window: accounts, the keyring, the open site list.
// Slow calls (Argon2) say so; the window runs them on another thread, one at a
// time, and touches nothing here until they are done.
#pragma once

#include "core/breaches.h"
#include "core/keyring.h"
#include "core/settings.h"
#include "core/vault.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace nexopass {

class AppState {
 public:
  AppState(Paths paths, std::string_view word_list, std::string_view bundled_breaches, Hardware hardware);

  /// What the window must show now.
  enum class Stage {
    FirstRun,     ///< no accounts yet
    Password,     ///< the app password opens everything
    OldSecret,    ///< same, but a password from the Kotlin app; it is moved to the new keyring
    Master,       ///< no usable app password: an account's master is needed
    NewPassword,  ///< a master was accepted, an app password must be set
    AccountMaster,///< unlocked, but the chosen account's master isn't in the keyring
    Open,
  };
  Stage stage() const;
  /// "pin" or "pattern" from the older app: it opens the keyring only one last time. Else empty.
  std::string old_pin() const {
    const std::string m = keyring_.exists() ? "" : keyring_.old_method();
    return m == "pin" || m == "pattern" ? m : "";
  }

  const std::vector<std::string> &accounts() const { return accounts_; }
  const std::string &account() const { return account_; }
  void choose_account(const std::string &name);
  static bool valid_account_name(std::string_view name);

  // Slow.
  Keyring::Result unlock(const std::string &secret);
  Vault::Opened unlock_with_master(const std::string &account, const std::string &master);
  void create_account(const std::string &name, const std::string &master);
  void set_password(const std::string &password);
  // A fingerprint instead of the app password, on phones. These block until the user has answered.
  bool can_use_touch() const { return hardware_.key && hardware_.key->has_touch(); }
  bool uses_touch() const { return keyring_.has_touch(); }
  Touch enable_touch(const TouchPrompt &prompt) { return keyring_.enable_touch(prompt); }
  void disable_touch() { keyring_.disable_touch(); }
  Touch unlock_touch(const TouchPrompt &prompt);
  /// Checks the password again before something sensitive. Counts wrong ones, too.
  Keyring::Result confirm(const std::string &password);
  Bytes export_list() const;
  /// Number of new versions; empty when the file is from another master or not an export.
  std::optional<int> import_list(View file);
  std::string check_words() const { return nexopass::check_words(master(), words_); }

  int attempts_left() const { return keyring_.attempts_left(); }
  void lock();
  Vault *vault() { return vault_.get(); }
  /// The open account's master.
  const Secret &master() const { return keyring_.masters().at(account_); }
  void rename_account(const std::string &name);
  void detach_account();

  bool favorite(const Record &r) const { return options_.contains(Vault::favorite_id(r)); }
  bool dismissed(const Record &r, const BreachReport &b) const { return options_.contains(Vault::dismissal_id(r, b.domain, b.date)); }
  void toggle_option(const std::string &id);
  std::vector<BreachReport> alerts(const Record &r) const;

  const BreachIndex &breaches() const { return breaches_; }
  /// Takes a downloaded list and keeps it for the next start.
  void set_breaches(const std::string &tsv);
  bool breaches_are_old() const { return breaches_.updated() < today(); }

  /// The site list came back from its backup; the user must be told once.
  bool take_restored() { return std::exchange(restored_, false); }

  const std::vector<std::string> &words() const { return words_; }
  HardwareState hardware() const { return hardware_.state; }
  bool in_hardware() const { return hardware_.key && hardware_.key->in_hardware(); }
  bool uses_hardware() const { return keyring_.uses_hardware(); }

  // Settings. The first four keys belong to the script's file.
  // Three names, not overloads: a string literal would pick the bool one.
  std::string text_setting(std::string_view key, std::string_view fallback) const { return file_for(key).get(key, fallback); }
  int int_setting(std::string_view key, int fallback) const { return file_for(key).get_int(key, fallback); }
  bool bool_setting(std::string_view key, bool fallback) const { return file_for(key).get_bool(key, fallback); }
  void set_setting(std::string_view key, std::string_view value);
  int max_attempts() const { return std::max(1, int_setting("max_attempts", 5)); }

 private:
  const Settings &file_for(std::string_view key) const;
  void refresh_accounts();
  void move_single_vault();
  Vault::Opened open_vault(const std::string &name, View master, bool known);

  Paths paths_;
  std::vector<std::string> words_;
  Hardware hardware_;
  Keyring keyring_;
  Settings config_, window_config_;
  std::vector<std::string> accounts_;
  std::string account_;
  std::unique_ptr<Vault> vault_;
  std::set<std::string> options_;
  BreachIndex breaches_;
  bool unlocked_ = false, restored_ = false;
};

}  // namespace nexopass
