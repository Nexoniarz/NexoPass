// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Files that survive crashes, power cuts and a second NexoPass window.
#pragma once

#include "core/crypto.h"

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>

namespace nexopass {

namespace fs = std::filesystem;

/// Empty when the file isn't there. Throws std::runtime_error when it can't be read.
std::optional<Bytes> read_file(const fs::path &path);

/// Writes a private temporary file, puts it on the disk, then renames it.
void write_file(const fs::path &path, View data);
/// Same, but never replaces a file. False when there is one already.
bool create_file(const fs::path &path, View data);
/// How create_file() gives the finished file its name where hard links are
/// forbidden, as for every app on Android. Throws when the name is taken.
void publish_without_link(const fs::path &from, const fs::path &to);

/// Held while a file is read, changed and written. Works between threads,
/// between windows, and with the Kotlin app (both lock "<file>.lock").
class FileLock {
 public:
  explicit FileLock(const fs::path &file);
  ~FileLock();
  FileLock(const FileLock &) = delete;
  FileLock &operator=(const FileLock &) = delete;

 private:
  std::unique_lock<std::mutex> threads_;
#ifdef _WIN32
  void *handle_;
#else
  int fd_;
#endif
};

}  // namespace nexopass
