// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "platform/tpm.h"

#include <cstdio>
#include <stdexcept>
#include <system_error>

#ifdef _WIN32
#  include <windows.h>
#  include <tbs.h>
#else
#  include <cerrno>
#  include <cstring>
#  include <fcntl.h>
#  include <poll.h>
#  include <sys/socket.h>
#  include <sys/stat.h>
#  include <sys/un.h>
#  include <unistd.h>
#endif

namespace nexopass {

namespace {

// Names and values from "TPM 2.0 Library, Part 2: Structures".
constexpr std::uint16_t TPM_ST_NO_SESSIONS = 0x8001, TPM_ST_SESSIONS = 0x8002;
constexpr std::uint32_t TPM_CC_CreatePrimary = 0x131, TPM_CC_Create = 0x153, TPM_CC_Load = 0x157,
                        TPM_CC_Unseal = 0x15e, TPM_CC_FlushContext = 0x165, TPM_CC_GetRandom = 0x17b;
constexpr std::uint32_t TPM_RH_OWNER = 0x40000001, TPM_RS_PW = 0x40000009;
constexpr std::uint16_t TPM_ALG_AES = 0x06, TPM_ALG_KEYEDHASH = 0x08, TPM_ALG_SHA256 = 0x0b, TPM_ALG_NULL = 0x10,
                        TPM_ALG_ECC = 0x23, TPM_ALG_CFB = 0x43, TPM_ECC_NIST_P256 = 0x03;
enum : std::uint32_t {
  kFixedTpm = 1u << 1, kFixedParent = 1u << 4, kSensitiveDataOrigin = 1u << 5, kUserWithAuth = 1u << 6,
  kNoDictionaryAttack = 1u << 10, kRestricted = 1u << 16, kDecrypt = 1u << 17,
};
constexpr std::size_t kHeader = 10, kMaxAnswer = 4096;

template <class Buffer>
class Writer {
 public:
  Writer &u8(std::uint8_t v) { out.push_back(v); return *this; }
  Writer &u16(std::size_t v) { return u8(static_cast<std::uint8_t>(v >> 8)).u8(static_cast<std::uint8_t>(v)); }
  Writer &u32(std::uint32_t v) { return u16(v >> 16).u16(v & 0xffff); }
  Writer &raw(View v) { out.insert(out.end(), v.begin(), v.end()); return *this; }
  /// A TPM2B: a length in 2 bytes, then the data.
  Writer &sized(View v) {
    if (v.size() > 0xffff) throw std::length_error("Too long for the TPM");
    return u16(v.size()).raw(v);
  }
  Buffer out;
};

class Reader {
 public:
  explicit Reader(View v) : left_(v) {}
  View take(std::size_t n) {
    if (n > left_.size()) throw std::runtime_error("The TPM's answer is too short");
    const View v = left_.first(n);
    left_ = left_.subspan(n);
    return v;
  }
  std::uint16_t u16() { const View v = take(2); return static_cast<std::uint16_t>(v[0] << 8 | v[1]); }
  std::uint32_t u32() { const std::uint32_t high = u16(); return high << 16 | u16(); }
  View sized() { return take(u16()); }
  View rest() const { return left_; }

 private:
  View left_;
};

/// The TCG's template for a P-256 storage key. The chip makes the same key
/// from it every time, so nothing has to be kept in its memory.
Bytes storage_template() {
  Writer<Bytes> w;
  w.u16(TPM_ALG_ECC).u16(TPM_ALG_SHA256)
      .u32(kFixedTpm | kFixedParent | kSensitiveDataOrigin | kUserWithAuth | kNoDictionaryAttack | kRestricted | kDecrypt)
      .u16(0)                                          // no policy
      .u16(TPM_ALG_AES).u16(128).u16(TPM_ALG_CFB)      // protects its children
      .u16(TPM_ALG_NULL).u16(TPM_ECC_NIST_P256).u16(TPM_ALG_NULL)
      .u16(0).u16(0);                                  // x and y: no extra seed
  return w.out;
}

Bytes sealed_template() {
  Writer<Bytes> w;
  w.u16(TPM_ALG_KEYEDHASH).u16(TPM_ALG_SHA256)
      .u32(kFixedTpm | kFixedParent | kUserWithAuth | kNoDictionaryAttack)
      .u16(0).u16(TPM_ALG_NULL).u16(0);
  return w.out;
}

#ifdef _WIN32

class WindowsTransport : public TpmTransport {
 public:
  WindowsTransport() {
    TBS_CONTEXT_PARAMS2 p{};
    p.version = TBS_CONTEXT_VERSION_TWO;
    p.includeTpm20 = 1;
    if (Tbsi_Context_Create(reinterpret_cast<PCTBS_CONTEXT_PARAMS>(&p), &context_) != TBS_SUCCESS) {  // documented way to pass version 2
      throw std::runtime_error("No TPM 2.0");
    }
  }
  ~WindowsTransport() override { Tbsip_Context_Close(context_); }
  WindowsTransport(const WindowsTransport &) = delete;
  WindowsTransport &operator=(const WindowsTransport &) = delete;
  Bytes send(View command) override {
    Bytes answer(kMaxAnswer);
    UINT32 size = static_cast<UINT32>(answer.size());
    if (Tbsip_Submit_Command(context_, TBS_COMMAND_LOCALITY_ZERO, TBS_COMMAND_PRIORITY_NORMAL, command.data(),
                             static_cast<UINT32>(command.size()), answer.data(), &size) != TBS_SUCCESS) {
      throw std::runtime_error("The TPM doesn't answer");
    }
    answer.resize(size);
    return answer;
  }

 private:
  TBS_HCONTEXT context_ = nullptr;
};

#else

class DeviceTransport : public TpmTransport {
 public:
  explicit DeviceTransport(const std::string &path) {
    struct stat info {};
    if (stat(path.c_str(), &info) != 0) fail("No TPM");
    if (S_ISSOCK(info.st_mode)) {
      sockaddr_un address{};
      address.sun_family = AF_UNIX;
      if (path.size() >= sizeof address.sun_path) throw std::runtime_error("The TPM socket's path is too long");
      std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
      fd_ = socket(AF_UNIX, SOCK_STREAM, 0);
      if (fd_ < 0) fail("Could not open the TPM");
      if (connect(fd_, reinterpret_cast<const sockaddr *>(&address), sizeof address) != 0) {  // the sockets API wants this cast
        const int error = errno;
        close(fd_);
        errno = error;
        fail("Could not open the TPM");
      }
    } else {
      fd_ = open(path.c_str(), O_RDWR | O_CLOEXEC);
      if (fd_ < 0) fail("Could not open the TPM");
    }
  }
  ~DeviceTransport() override { close(fd_); }
  DeviceTransport(const DeviceTransport &) = delete;
  DeviceTransport &operator=(const DeviceTransport &) = delete;

  Bytes send(View command) override {
    // The device takes a command only in one piece.
    ssize_t n;
    do n = write(fd_, command.data(), command.size()); while (n < 0 && errno == EINTR);
    if (n != static_cast<ssize_t>(command.size())) fail("Could not write to the TPM");
    constexpr int kTimeoutMs = 30'000;  // making a key takes seconds on slow chips
    pollfd ready{fd_, POLLIN, 0};
    int r;
    do r = poll(&ready, 1, kTimeoutMs); while (r < 0 && errno == EINTR);
    if (r <= 0) throw std::runtime_error("The TPM doesn't answer");
    Bytes answer(kMaxAnswer);
    do n = read(fd_, answer.data(), answer.size()); while (n < 0 && errno == EINTR);
    if (n <= 0) fail("Could not read from the TPM");
    answer.resize(static_cast<std::size_t>(n));
    return answer;
  }

 private:
  [[noreturn]] static void fail(const char *what) { throw std::system_error(errno, std::generic_category(), what); }
  int fd_ = -1;
};

#endif

}  // namespace

/// A key inside the chip, removed from its small memory at the end.
class Tpm::Loaded {
 public:
  Loaded(Tpm &tpm, std::uint32_t handle) : tpm_(tpm), handle_(handle) {}
  ~Loaded() {
    Writer<Bytes> w;
    w.u32(handle_);
    try {
      tpm_.call(TPM_CC_FlushContext, {}, false, w.out);
    } catch (const std::exception &) {
      // The system's TPM manager removes it when the device is closed.
    }
  }
  Loaded(const Loaded &) = delete;
  Loaded &operator=(const Loaded &) = delete;
  std::uint32_t handle() const { return handle_; }

 private:
  Tpm &tpm_;
  std::uint32_t handle_;
};

Tpm::Tpm(std::unique_ptr<TpmTransport> transport) : transport_(std::move(transport)) {
  Writer<Bytes> w;
  w.u16(1);
  call(TPM_CC_GetRandom, {}, false, w.out);  // Does it answer at all?
}

/// Returns what follows the header: handles, sizes and parameters.
Secret Tpm::call(std::uint32_t command, const std::vector<std::uint32_t> &handles, bool authorize, View parameters) {
  Writer<Secret> body;
  for (const std::uint32_t h : handles) body.u32(h);
  if (authorize) {
    Writer<Bytes> session;
    session.u32(TPM_RS_PW).u16(0).u8(0).u16(0);  // an empty password
    body.u32(static_cast<std::uint32_t>(session.out.size())).raw(session.out);
  }
  body.raw(parameters);
  Writer<Secret> w;
  w.u16(authorize ? TPM_ST_SESSIONS : TPM_ST_NO_SESSIONS).u32(static_cast<std::uint32_t>(kHeader + body.out.size())).u32(command).raw(body.out);

  const Bytes answer = transport_->send(w.out);
  Reader r(answer);
  r.u16();
  const std::uint32_t size = r.u32(), code = r.u32();
  if (code != 0) {
    char text[48];
    std::snprintf(text, sizeof text, "TPM error 0x%03x", static_cast<unsigned>(code));
    throw std::runtime_error(text);
  }
  if (size != answer.size()) throw std::runtime_error("The TPM's answer is cut off");
  return {r.rest().begin(), r.rest().end()};
}

Tpm::Loaded Tpm::storage_key() {
  Writer<Bytes> w;
  Writer<Bytes> sensitive;
  sensitive.u16(0).u16(0);  // no password, no data
  w.sized(sensitive.out).sized(storage_template()).u16(0).u32(0);
  const Secret answer = call(TPM_CC_CreatePrimary, {TPM_RH_OWNER}, true, w.out);
  return Loaded(*this, Reader(answer).u32());
}

Bytes Tpm::seal(View secret) {
  const Loaded parent = storage_key();
  Writer<Secret> sensitive;
  sensitive.u16(0).sized(secret);
  Writer<Secret> w;
  w.sized(sensitive.out).sized(sealed_template()).u16(0).u32(0);
  const Secret answer = call(TPM_CC_Create, {parent.handle()}, true, w.out);
  Reader r(answer);
  r.u32();  // size of the parameters
  Writer<Bytes> blob;
  const View hidden = r.sized(), open = r.sized();
  blob.sized(hidden).sized(open);
  return blob.out;
}

Secret Tpm::unseal(View blob) {
  Reader check(blob);
  check.sized();
  check.sized();
  if (!check.rest().empty()) throw std::runtime_error("The TPM data is damaged");
  const Loaded parent = storage_key();
  const Loaded item(*this, Reader(call(TPM_CC_Load, {parent.handle()}, true, blob)).u32());
  const Secret answer = call(TPM_CC_Unseal, {item.handle()}, true, {});
  Reader r(answer);
  r.u32();
  const View secret = r.sized();
  return {secret.begin(), secret.end()};
}

#ifdef _WIN32

std::unique_ptr<TpmTransport> open_tpm_device(const std::string &) { return std::make_unique<WindowsTransport>(); }

Hardware find_hardware() {
  try {
    return {HardwareState::Ready, std::make_unique<Tpm>(open_tpm_device(""))};
  } catch (const std::exception &) {
    return {};
  }
}

#else

std::unique_ptr<TpmTransport> open_tpm_device(const std::string &path) { return std::make_unique<DeviceTransport>(path); }

Hardware find_hardware() {
  Hardware out;
  // tpmrm0 shares the chip between programs; the BSDs have only tpm0.
  for (const char *path : {"/dev/tpmrm0", "/dev/tpm0"}) {
    try {
      return {HardwareState::Ready, std::make_unique<Tpm>(open_tpm_device(path))};
    } catch (const std::system_error &e) {
      if (e.code().value() == EACCES || e.code().value() == EPERM) out.state = HardwareState::NoAccess;
    } catch (const std::exception &) {
      // Not a TPM 2.0.
    }
  }
  return out;
}

#endif

}  // namespace nexopass
