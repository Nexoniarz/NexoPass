// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "core/keyring.h"

#include "core/openpgp.h"
#include "core/settings.h"
#include "core/vault.h"

#include <algorithm>
#include <charconv>

namespace nexopass {

namespace {

// File: magic, kind of hardware, salt, length and data from the hardware, then
// AES-256-GCM over the masters. Everything before it is authenticated, too.
constexpr std::string_view kMagic = "NXK1";
constexpr std::string_view kLabel = "nexopass:keyring:v1";
constexpr std::size_t kSalt = 16;
// Four passes over 256 MiB, as the script uses for its app password.
constexpr std::size_t kIterations = 4;
constexpr unsigned kMemPow = 18;
constexpr char kSeparator = '\x1f';
constexpr std::size_t kMinPassword = 8;

Secret encode(const Masters &masters) {
  Secret out;
  for (const auto &[name, master] : masters) {
    out.insert(out.end(), name.begin(), name.end());
    out.push_back(kSeparator);
    out.insert(out.end(), master.begin(), master.end());
    out.push_back('\n');
  }
  return out;
}

Masters decode(View text) {
  Masters out;
  while (!text.empty()) {
    const auto end = std::ranges::find(text, std::uint8_t{'\n'});
    const View line(text.begin(), end);
    const auto separator = std::ranges::find(line, static_cast<std::uint8_t>(kSeparator));
    if (separator != line.end()) out[std::string(line.begin(), separator)] = Secret(separator + 1, line.end());
    text = end == text.end() ? View{} : View(end + 1, text.end());
  }
  return out;
}

}  // namespace

Keyring::Keyring(fs::path folder, HardwareKey *hardware)
    : file_(folder / "keyring.nxk"), failed_file_(folder / "keyring.failed"), old_file_(folder / "keyring.gpg"),
      old_meta_(folder / "keyring.meta"),
      quick_file_(folder / "quick.bin"), biometric_file_(folder / "bio.bin"),
      touch_file_(folder / "touch.nxk"), hardware_(hardware) {}

std::string Keyring::old_method() const {
  if (hardware_ && fs::exists(quick_file_)) return hardware_->old_method();
  if (!fs::exists(old_file_) || !fs::exists(old_meta_)) return "";
  return read_settings(old_meta_).get("method", "password");
}

std::optional<Keyring::Parsed> Keyring::parse(View data) {
  constexpr std::size_t kFixed = kMagic.size() + 1 + kSalt + 2;
  if (data.size() < kFixed || !std::ranges::equal(data.first(kMagic.size()), view(kMagic))) return std::nullopt;
  Parsed p{};
  p.kind = data[kMagic.size()];
  p.salt = data.subspan(kMagic.size() + 1, kSalt);
  const std::size_t length = static_cast<std::size_t>(data[kFixed - 2]) << 8 | data[kFixed - 1];
  if (data.size() < kFixed + length) return std::nullopt;
  p.blob = data.subspan(kFixed, length);
  p.header = data.first(kFixed + length);
  p.sealed = data.subspan(kFixed + length);
  return p;
}

Secret Keyring::derive(const std::string &password, View salt, View hardware_secret) const {
  const Secret slow = argon2id(view(password), text(salt), kIterations, kMemPow, kKeySize);
  Secret label = secret(kLabel);
  label.insert(label.end(), hardware_secret.begin(), hardware_secret.end());
  return hmac_sha256(slow, label);
}

/// Counted before the password is checked, so closing the app gives no free guesses.
int Keyring::count_attempt(int max_attempts) {
  const int failed = read_settings(failed_file_).get_int("failed", 0) + 1;
  Settings s = read_settings(failed_file_);
  s.set("failed", std::to_string(failed));
  s.save();
  return max_attempts - failed;
}

Keyring::Result Keyring::unlock(const std::string &password, int max_attempts) {
  const auto data = read_file(file_);
  const auto p = data ? parse(*data) : std::nullopt;
  if (!p) return Result::Damaged;
  Secret hardware_secret;
  if (p->kind != kNoHardware) {
    if (!hardware_ || hardware_->kind() != p->kind) return Result::HardwareGone;
    try {
      hardware_secret = hardware_->unseal(p->blob);
    } catch (const std::exception &) {
      return Result::HardwareGone;  // Not a wrong password: nothing is counted or removed.
    }
  }
  attempts_left_ = count_attempt(max_attempts);
  Secret key = derive(password, p->salt, hardware_secret);
  const auto clear = gcm_decrypt(key, p->header, p->sealed);
  if (!clear) {
    if (attempts_left_ > 0) return Result::Wrong;
    fs::remove(file_);
    fs::remove(failed_file_);
    disable_touch();
    return Result::Removed;
  }
  fs::remove(failed_file_);
  masters_ = decode(*clear);
  key_ = std::move(key);
  header_.assign(p->header.begin(), p->header.end());
  hardware_used_ = p->kind != kNoHardware;
  // The chip may have appeared (or become allowed) after the password was set.
  if (!hardware_used_ && hardware_) create(password);
  return Result::Ok;
}

Touch Keyring::enable_touch(const TouchPrompt &prompt) {
  if (!hardware_ || !unlocked()) return Touch::Unavailable;
  disable_touch();
  const TouchAnswer a = hardware_->seal_touch(key_, prompt);
  if (a.result == Touch::Ok) write_file(touch_file_, a.data);
  else hardware_->forget_touch();
  return a.result;
}

void Keyring::disable_touch() {
  if (!fs::remove(touch_file_)) return;
  if (hardware_) hardware_->forget_touch();
}

Touch Keyring::unlock_touch(const TouchPrompt &prompt) {
  const auto sealed = read_file(touch_file_);
  const auto data = read_file(file_);
  const auto p = data ? parse(*data) : std::nullopt;
  if (!hardware_ || !sealed || !p) return Touch::Unavailable;
  TouchAnswer a = hardware_->unseal_touch(*sealed, prompt);
  if (a.result != Touch::Ok) {
    if (a.result == Touch::Gone) disable_touch();
    return a.result;
  }
  const auto clear = a.data.size() == kKeySize ? gcm_decrypt(a.data, p->header, p->sealed) : std::nullopt;
  if (!clear) {  // of another password
    disable_touch();
    return Touch::Gone;
  }
  fs::remove(failed_file_);
  masters_ = decode(*clear);
  key_ = std::move(a.data);
  header_.assign(p->header.begin(), p->header.end());
  hardware_used_ = p->kind != kNoHardware;
  return Touch::Ok;
}

void Keyring::remove_old() {
  for (const auto &f : {old_file_, old_meta_, quick_file_, biometric_file_}) fs::remove(f);
  if (hardware_) hardware_->forget_old();
}

/// quick.bin of the Kotlin phone app: salt, then the masters in AES-GCM with a key
/// from Argon2id, and around that AES-GCM with a key of the phone's key store.
Keyring::Result Keyring::unlock_quick(const std::string &old_secret, int max_attempts) {
  const auto data = read_file(quick_file_);
  if (!data || data->size() <= kSalt) return Result::Damaged;
  const View salt = View(*data).first(kSalt);
  Secret inner;
  try {
    inner = hardware_->unseal_old(View(*data).subspan(kSalt));
  } catch (const std::exception &) {
    return Result::HardwareGone;
  }
  attempts_left_ = count_attempt(max_attempts);
  constexpr std::size_t kOldIterations = 3;
  constexpr unsigned kOldMemPow = 16;
  const Secret key = argon2id(view(old_secret), "nexopass:quick:" + hex(salt), kOldIterations, kOldMemPow, kKeySize);
  const auto clear = gcm_decrypt(key, {}, inner);
  if (!clear) {
    if (attempts_left_ > 0) return Result::Wrong;
    remove_old();
    fs::remove(failed_file_);
    return Result::Removed;
  }
  fs::remove(failed_file_);
  // Lines of name, vault key and master. The vault key comes from the master again.
  masters_ = decode(*clear);
  for (auto &[name, value] : masters_) {
    const auto separator = std::ranges::find(value, static_cast<std::uint8_t>(kSeparator));
    if (separator == value.end()) return Result::Damaged;
    value.erase(value.begin(), separator + 1);
  }
  return Result::Ok;
}

Keyring::Result Keyring::unlock_old(const std::string &old_secret, int max_attempts) {
  if (hardware_ && fs::exists(quick_file_)) return unlock_quick(old_secret, max_attempts);
  const auto data = read_file(old_file_);
  if (!data) return Result::Damaged;
  attempts_left_ = count_attempt(max_attempts);
  const std::string salt = read_settings(old_meta_).get("salt", "");
  if (salt.size() < 8) return Result::Damaged;  // Argon2's own minimum
  const Secret key = argon2id(view(old_secret), salt, kIterations, kMemPow, kKeySize);
  const auto clear = openpgp::decrypt(hex(key), *data);
  if (!clear) {
    if (attempts_left_ > 0) return Result::Wrong;
    remove_old();
    fs::remove(failed_file_);
    return Result::Removed;
  }
  fs::remove(failed_file_);
  masters_ = decode(*clear);
  return Result::Ok;
}

void Keyring::create(const std::string &password) {
  const Bytes salt = random_bytes(kSalt);
  Secret hardware_secret;
  Bytes blob;
  std::uint8_t kind = kNoHardware;
  if (hardware_) {
    const Bytes random = random_bytes(kKeySize);
    hardware_secret.assign(random.begin(), random.end());
    try {
      blob = hardware_->seal(hardware_secret);
      // Never trust the masters to a chip that can't give the secret back.
      if (hardware_->unseal(blob) == hardware_secret) kind = hardware_->kind();
    } catch (const std::exception &) {
      // The password alone still protects the file, and uses_hardware() tells the user.
    }
    if (kind == kNoHardware) {
      blob.clear();
      hardware_secret.clear();
    }
  }
  header_.assign(kMagic.begin(), kMagic.end());
  header_.push_back(kind);
  header_.insert(header_.end(), salt.begin(), salt.end());
  header_.push_back(static_cast<std::uint8_t>(blob.size() >> 8));
  header_.push_back(static_cast<std::uint8_t>(blob.size()));
  header_.insert(header_.end(), blob.begin(), blob.end());
  disable_touch();
  key_ = derive(password, salt, hardware_secret);
  hardware_used_ = kind != kNoHardware;
  {
    const FileLock lock(file_);
    save();
  }
  // The old files open with a PIN or without the TPM: left behind, they would undo all this.
  remove_old();
  fs::remove(failed_file_);
}

void Keyring::save() {
  Bytes out = header_;
  const Bytes sealed = gcm_encrypt(key_, header_, encode(masters_));
  out.insert(out.end(), sealed.begin(), sealed.end());
  write_file(file_, out);
}

void Keyring::set(const std::string &account, std::optional<Secret> master) {
  if (!unlocked()) {  // before the first password: kept until create()
    if (master) masters_[account] = std::move(*master);
    else masters_.erase(account);
    return;
  }
  const FileLock lock(file_);
  if (const auto data = read_file(file_)) {
    const auto p = parse(*data);
    const auto clear = p ? gcm_decrypt(key_, p->header, p->sealed) : std::nullopt;
    if (!clear) throw ChangedElsewhere();  // another window set a new password
    masters_ = decode(*clear);
  }
  if (master) masters_[account] = std::move(*master);
  else masters_.erase(account);
  save();
}

void Keyring::lock() {
  masters_.clear();
  key_ = {};
  header_.clear();
}

Keyring::Problem Keyring::password_problem(std::string_view p) {
  if (p.size() < kMinPassword) return Problem::Short;
  return std::ranges::all_of(p, [](char c) { return c >= '0' && c <= '9'; }) ? Problem::OnlyDigits : Problem::None;
}

}  // namespace nexopass
