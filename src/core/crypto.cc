// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "core/crypto.h"

#include <botan/aead.h>
#include <botan/cipher_mode.h>
#include <botan/exceptn.h>
#include <botan/hash.h>
#include <botan/hex.h>
#include <botan/mac.h>
#include <botan/mem_ops.h>
#include <botan/pwdhash.h>
#include <botan/system_rng.h>

#include <array>

namespace nexopass {

namespace {

constexpr std::size_t kGcmIv = 12;
constexpr std::size_t kGcmTag = 16;
constexpr std::size_t kAesBlock = 16;

Bytes hash(const char *name, View data) {
  auto h = Botan::HashFunction::create_or_throw(name);
  h->update(data);
  return h->final_stdvec();
}

void cfb(Botan::Cipher_Dir direction, View key, Secret &data) {
  auto mode = Botan::Cipher_Mode::create_or_throw("AES-256/CFB", direction);
  mode->set_key(key);
  const std::array<std::uint8_t, kAesBlock> zero{};
  mode->start(zero);
  mode->finish(data);
}

}  // namespace

View view(std::string_view text) { return {reinterpret_cast<const std::uint8_t *>(text.data()), text.size()}; }  // bytes of a char array
Secret secret(std::string_view text) { return {text.begin(), text.end()}; }
std::string text(View bytes) { return {bytes.begin(), bytes.end()}; }

void wipe(std::string &s) {
  Botan::secure_scrub_memory(s.data(), s.size());
  s.clear();
}

Bytes random_bytes(std::size_t n) {
  Bytes out(n);
  Botan::system_rng().randomize(out);
  return out;
}

std::uint32_t random_below(std::uint32_t n) {
  const std::uint64_t range = std::uint64_t{1} << 32;
  const std::uint64_t limit = range - range % n;
  for (;;) {
    const Bytes b = random_bytes(4);
    const std::uint64_t x = std::uint64_t{b[0]} << 24 | std::uint64_t{b[1]} << 16 | std::uint64_t{b[2]} << 8 | b[3];
    if (x < limit) return static_cast<std::uint32_t>(x % n);
  }
}

std::string hex(View bytes) { return Botan::hex_encode(bytes, false); }
Bytes sha1(View data) { return hash("SHA-1", data); }
Bytes sha256(View data) { return hash("SHA-256", data); }

Secret hmac_sha256(View key, View data) {
  auto mac = Botan::MessageAuthenticationCode::create_or_throw("HMAC(SHA-256)");
  mac->set_key(key);
  mac->update(data);
  return mac->final();
}

Secret argon2id(View password, std::string_view salt, std::size_t iterations, unsigned mem_pow, std::size_t out) {
  auto hash = Botan::PasswordHashFamily::create_or_throw("Argon2id")
                  ->from_params(std::size_t{1} << mem_pow, iterations, 1);
  Secret key(out);
  hash->derive_key(key.data(), key.size(), reinterpret_cast<const char *>(password.data()), password.size(),
                   view(salt).data(), salt.size());  // Botan takes the password as chars
  return key;
}

Bytes gcm_encrypt(View key, View aad, View plain) {
  auto mode = Botan::AEAD_Mode::create_or_throw("AES-256/GCM", Botan::Cipher_Dir::Encryption);
  mode->set_key(key);
  mode->set_associated_data(aad);
  Bytes out = random_bytes(kGcmIv);
  mode->start(out);
  Secret buffer(plain.begin(), plain.end());
  mode->finish(buffer);
  out.insert(out.end(), buffer.begin(), buffer.end());
  return out;
}

std::optional<Secret> gcm_decrypt(View key, View aad, View data) {
  if (data.size() < kGcmIv + kGcmTag) return std::nullopt;
  auto mode = Botan::AEAD_Mode::create_or_throw("AES-256/GCM", Botan::Cipher_Dir::Decryption);
  mode->set_key(key);
  mode->set_associated_data(aad);
  mode->start(data.first(kGcmIv));
  Secret buffer(data.begin() + kGcmIv, data.end());
  try {
    mode->finish(buffer);
  } catch (const Botan::Invalid_Authentication_Tag &) {
    return std::nullopt;
  }
  return buffer;
}

void cfb_encrypt(View key, Secret &data) { cfb(Botan::Cipher_Dir::Encryption, key, data); }
void cfb_decrypt(View key, Secret &data) { cfb(Botan::Cipher_Dir::Decryption, key, data); }

}  // namespace nexopass
