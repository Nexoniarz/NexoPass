// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The site list of one account. It holds no passwords, only what is needed to
// make them again from the master.
#pragma once

#include "core/files.h"
#include "core/passwords.h"

#include <functional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace nexopass {

/// One version of one site. Without `until` it is the current one.
struct Record {
  std::string site, user;
  int version = 1;
  std::string mode, since, until;
  bool current() const { return until.empty(); }
  bool same_site(const Record &o) const { return site == o.site && user == o.user; }
  std::string label() const;
  bool operator==(const Record &) const = default;
};
using Records = std::vector<Record>;

/// How the list is stored: the script's OpenPGP file, or the phone's AES-GCM one.
enum class Format { Pgp, Aes };
const char *vault_file_name(Format f);
Bytes encode_vault(Format f, View key, std::string_view text);
std::optional<Secret> decode_vault(Format f, View key, View data);

/// Plain text form, shared by the vault, the script and export files.
std::string records_text(const Records &records);
Records parse_records(std::string_view text);

/// The same version of a site has two password formats: nobody can tell which is right.
struct FormatConflict : std::runtime_error { using std::runtime_error::runtime_error; };
/// Union of two lists: the highest version is current, lower ones are archived.
Records merge_records(const Records &a, const Records &b);

/// Sites with a similar name, when this one isn't on the list. Finds typos.
Records similar_sites(std::string_view site, std::string_view user, const Records &current);

/// Local date as YYYY-MM-DD.
std::string today();

/// Another window changed or removed the entry first.
struct ChangedElsewhere : std::runtime_error { ChangedElsewhere() : runtime_error("The entry was changed in another window") {} };

class Vault {
 public:
  enum class Opened {
    Ok,
    Restored,  ///< the file was damaged, the previous one was put back
    Damaged,   ///< the key is right, but the file and its backup can't be read
    WrongKey,
    Missing,
  };

  Vault(fs::path folder, Secret key, Format format);

  /// False when there is a vault already; it is never replaced.
  bool create();
  /// A wrong key and a damaged file look the same to the cipher. Other files
  /// under the same key tell them apart. `key_is_right`: it opened this before.
  Opened open(bool key_is_right = false);

  const Records &records() const { return records_; }
  Records current() const;

  // Each change is made to what is on the disk now, not to what was read at unlock.
  Record add(const std::string &site, const std::string &user, int version, const Mode &mode);
  Record rotate(const Record &old, const Mode &mode);
  void remove_version(const Record &r);
  void remove_site(const Record &r);
  /// Returns how many versions were new.
  int merge_in(const Records &other);

  /// Favorites and dismissed alerts: only on this device, in a file of their own.
  std::set<std::string> read_options() const;
  void toggle_option(const std::string &id);
  static std::string favorite_id(const Record &r);
  static std::string dismissal_id(const Record &r, std::string_view domain, std::string_view date);

 private:
  void edit(const std::function<Records(Records)> &change);
  std::optional<Records> read(const fs::path &path) const;
  void restore_backup();

  fs::path folder_, file_, backup_, options_file_;
  Secret key_, options_key_;
  Format format_;
  Records records_;
};

}  // namespace nexopass
