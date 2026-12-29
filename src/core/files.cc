// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "core/files.h"

#include <cerrno>
#include <cstdio>
#include <stdexcept>
#include <system_error>

#ifdef _WIN32
#  include <windows.h>
#else
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

namespace nexopass {

namespace {

std::mutex &lock_mutex() {
  static std::mutex m;
  return m;
}

fs::path sibling(const fs::path &path, const std::string &suffix) {
  fs::path p = path;
  p += suffix;
  return p;
}

#ifdef _WIN32

[[noreturn]] void fail(const char *what) {
  throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), what);
}

// %APPDATA% is private to the user already, so no permissions are set here.
void write_new(const fs::path &path, View data) {
  HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f == INVALID_HANDLE_VALUE) fail("Could not create a file");
  bool good = true;
  while (good && !data.empty()) {
    DWORD done = 0;
    good = WriteFile(f, data.data(), static_cast<DWORD>(std::min<std::size_t>(data.size(), 1u << 20)), &done, nullptr) != 0;
    data = data.subspan(done);
  }
  good = good && FlushFileBuffers(f);
  const DWORD error = GetLastError();
  CloseHandle(f);
  SetLastError(error);
  if (!good) fail("Could not write a file");
}

void publish(const fs::path &from, const fs::path &to, bool replace) {
  if (!MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0))) fail("Could not save a file");
}

#else

constexpr mode_t kPrivateFile = 0600;
constexpr mode_t kPrivateDir = 0700;

[[noreturn]] void fail(const char *what) { throw std::system_error(errno, std::generic_category(), what); }

void write_new(const fs::path &path, View data) {
  const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, kPrivateFile);
  if (fd < 0) fail("Could not create a file");
  int error = 0;
  while (!error && !data.empty()) {
    const ssize_t n = write(fd, data.data(), data.size());
    if (n >= 0) data = data.subspan(static_cast<std::size_t>(n));
    else if (errno != EINTR) error = errno;
  }
  if (!error && fsync(fd) != 0) error = errno;
  if (close(fd) != 0 && !error) error = errno;
  if (error) {
    errno = error;
    fail("Could not write a file");
  }
}

/// The new name itself must reach the disk, too.
void sync_dir(const fs::path &dir) {
  const int fd = open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (fd < 0) return;  // Some file systems don't allow it; the data is safe already.
  fsync(fd);
  close(fd);
}

void publish(const fs::path &from, const fs::path &to, bool replace) {
  if (replace) {
    if (rename(from.c_str(), to.c_str()) != 0) fail("Could not save a file");
  } else {
    if (link(from.c_str(), to.c_str()) == 0) unlink(from.c_str());
    else if (errno == EEXIST) fail("Could not save a file");
    else publish_without_link(from, to);
  }
  sync_dir(to.parent_path());
}

#endif

/// Every directory that is missing gets created for the user alone, not only
/// the last one: the names in between are account names.
void make_dirs(const fs::path &dir) {
  if (dir.empty() || fs::is_directory(dir)) return;
#ifdef _WIN32
  fs::create_directories(dir);
#else
  make_dirs(dir.parent_path());
  if (mkdir(dir.c_str(), kPrivateDir) != 0 && errno != EEXIST) fail("Could not create a directory");
#endif
}

void save(const fs::path &path, View data, bool replace) {
  make_dirs(path.parent_path());
  const fs::path tmp = sibling(path, "." + hex(random_bytes(8)) + ".tmp");
  try {
    write_new(tmp, data);
    publish(tmp, path, replace);
  } catch (...) {
    std::error_code ignored;
    fs::remove(tmp, ignored);
    throw;
  }
}

}  // namespace

std::optional<Bytes> read_file(const fs::path &path) {
  if (!fs::is_regular_file(path)) return std::nullopt;
#ifdef _WIN32
  std::FILE *f = _wfopen(path.c_str(), L"rb");
#else
  std::FILE *f = std::fopen(path.c_str(), "rbe");
#endif
  if (!f) throw std::system_error(errno, std::generic_category(), "Could not open a file");
  Bytes out;
  std::uint8_t buffer[1 << 14];
  std::size_t n;
  while ((n = std::fread(buffer, 1, sizeof buffer, f)) > 0) out.insert(out.end(), buffer, buffer + n);
  const bool bad = std::ferror(f) != 0;
  std::fclose(f);
  if (bad) throw std::runtime_error("Could not read a file");
  return out;
}

void publish_without_link(const fs::path &from, const fs::path &to) {
#ifdef _WIN32
  publish(from, to, false);
#else
  // The empty file takes the name, or fails if it is taken; then the data replaces it at once.
  const int fd = open(to.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, kPrivateFile);
  if (fd < 0) fail("Could not save a file");
  close(fd);
  if (rename(from.c_str(), to.c_str()) != 0) {
    const int error = errno;
    unlink(to.c_str());
    errno = error;
    fail("Could not save a file");
  }
#endif
}

void write_file(const fs::path &path, View data) { save(path, data, true); }

bool create_file(const fs::path &path, View data) {
  if (fs::exists(path)) return false;
  try {
    save(path, data, false);
  } catch (const std::system_error &) {
    if (fs::exists(path)) return false;  // Somebody was faster.
    throw;
  }
  return true;
}

#ifdef _WIN32

FileLock::FileLock(const fs::path &file) : threads_(lock_mutex()) {
  make_dirs(file.parent_path());
  handle_ = CreateFileW(sibling(file, ".lock").c_str(), GENERIC_READ | GENERIC_WRITE,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (handle_ == INVALID_HANDLE_VALUE) fail("Could not open a lock file");
  OVERLAPPED at{};
  if (!LockFileEx(handle_, LOCKFILE_EXCLUSIVE_LOCK, 0, MAXDWORD, MAXDWORD, &at)) {
    CloseHandle(handle_);
    fail("Could not lock a file");
  }
}

FileLock::~FileLock() { CloseHandle(handle_); }

#else

FileLock::FileLock(const fs::path &file) : threads_(lock_mutex()) {
  make_dirs(file.parent_path());
  fd_ = open(sibling(file, ".lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, kPrivateFile);
  if (fd_ < 0) fail("Could not open a lock file");
  struct flock all {};
  all.l_type = F_WRLCK;
  all.l_whence = SEEK_SET;
  while (fcntl(fd_, F_SETLKW, &all) != 0) {
    if (errno == EINTR) continue;
    const int error = errno;
    close(fd_);
    errno = error;
    fail("Could not lock a file");
  }
}

FileLock::~FileLock() { close(fd_); }

#endif

}  // namespace nexopass
