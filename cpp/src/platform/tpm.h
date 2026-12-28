// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// TPM 2.0 without a library. Linux, the BSDs and Windows all pass the same raw
// commands to the chip; only the way to send them differs (Transport).
#pragma once

#include "platform/hardware_key.h"

namespace nexopass {

class TpmTransport {
 public:
  virtual ~TpmTransport() = default;
  virtual Bytes send(View command) = 0;
};

/// A device such as /dev/tpmrm0, or a Unix socket (swtpm, for tests).
/// Throws std::system_error.
std::unique_ptr<TpmTransport> open_tpm_device(const std::string &path);

/// The secret is sealed under the chip's storage key. It has no password of its
/// own on purpose: wrong guesses would lock the whole chip, and with it
/// disk encryption. The keyring needs the app password as well.
class Tpm : public HardwareKey {
 public:
  /// Throws std::runtime_error when it doesn't answer like a TPM 2.0.
  explicit Tpm(std::unique_ptr<TpmTransport> transport);
  std::uint8_t kind() const override { return kTpm2; }
  Bytes seal(View secret) override;
  Secret unseal(View blob) override;

 private:
  class Loaded;
  Secret call(std::uint32_t command, const std::vector<std::uint32_t> &handles, bool authorize, View parameters);
  Loaded storage_key();
  std::unique_ptr<TpmTransport> transport_;
};

}  // namespace nexopass
