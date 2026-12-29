// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Expected passwords come from the nexopass script. If any of them changes,
// every user's passwords change: never "fix" a test by editing the values.
#include "test.h"

#include <random>

#include "core/breaches.h"
#include "core/lowercase.h"
#include "core/openpgp.h"
#include "core/passwords.h"
#include "core/vault.h"

using namespace nexopass;

namespace {

const std::vector<std::string> &words() {
  static const auto w = load_words(text(read_file(fs::path(NEXOPASS_RESOURCES) / "eff_large_wordlist.txt").value()));
  return w;
}
std::string password(std::string_view master, const char *site, const char *user, int version, const char *mode) {
  return make_password(view(master), words(), site, user, version, Mode::parse(mode).value());
}
constexpr std::string_view kMaster = "test master zmyslony";
Secret key(std::uint8_t first = 1) { Secret k(kKeySize, 7); k[0] = first; return k; }

}  // namespace

TEST(passwords_match_the_script) {
  CHECK_EQ(normalize_master("  Test  Master\tZmyslony "), kMaster);
  CHECK_EQ(normalize_master("ĄŚĆ  Żółw SYNAPSE"), "ąść żółw synapse");
  CHECK_EQ(check_words(view(kMaster), words()), "swiftly remarry");
  CHECK_EQ(password(kMaster, "discord", "", 1, "words"), "Gnat-Timing-Green-Myth-Guileless3");
  CHECK_EQ(password(kMaster, "discord", "", 2, "words"), "Unsaved-Outsell-Appear-Perplexed-Cringe5");
  CHECK_EQ(password(kMaster, "discord", "", 3, "chars20"), "t=sYCgU2W5e!Y*37tKyj");
  CHECK_EQ(password(kMaster, "allegro", "", 1, "chars16"), "UQSFpi=5t=Tt&@CA");
  CHECK_EQ(password(kMaster, "allegro", "drugie", 1, "words"), "Reference-Map-Garnet-Pantry-Headset8");
  CHECK_EQ(password(kMaster, "steam", "", 1, "words7"), "Survivor-Ooze-Afflicted-Activity-Passivism-Obstinate-Childless9");
  CHECK_EQ(password(kMaster, "discord", "", 2, "words10"), "Crowbar-Scolding-Richness-Onscreen-Recall-Empathy-Kleenex-Malt-Entourage-Edging2");
  CHECK_EQ(check_words(view("work master phrase here"), words()), "legible lively");
  CHECK_EQ(password("work master phrase here", "github", "", 1, "words"), "Capillary-Hush-Angelfish-Moonshine-Aloha8");
}

TEST(modes) {
  for (const char *good : {"words", "words6", "words15", "chars12", "chars64"}) CHECK_EQ(Mode::parse(good).value().str(), good);
  CHECK_EQ(Mode::parse("words5").value().str(), "words");
  for (const char *bad : {"", "words4", "words16", "chars", "chars11", "chars65", "charsfoo", "words 6", "words-6", "chars99999999999"}) CHECK(!Mode::parse(bad));
  CHECK_EQ(password(kMaster, "example", "", 1, "chars12").size(), 12u);
  CHECK_EQ(password(kMaster, "example", "", 1, "chars64").size(), 64u);
}

TEST(site_names) {
  const std::vector<std::pair<const char *, const char *>> good = {
      {"https://www.Discord.com/login", "discord"}, {"allegro.pl", "allegro"}, {"onet.com.pl", "onet"},
      {"store.steampowered.com", "steampowered"}, {"user@mail.example.com:443/x", "example"}, {"my-site-pl", "my-site-pl"}};
  for (const auto &[raw, want] : good) CHECK_EQ(normalize_site(raw).value_or("-"), want);
  for (const char *bad : {"", "a..b", "ąę.pl", ".", "a b"}) CHECK(!normalize_site(bad));
  CHECK_EQ(distinct_site("https://bank.co.nz/login").value_or("-"), "bank-co-nz");
  CHECK_EQ(distinct_site("192.168.1.1").value_or("-"), "192-168-1-1");
  CHECK_EQ(distinct_site("someone.github.io").value_or("-"), "someone-github-io");
  for (const char *fine : {"github.com", "allegro.pl", "onet.com.pl", "discord", "my-site-pl", ""}) CHECK(!distinct_site(fine));
  CHECK(!normalize_user("a\x01" "b"));
  CHECK_EQ(normalize_user(" Bob@Example.test ").value(), "bob@example.test");
}

TEST(lowercase_is_javas) {
  // SHA-256 over the UTF-8 of Character.toLowerCase(c) for every c that is not a surrogate, from Java 17.
  std::string all;
  for (std::uint32_t c = 0; c <= 0x10ffff; c++) {
    if (c >= 0xd800 && c <= 0xdfff) continue;
    if (c < 0x80) all += static_cast<char>(c);
    else if (c < 0x800) { all += static_cast<char>(0xc0 | c >> 6); all += static_cast<char>(0x80 | (c & 0x3f)); }
    else if (c < 0x10000) { all += static_cast<char>(0xe0 | c >> 12); all += static_cast<char>(0x80 | (c >> 6 & 0x3f)); all += static_cast<char>(0x80 | (c & 0x3f)); }
    else { all += static_cast<char>(0xf0 | c >> 18); all += static_cast<char>(0x80 | (c >> 12 & 0x3f)); all += static_cast<char>(0x80 | (c >> 6 & 0x3f)); all += static_cast<char>(0x80 | (c & 0x3f)); }
  }
  CHECK_EQ(hex(sha256(view(lowercase(all)))), JAVA_LOWERCASE_SHA256);
  CHECK_EQ(lowercase("\xff" "A\xc4"), "\xff" "a\xc4");
}

TEST(master_strength_counts_real_words) {
  CHECK(master_strength("aaaa aaaa aaaa") == Strength::TooShort);
  CHECK(master_strength("a a a a a aaa") == Strength::TooShort);
  CHECK(master_strength("correct horse battery") == Strength::Minimum);
  CHECK(master_strength(new_master(words())) >= Strength::Recommended);
}

TEST(openpgp_round_trip_and_damage) {
  for (const std::size_t n : {0u, 1u, 191u, 192u, 8383u, 8384u, 100000u}) {
    const Bytes plain(n, 'x');
    const Bytes file = openpgp::encrypt("pass", plain);
    const auto back = openpgp::decrypt("pass", file);
    CHECK(back && std::equal(back->begin(), back->end(), plain.begin(), plain.end()));
    CHECK(!openpgp::decrypt("other", file));
  }
  const Bytes file = openpgp::encrypt("pass", view("hello"));
  for (std::size_t i = 0; i < file.size(); i++) {
    Bytes bad = file;
    bad[i] ^= 1;
    const auto r = openpgp::decrypt("pass", bad);
    CHECK(!r || text(*r) == "hello");  // some header bits don't matter
    CHECK(!openpgp::decrypt("pass", View(file).first(i)));
  }
}

TEST(vault_two_windows) {
  for (const Format f : {Format::Pgp, Format::Aes}) {
    const TempDir dir;
    CHECK(Vault(dir.path, key(), f).create());
    CHECK(!Vault(dir.path, key(), f).create());
    Vault one(dir.path, key(), f), two(dir.path, key(), f);
    CHECK(one.open() == Vault::Opened::Ok && two.open() == Vault::Opened::Ok);
    two.add("second", "", 1, Mode{});
    const Record r = one.add("first", "bob", 1, Mode{});
    CHECK_EQ(one.records().size(), 2u);
    CHECK_THROWS(ChangedElsewhere, two.add("first", "bob", 1, Mode{}));
    two.remove_site(r);
    CHECK_THROWS(ChangedElsewhere, one.rotate(r, Mode{}));
    const Record old = two.current().at(0);
    two.rotate(old, Mode{false, 20});
    CHECK(one.open() == Vault::Opened::Ok);
    CHECK_EQ(one.current().at(0).version, 2);
    CHECK_EQ(one.current().at(0).mode, "chars20");
  }
}

TEST(vault_damage) {
  const TempDir dir;
  const fs::path file = dir.path / "vault.gpg";
  Vault v(dir.path, key(), Format::Pgp);
  CHECK(v.open() == Vault::Opened::Missing);
  v.create();
  v.open();
  v.add("one", "", 1, Mode{});
  v.add("two", "", 1, Mode{});
  write_file(file, {});
  CHECK(Vault(dir.path, key(9), Format::Pgp).open() == Vault::Opened::WrongKey);
  CHECK_EQ(fs::file_size(file), 0u);  // a wrong key touches nothing
  CHECK(v.open() == Vault::Opened::Restored);
  CHECK_EQ(v.records().size(), 1u);
  CHECK(fs::exists(dir.path / "vault.gpg.damaged"));
  CHECK(v.open() == Vault::Opened::Ok);

  v.toggle_option("star:x");
  write_file(file, view("garbage"));
  fs::remove(dir.path / "vault.gpg.bak");
  CHECK(v.open() == Vault::Opened::Damaged);  // the options prove the key
  CHECK(Vault(dir.path, key(9), Format::Pgp).open() == Vault::Opened::WrongKey);
  CHECK_THROWS(std::runtime_error, v.add("x", "", 1, Mode{}));
  CHECK_EQ(text(read_file(file).value()), "garbage");
}

TEST(files_are_created_without_hard_links) {
  const TempDir dir;
  const fs::path from = dir.path / "new.tmp", to = dir.path / "vault";
  write_file(from, view("one"));
  publish_without_link(from, to);
  CHECK_EQ(text(read_file(to).value()), "one");
  CHECK(!fs::exists(from));
  write_file(from, view("two"));
  CHECK_THROWS(std::system_error, publish_without_link(from, to));
  CHECK_EQ(text(read_file(to).value()), "one");
  fs::remove(from);
  fs::remove(to);
  CHECK_THROWS(std::system_error, publish_without_link(from, to));
  CHECK(!fs::exists(to));  // no empty file stays behind
}

TEST(directories_are_private) {
#ifndef _WIN32
  const TempDir dir;
  write_file(dir.path / "a/b/file", view("x"));
  for (const char *d : {"a", "a/b"}) CHECK(fs::status(dir.path / d).permissions() == fs::perms::owner_all);
#endif
}

TEST(merge_and_parse) {
  const Record r{"example", "work", 1, "words", "2026-12-01", ""};
  CHECK(merge_records({r}, {r}) == Records{r});
  Record other = r;
  other.mode = "chars20";
  CHECK_THROWS(FormatConflict, merge_records({r}, {other}));
  Record next = r;
  next.version = 2;
  next.since = "2026-12-05";
  const Records m = merge_records({r}, {next});
  CHECK_EQ(m.size(), 2u);
  CHECK_EQ(m[0].until, "2026-12-05");
  CHECK(m[1].current());
  CHECK(parse_records(records_text(m)) == m);
  CHECK(parse_records("nonsense\nBad.Site\x1f\x1f" "1\x1fwords\x1f\x1f\nok\x1f\x1f" "99999999999\x1fwords\x1f\x1f\n").empty());
  CHECK_EQ(similar_sites("discrod", "", {{"discord", "", 1, "words", "", ""}}).size(), 1u);
}

/// Answers from the network, broken in every way: an error is fine, a crash or
/// a password called safe because of a cut answer is not.
TEST(breach_answers_survive_garbage) {
  constexpr int kRounds = 20'000;
  const std::string suffix(35, 'A');
  const std::string range = "0018A45C4D1DEF81644B54AB7F969B88D65:10\r\n" + suffix + ":3\r\n011053FD0102E94D6AE2F8B83D76FAF94F6:0\r\n";
  const std::string json = R"([{"Domain":"a.com","BreachDate":"2024-01-02","IsVerified":true,"DataClasses":["Passwords"]}])";
  const std::string tsv = "2026-01-01\na.com\t2024-01-02\n";
  std::mt19937 random(1);  // always the same, so that a failure comes back
  const auto pick = [&](std::size_t n) { return static_cast<std::size_t>(random() % n); };
  for (int i = 0; i < kRounds; i++) {
    for (const std::string *good : {&range, &json, &tsv}) {
      std::string s = *good;
      for (std::size_t n = 1 + pick(4); n > 0 && !s.empty(); n--) {
        const std::size_t at = pick(s.size());
        switch (pick(4)) {
          case 0: s[at] = static_cast<char>(random()); break;
          case 1: s.erase(at, 1 + pick(20)); break;
          case 2: s.insert(at, s.substr(pick(s.size()), 30)); break;
          default: s.resize(at); break;
        }
      }
      try {
        if (good == &range) CHECK(count_in_range(s, suffix) >= 0);
        else if (good == &json) (void)catalogue_to_tsv(s, "2026-01-01", 1);
        else (void)BreachIndex(s);
      } catch (const std::runtime_error &) {
      }
    }
  }
  CHECK_EQ(count_in_range(range, suffix), 3);
  CHECK_EQ(count_in_range(range, "011053FD0102E94D6AE2F8B83D76FAF94F6"), 0);
  CHECK_THROWS(std::runtime_error, count_in_range("", suffix));
  CHECK_THROWS(std::runtime_error, count_in_range("<html>", suffix));
  CHECK_THROWS(std::runtime_error, count_in_range(suffix + ":-1", suffix));
  CHECK_THROWS(std::runtime_error, count_in_range(suffix.substr(0, 20) + ":3", suffix));  // cut in the middle
}

TEST(options) {
  const TempDir dir;
  const Vault v(dir.path, key(), Format::Pgp);
  Vault w(dir.path, key(), Format::Pgp);
  w.toggle_option("a");
  w.toggle_option("b");
  w.toggle_option("a");
  CHECK(v.read_options() == std::set<std::string>{"b"});
  CHECK_THROWS(std::runtime_error, Vault(dir.path, key(9), Format::Pgp).read_options());
}

TEST(breaches) {
  const std::string json = R"([
    {"Domain":"Example.com","BreachDate":"2025-01-02","IsVerified":true,"DataClasses":["Passwords"]},
    {"Domain":"example.com","BreachDate":"2026-03-04","IsVerified":true,"DataClasses":["Passwords"]},
    {"Domain":"spam.com","BreachDate":"2026-01-01","IsVerified":true,"IsSpamList":true,"DataClasses":["Passwords"]},
    {"Domain":"unverified.com","BreachDate":"2026-01-01","IsVerified":false,"DataClasses":["Passwords"]},
    {"Domain":"names.com","BreachDate":"2026-01-01","IsVerified":true,"DataClasses":["Names"]},
    {"Domain":"","BreachDate":"2026-01-01","IsVerified":true,"DataClasses":["Passwords"]}])";
  const std::string tsv = catalogue_to_tsv(json, "2026-12-28", 1);
  CHECK_EQ(tsv, "2026-12-28\nexample.com\t2026-03-04\n");
  const BreachIndex index(tsv);
  const BreachReport report = index.reports("example").at(0);
  CHECK(report.concerns({"example", "", 1, "words", "2026-03-04", ""}));
  CHECK(!report.concerns({"example", "", 1, "words", "2026-03-05", ""}));
  CHECK(report.concerns({"example", "", 1, "words", "unknown", ""}));
  CHECK(index.reports("other").empty());
  for (const char *bad : {"", "<html>", "{}", "[1]", "null"}) CHECK_THROWS(std::runtime_error, catalogue_to_tsv(bad, "2026-12-28", 0));
  CHECK_THROWS(std::runtime_error, catalogue_to_tsv(json, "2026-12-28"));
  CHECK_THROWS(std::runtime_error, BreachIndex("<html>"));
  CHECK(BreachIndex(text(read_file(fs::path(NEXOPASS_RESOURCES) / "breaches.tsv").value())).size() > 300);

  CHECK_EQ(range_query("password").prefix, "5BAA6");
  const std::string answer = "0018A45C4D1DEF81644B54AB7F969B88D65:12\r\n00D4F6E8FA6EECAD2A3AA415EEC418D38EC:0\r\n";
  CHECK_EQ(count_in_range(answer, "0018A45C4D1DEF81644B54AB7F969B88D65"), 12);
  CHECK_EQ(count_in_range(answer, "00D4F6E8FA6EECAD2A3AA415EEC418D38EC"), 0);
  CHECK_EQ(count_in_range(answer, "FFFF"), 0);
  CHECK_THROWS(std::runtime_error, count_in_range("<html>", "FFFF"));
  CHECK_THROWS(std::runtime_error, count_in_range("", "FFFF"));
}
