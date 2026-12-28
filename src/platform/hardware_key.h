// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// A secret that only this device can open: the TPM on a PC, the key store on
// a phone.
#pragma once

#include "core/crypto.h"

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

namespace nexopass {

class HardwareKey {
 public:
  virtual ~HardwareKey() = default;
  /// Stored in the keyring file, so it is known which chip must open it.
  virtual std::uint8_t kind() const = 0;
  /// Encrypts a small secret inside the chip. Throws std::runtime_error.
  virtual Bytes seal(View secret) = 0;
  /// Throws std::runtime_error: on another device, or after the chip was cleared.
  virtual Secret unseal(View blob) = 0;
  /// False when the "chip" is only software.
  virtual bool in_hardware() const { return true; }

  // The Kotlin phone app kept a layer of its unlock (quick.bin) in the key store.
  virtual std::string old_method() const { return ""; }
  virtual Secret unseal_old(View) { throw std::runtime_error("No old unlock here"); }
  virtual void forget_old() {}
};

enum HardwareKind : std::uint8_t { kNoHardware = 0, kTpm2 = 1, kAndroidKeystore = 2 };

enum class HardwareState { Ready, NoAccess, Missing };
struct Hardware {
  HardwareState state = HardwareState::Missing;
  std::unique_ptr<HardwareKey> key;  // only when Ready
};
/// Looks for this device's chip. Never throws: without one the password works alone.
Hardware find_hardware();

}  // namespace nexopass
