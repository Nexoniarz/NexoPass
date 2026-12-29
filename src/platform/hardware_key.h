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

/// What came of asking for a finger.
enum class Touch {
  Ok,
  Cancelled,    ///< by the user or the system: the password is asked for instead
  Unavailable,  ///< for now, as after too many wrong fingers
  Gone,         ///< for good: a finger was added, or the screen lock was removed
};
struct TouchAnswer { Touch result = Touch::Unavailable; Secret data; };
/// The texts of the system's question.
struct TouchPrompt { std::string title, cancel; };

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

  // A second key that the chip uses only after a fingerprint, each time.
  /// False without a reader good enough for keys, or without a finger set up.
  virtual bool has_touch() const { return false; }
  /// Makes a new key and encrypts with it. Blocks until the user has answered, never on the main thread.
  virtual TouchAnswer seal_touch(View, const TouchPrompt &) { return {}; }
  /// Blocks as well.
  virtual TouchAnswer unseal_touch(View, const TouchPrompt &) { return {}; }
  virtual void forget_touch() {}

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
