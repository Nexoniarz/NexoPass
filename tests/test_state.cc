// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "test.h"

#include "app/idle.h"
#include "app/state.h"
#include "core/openpgp.h"

using namespace nexopass;
using Stage = AppState::Stage;
using R = Keyring::Result;

namespace {

std::string resource(const char *name) { return text(read_file(fs::path(NEXOPASS_RESOURCES) / name).value()); }
AppState start(const fs::path &dir) {
  return AppState({dir / "data", dir / "config", dir / "desktop.conf"}, resource("eff_large_wordlist.txt"), resource("breaches.tsv"), {});
}
constexpr const char *kPassword = "correct horse";

}  // namespace

TEST(state_first_run_to_second_start) {
  const TempDir dir;
  {
    AppState s = start(dir.path);
    CHECK(s.stage() == Stage::FirstRun);
    s.create_account("main", "Test Master  zmyslony");
    CHECK(s.stage() == Stage::NewPassword);
    s.set_password(kPassword);
    CHECK(s.stage() == Stage::Open);
    s.vault()->add("discord", "", 1, Mode{});
    s.create_account("work", "work master phrase here");
    CHECK_EQ(s.accounts().size(), 2u);
    s.rename_account("job");
    CHECK_EQ(s.account(), "job");
    CHECK_THROWS(std::runtime_error, s.rename_account("main"));
    s.lock();
    CHECK(s.stage() == Stage::Password);
  }
  AppState s = start(dir.path);
  CHECK(s.unlock("wrong horse") == R::Wrong);
  CHECK(s.unlock(kPassword) == R::Ok);
  CHECK_EQ(s.account(), "job");
  s.choose_account("main");
  CHECK_EQ(s.vault()->records().size(), 1u);
  CHECK_EQ(s.check_words(), "swiftly remarry");
  const Bytes file = s.export_list();
  CHECK_EQ(s.import_list(file).value_or(-1), 0);
  s.choose_account("job");
  CHECK(!s.import_list(file));
  s.detach_account();
  CHECK_EQ(s.account(), "main");
  s.detach_account();
  CHECK(s.stage() == Stage::FirstRun);
}

TEST(state_recovers_with_a_master) {
  const TempDir dir;
  AppState s = start(dir.path);
  s.create_account("main", "test master zmyslony");
  s.set_password(kPassword);
  s.lock();
  CHECK(s.unlock_with_master("main", "not the master") == Vault::Opened::WrongKey);
  CHECK(s.stage() == Stage::Password);
  CHECK(s.unlock_with_master("main", "TEST master zmyslony") == Vault::Opened::Ok);
  CHECK(s.stage() == Stage::NewPassword);
  s.set_password("another horse");
  s.lock();
  CHECK(s.unlock("another horse") == R::Ok);
}

TEST(state_old_kotlin_keyring) {
  for (const bool pin : {false, true}) {
    const TempDir dir;
    AppState first = start(dir.path);
    first.create_account("main", "test master zmyslony");
    const std::string salt = "00112233445566778899aabbccddeeff", secret = pin ? "123456" : kPassword;
    write_file(dir.path / "data/keyring.meta", view("method=" + std::string(pin ? "pin" : "password") + "\nsalt=" + salt + "\n"));
    write_file(dir.path / "data/keyring.gpg", openpgp::encrypt(hex(argon2id(view(secret), salt, 4, 18, 32)), view("main\x1ftest master zmyslony\n")));
    AppState s = start(dir.path);
    CHECK_EQ(s.old_pin(), std::string(pin ? "pin" : ""));
    CHECK(s.stage() == (pin ? Stage::Master : Stage::OldSecret));
    CHECK(s.unlock(secret) == R::Ok);
    CHECK(s.stage() == (pin ? Stage::NewPassword : Stage::Open));
    CHECK_EQ(fs::exists(dir.path / "data/keyring.gpg"), pin);
    if (pin) s.set_password(kPassword);
    CHECK(!fs::exists(dir.path / "data/keyring.gpg"));
  }
}

TEST(state_names_and_settings) {
  for (const char *good : {"main", "a", "work-2", "0_x"}) CHECK(AppState::valid_account_name(good));
  for (const char *bad : {"", "-a", "Main", "a/b", "..", "a b", "0123456789012345678901234567890123"}) CHECK(!AppState::valid_account_name(bad));
  const TempDir dir;
  write_file(dir.path / "config", view("# comment\nunknown=1\nclip_seconds=10\n"));
  AppState s = start(dir.path);
  CHECK_EQ(s.int_setting("clip_seconds", 30), 10);
  s.set_setting("clip_seconds", "60");
  s.set_setting("theme", "dark");
  CHECK_EQ(text(read_file(dir.path / "config").value()), "# comment\nunknown=1\nclip_seconds=60\n");
  CHECK_EQ(text(read_file(dir.path / "desktop.conf").value()), "theme=dark\n");
}

TEST(state_single_vault_becomes_an_account) {
  const TempDir dir;
  {
    AppState s = start(dir.path);
    s.create_account("main", "test master zmyslony");
    s.set_password(kPassword);
    s.vault()->add("discord", "", 1, Mode{});
  }
  const std::string name = vault_file_name(Format::Pgp);
  fs::rename(dir.path / "data/accounts/main" / name, dir.path / "data" / name);
  fs::remove_all(dir.path / "data/accounts");
  AppState s = start(dir.path);
  CHECK_EQ(s.accounts().size(), 1u);
  CHECK(s.unlock(kPassword) == R::Ok);
  CHECK_EQ(s.vault()->records().size(), 1u);

  // Never over an account that is there.
  write_file(dir.path / "data" / name, view("something else"));
  AppState again = start(dir.path);
  CHECK(again.unlock(kPassword) == R::Ok);
  CHECK(fs::exists(dir.path / "data" / name));
}

TEST(idle_first_event_after_sleep_locks) {
  using std::chrono::minutes;
  const Now start;
  const auto later = [&](int steady, int system) { return Now{start.steady + minutes(steady), start.system + minutes(system)}; };
  Idle idle;
  idle.restart(start);
  CHECK(idle.touch(minutes(5), later(4, 4)));
  CHECK(!idle.longer_than(minutes(5), later(8, 8)));
  CHECK(!idle.touch(minutes(5), later(5, 60)));  // slept: the steady clock stood still
  CHECK(idle.longer_than(minutes(5), later(5, 60)));  // and that touch didn't put it off
  CHECK(!idle.touch(minutes(5), later(9, 0)));  // the clock was set back
}
