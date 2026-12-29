// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Every account's master, locked with the app password and, where there is
// one, with this device's TPM: a copied file is useless on another computer.
#pragma once

#include "core/files.h"
#include "platform/hardware_key.h"

#include <map>
#include <optional>
#include <set>
#include <string>

namespace nexopass {

using Masters = std::map<std::string, Secret>;

class Keyring {
 public:
  enum class Result {
    Ok,
    Wrong,
    Removed,       ///< too many wrong passwords: masters are needed now
    HardwareGone,  ///< locked to a TPM that isn't here, was cleared, or can't be used
    Damaged,
  };

  /// `hardware` may be null. It is not owned.
  Keyring(fs::path data_folder, HardwareKey *hardware);

  bool exists() const { return fs::exists(file_); }
  /// The Kotlin app's or the script's keyring: "password", "pin", "pattern" (phones) or empty.
  std::string old_method() const;

  /// Slow (Argon2). Wrong passwords are counted; `max_attempts` of them remove the keyring.
  Result unlock(const std::string &password, int max_attempts);
  int attempts_left() const { return attempts_left_; }
  /// Opens the old keyring once. The caller then calls create(), which removes it.
  Result unlock_old(const std::string &secret, int max_attempts);

  /// A fingerprint opens it, too. It never replaces the password: the file here
  /// only holds the password's key, encrypted by the phone's hardware.
  bool has_touch() const { return hardware_ && exists() && fs::exists(touch_file_) && hardware_->has_touch(); }
  /// Needs an unlocked keyring. Asks for the finger once.
  Touch enable_touch(const TouchPrompt &prompt);
  void disable_touch();
  /// After Gone the fingerprint is turned off. The password works as before.
  Touch unlock_touch(const TouchPrompt &prompt);

  /// New password for the masters it holds now. Slow. Also removes an old
  /// keyring, and turns the fingerprint off: it knows only the last password's key.
  void create(const std::string &password);
  /// Changes one master (or removes it) in the file, keeping what other windows added.
  void set(const std::string &account, std::optional<Secret> master);

  const Masters &masters() const { return masters_; }
  bool unlocked() const { return !key_.empty(); }
  /// True when the file is locked to the TPM, not only to the password.
  bool uses_hardware() const { return hardware_used_; }
  void lock();

  /// Why a password is too weak, as a code for the UI.
  enum class Problem { None, Short, OnlyDigits };
  static Problem password_problem(std::string_view password);

 private:
  struct Parsed { std::uint8_t kind; View salt, blob, header, sealed; };
  static std::optional<Parsed> parse(View data);
  Secret derive(const std::string &password, View salt, View hardware_secret) const;
  void save();
  int count_attempt(int max_attempts);
  Result unlock_quick(const std::string &secret, int max_attempts);
  void remove_old();

  fs::path file_, failed_file_, old_file_, old_meta_, quick_file_, biometric_file_, touch_file_;
  HardwareKey *hardware_;
  Secret key_;
  Bytes header_;
  Masters masters_;
  bool hardware_used_ = false;
  int attempts_left_ = 0;
};

}  // namespace nexopass
