// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The few cryptographic operations NexoPass needs, all done by Botan.
#pragma once

#include <botan/secmem.h>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace nexopass {

using Bytes = std::vector<std::uint8_t>;
/// Wiped when freed. For keys, masters and decrypted text.
using Secret = Botan::secure_vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;

inline constexpr std::size_t kKeySize = 32;

View view(std::string_view text);
Secret secret(std::string_view text);
std::string text(View bytes);
/// Overwrites a string that held a password or a master.
void wipe(std::string &s);

Bytes random_bytes(std::size_t n);
/// Unbiased number in [0, n).
std::uint32_t random_below(std::uint32_t n);
std::string hex(View bytes);
Bytes sha1(View data);
Bytes sha256(View data);
Secret hmac_sha256(View key, View data);

/// Argon2id v1.3 with one lane, like the `argon2` command. Memory is 2^mem_pow KiB.
Secret argon2id(View password, std::string_view salt, std::size_t iterations, unsigned mem_pow, std::size_t out);

/// AES-256-GCM. The result is iv + ciphertext + tag.
Bytes gcm_encrypt(View key, View aad, View plain);
/// Empty when the key is wrong or the data was changed.
std::optional<Secret> gcm_decrypt(View key, View aad, View data);

/// AES-256-CFB with a zero IV, as OpenPGP uses it.
void cfb_encrypt(View key, Secret &data);
void cfb_decrypt(View key, Secret &data);

}  // namespace nexopass
