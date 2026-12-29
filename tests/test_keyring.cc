// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The TPM tests need a TPM on a Unix socket (NEXOPASS_TEST_TPM, see tpm.sh).
// They never look for the computer's own chip.
#include "test.h"

#include "core/keyring.h"
#include "core/openpgp.h"
#include "core/settings.h"
#include "core/vault.h"
#include "platform/tpm.h"

#include <cstdlib>

using namespace nexopass;

namespace {

constexpr int kMax = 5;
using R = Keyring::Result;

/// Pretends to be a chip; `id` tells two devices apart.
class FakeChip : public HardwareKey {
 public:
  explicit FakeChip(std::uint8_t id) : id_(id) {}
  std::uint8_t kind() const override { return kTpm2; }
  Bytes seal(View s) override {
    if (broken) throw std::runtime_error("broken");
    Bytes b(s.begin(), s.end());
    b.push_back(id_);
    return b;
  }
  Secret unseal(View b) override {
    if (broken || b.empty() || b.back() != id_) throw std::runtime_error("other chip");
    return {b.begin(), b.end() - 1};
  }
  std::string old_method() const override { return "pattern"; }
  Secret unseal_old(View b) override { return unseal(b); }
  bool has_touch() const override { return true; }
  TouchAnswer seal_touch(View s, const TouchPrompt &) override {
    if (answer != Touch::Ok) return {answer, {}};
    touch_key = true;
    Secret b(s.begin(), s.end());
    b.push_back(0x55);
    return {Touch::Ok, b};
  }
  TouchAnswer unseal_touch(View b, const TouchPrompt &) override {
    if (!touch_key) return {Touch::Gone, {}};
    if (answer != Touch::Ok) return {answer, {}};
    return {Touch::Ok, Secret(b.begin(), b.end() - 1)};
  }
  void forget_touch() override { touch_key = false; }
  bool broken = false, touch_key = false;
  Touch answer = Touch::Ok;  // what the user does

 private:
  std::uint8_t id_;
};

void old_keyring(const fs::path &dir, const std::string &method, const std::string &secret) {
  const std::string salt = "00112233445566778899aabbccddeeff";
  write_file(dir / "keyring.meta", view("method=" + method + "\nsalt=" + salt + "\nfailed=0\n"));
  write_file(dir / "keyring.gpg", openpgp::encrypt(hex(argon2id(view(secret), salt, 4, 18, 32)), view("main\x1fmy master one\n")));
}

}  // namespace

TEST(keyring_password) {
  const TempDir dir;
  Keyring k(dir.path, nullptr);
  k.set("main", secret("my master one"));
  k.create("correct horse");
  CHECK(!k.uses_hardware());
  Keyring again(dir.path, nullptr);
  CHECK(again.unlock("wrong horse", kMax) == R::Wrong);
  CHECK_EQ(again.attempts_left(), 4);
  CHECK(again.unlock("correct horse", kMax) == R::Ok);
  CHECK_EQ(text(again.masters().at("main")), "my master one");
  CHECK(again.unlock("wrong horse", 1) == R::Removed);
  CHECK(!again.exists());
}

TEST(keyring_two_windows) {
  const TempDir dir;
  Keyring a(dir.path, nullptr);
  a.set("one", secret("m1"));
  a.create("correct horse");
  Keyring b(dir.path, nullptr);
  CHECK(b.unlock("correct horse", kMax) == R::Ok);
  b.set("two", secret("m2"));
  a.set("one", std::nullopt);
  CHECK_EQ(a.masters().size(), 1u);
  CHECK(a.masters().contains("two"));
  b.create("another horse");
  CHECK_THROWS(ChangedElsewhere, a.set("three", secret("m3")));
}

TEST(keyring_is_bound_to_the_chip) {
  const TempDir dir;
  FakeChip mine(1), other(2);
  Keyring k(dir.path, &mine);
  k.set("main", secret("my master one"));
  k.create("correct horse");
  CHECK(k.uses_hardware());
  for (HardwareKey *chip : {static_cast<HardwareKey *>(&other), static_cast<HardwareKey *>(nullptr)}) {
    Keyring stolen(dir.path, chip);
    CHECK(stolen.unlock("correct horse", 1) == R::HardwareGone);
    CHECK(stolen.exists());  // not counted, not removed
  }
  CHECK(Keyring(dir.path, &mine).unlock("correct horse", kMax) == R::Ok);
}

TEST(keyring_moves_to_a_new_chip_and_survives_a_broken_one) {
  const TempDir dir;
  FakeChip chip(1);
  chip.broken = true;
  Keyring k(dir.path, &chip);
  k.set("main", secret("my master one"));
  k.create("correct horse");
  CHECK(!k.uses_hardware());
  chip.broken = false;
  Keyring later(dir.path, &chip);
  CHECK(later.unlock("correct horse", kMax) == R::Ok);
  CHECK(later.uses_hardware());
  CHECK(Keyring(dir.path, nullptr).unlock("correct horse", kMax) == R::HardwareGone);
}

/// quick.bin as the Kotlin phone app wrote it.
TEST(old_phone_unlock_works_one_last_time) {
  const TempDir dir;
  FakeChip chip(7);
  const Bytes salt(16, 0xab);
  const Secret key = argon2id(view("14789"), "nexopass:quick:" + hex(salt), 3, 16, 32);
  const Bytes sealed = chip.seal(gcm_encrypt(key, {}, view("main\x1f" + std::string(64, '0') + "\x1ftest master zmyslony")));
  Bytes file = salt;
  file.insert(file.end(), sealed.begin(), sealed.end());
  write_file(dir.path / "quick.bin", file);
  write_file(dir.path / "bio.bin", view("x"));

  Keyring k(dir.path, &chip);
  CHECK_EQ(k.old_method(), "pattern");
  chip.broken = true;
  CHECK(k.unlock_old("14789", 2) == R::HardwareGone);  // costs no attempt
  chip.broken = false;
  CHECK(k.unlock_old("1", 2) == R::Wrong);
  CHECK(k.unlock_old("14789", 2) == R::Ok);
  CHECK_EQ(text(k.masters().at("main")), "test master zmyslony");
  k.create("a good password");
  CHECK(!fs::exists(dir.path / "quick.bin"));
  CHECK(!fs::exists(dir.path / "bio.bin"));

  write_file(dir.path / "quick.bin", file);
  Keyring thief(dir.path, &chip);
  CHECK(thief.unlock_old("1", 1) == R::Removed);
  CHECK(!fs::exists(dir.path / "quick.bin"));
}

TEST(touch_opens_the_keyring_until_the_password_changes) {
  const TempDir dir;
  FakeChip chip(7);
  const TouchPrompt prompt;
  Keyring k(dir.path, &chip);
  CHECK(k.enable_touch(prompt) == Touch::Unavailable);  // nothing to open yet
  k.set("main", secret("my master one"));
  k.create("correct horse");
  CHECK(!k.has_touch());
  chip.answer = Touch::Cancelled;
  CHECK(k.enable_touch(prompt) == Touch::Cancelled);
  CHECK(!k.has_touch());
  chip.answer = Touch::Ok;
  CHECK(k.enable_touch(prompt) == Touch::Ok);

  Keyring again(dir.path, &chip);
  CHECK(again.has_touch());
  CHECK(again.unlock("wrong horse", kMax) == R::Wrong);
  for (const Touch t : {Touch::Cancelled, Touch::Unavailable}) {
    chip.answer = t;
    CHECK(again.unlock_touch(prompt) == t);
    CHECK(!again.unlocked());
    CHECK(again.has_touch());
  }
  chip.answer = Touch::Ok;
  CHECK(again.unlock_touch(prompt) == Touch::Ok);
  CHECK_EQ(text(again.masters().at("main")), "my master one");
  CHECK(again.uses_hardware());
  again.set("work", secret("another master"));  // the file stays writable, and the password still opens it
  CHECK(k.unlock("wrong horse", kMax) == R::Wrong);
  CHECK_EQ(k.attempts_left(), kMax - 1);  // the finger was the owner's: counting starts anew
  CHECK(k.unlock("correct horse", kMax) == R::Ok);
  CHECK_EQ(k.masters().size(), 2u);

  k.create("another horse");
  CHECK(!k.has_touch());
  CHECK(!chip.touch_key);
}

TEST(touch_is_turned_off_with_its_key_or_the_keyring) {
  const TempDir dir;
  FakeChip chip(7);
  const TouchPrompt prompt;
  Keyring k(dir.path, &chip);
  k.create("correct horse");
  CHECK(k.enable_touch(prompt) == Touch::Ok);
  chip.touch_key = false;  // a finger was added
  CHECK(k.unlock_touch(prompt) == Touch::Gone);
  CHECK(!k.has_touch());
  CHECK(k.unlock("correct horse", kMax) == R::Ok);

  CHECK(k.enable_touch(prompt) == Touch::Ok);
  const Bytes old = read_file(dir.path / "touch.nxk").value();
  k.create("another horse");
  write_file(dir.path / "touch.nxk", old);  // of the last password
  chip.touch_key = true;
  Keyring again(dir.path, &chip);
  CHECK(again.unlock_touch(prompt) == Touch::Gone);
  CHECK(!again.unlocked());

  CHECK(k.enable_touch(prompt) == Touch::Ok);
  CHECK(k.unlock("wrong horse", 1) == R::Removed);
  CHECK(!fs::exists(dir.path / "touch.nxk"));
  CHECK(!chip.touch_key);
}

TEST(old_pin_keyring_is_replaced) {
  const TempDir dir;
  old_keyring(dir.path, "pin", "123456");
  Keyring k(dir.path, nullptr);
  CHECK_EQ(k.old_method(), "pin");
  CHECK(k.unlock_old("654321", kMax) == R::Wrong);
  CHECK(k.unlock_old("123456", kMax) == R::Ok);
  CHECK(!k.unlocked());  // a password must be set first
  k.create("correct horse");
  CHECK_EQ(k.old_method(), "");
  CHECK(!fs::exists(dir.path / "keyring.gpg"));
  Keyring again(dir.path, nullptr);
  CHECK(again.unlock("correct horse", kMax) == R::Ok);
  CHECK_EQ(text(again.masters().at("main")), "my master one");
}

TEST(keyring_damage_and_weak_passwords) {
  const TempDir dir;
  write_file(dir.path / "keyring.nxk", view("NXK1"));
  CHECK(Keyring(dir.path, nullptr).unlock("x", kMax) == R::Damaged);
  CHECK(Keyring::password_problem("short") == Keyring::Problem::Short);
  CHECK(Keyring::password_problem("1234567890") == Keyring::Problem::OnlyDigits);
  CHECK(Keyring::password_problem("correct horse") == Keyring::Problem::None);
}

TEST(tpm_seals_and_unseals) {
  const char *socket = std::getenv("NEXOPASS_TEST_TPM");
  if (!socket) {
    std::cout << "SKIPPED (no NEXOPASS_TEST_TPM) ";
    return;
  }
  Tpm tpm(open_tpm_device(socket));
  const Secret s(32, 0x5a);
  const Bytes blob = tpm.seal(s);
  for (int i = 0; i < 8; i++) CHECK(tpm.unseal(blob) == s);  // the chip holds about 3 keys: they must be let go
  Bytes bad = blob;
  bad[20] ^= 1;
  CHECK_THROWS(std::runtime_error, tpm.unseal(bad));
  CHECK_THROWS(std::runtime_error, tpm.unseal(View(blob).first(10)));
  CHECK_THROWS(std::runtime_error, tpm.unseal({}));

  const TempDir dir;
  Keyring k(dir.path, &tpm);
  k.set("main", secret("my master one"));
  k.create("correct horse");
  CHECK(k.uses_hardware());
  CHECK(Keyring(dir.path, &tpm).unlock("correct horse", kMax) == R::Ok);
  CHECK(Keyring(dir.path, &tpm).unlock("wrong horse", kMax) == R::Wrong);
}
