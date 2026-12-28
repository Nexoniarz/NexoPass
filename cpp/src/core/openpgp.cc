// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "core/openpgp.h"

#include <botan/hash.h>
#include <botan/mem_ops.h>
#include <zlib.h>

#include <algorithm>
#include <memory>

namespace nexopass::openpgp {

namespace {

enum Tag { kSkesk = 3, kCompressed = 8, kLiteral = 11, kSeipd = 18 };
constexpr std::uint8_t kAes256 = 9, kSha1 = 2, kSha256 = 8, kSaltedIterated = 3, kBinary = 'b';
constexpr std::size_t kBlock = 16, kSalt = 8, kSha1Size = 20;
constexpr std::size_t kMdc = 2 + kSha1Size;                 // its header and a SHA-1
constexpr std::uint8_t kMdcTag = 0xd3, kMdcLength = 0x14;
constexpr std::uint8_t kS2kCount = 0x60;                    // 65536 bytes; the passphrase is a strong key already
constexpr std::size_t kMaxPlain = std::size_t{64} << 20;    // stops decompression bombs

/// Reads bytes in order. Every read checks what is left.
class Reader {
 public:
  explicit Reader(View data) : data_(data) {}
  bool empty() const { return data_.empty(); }
  View rest() const { return data_; }
  std::optional<View> take(std::size_t n) {
    if (n > data_.size()) return std::nullopt;
    const View v = data_.first(n);
    data_ = data_.subspan(n);
    return v;
  }
  std::optional<std::size_t> number(int bytes) {
    const auto v = take(static_cast<std::size_t>(bytes));
    if (!v) return std::nullopt;
    std::size_t n = 0;
    for (const std::uint8_t b : *v) n = n << 8 | b;
    return n;
  }

 private:
  View data_;
};

struct Packet { int tag = 0; Secret body; };

/// The next packet, with old and new headers and lengths in parts.
std::optional<Packet> next_packet(Reader &in) {
  const auto head = in.number(1);
  if (!head || !(*head & 0x80)) return std::nullopt;
  Packet p;
  const auto add = [&](std::optional<View> part) {
    if (!part) return false;
    p.body.insert(p.body.end(), part->begin(), part->end());
    return true;
  };
  if (!(*head & 0x40)) {
    p.tag = static_cast<int>(*head >> 2 & 0xf);
    const int kind = *head & 3;
    if (kind == 3) return add(in.take(in.rest().size())) ? std::optional(std::move(p)) : std::nullopt;
    const auto n = in.number(1 << kind);
    return n && add(in.take(*n)) ? std::optional(std::move(p)) : std::nullopt;
  }
  p.tag = static_cast<int>(*head & 0x3f);
  for (;;) {
    auto n = in.number(1);
    if (!n) return std::nullopt;
    const bool partial = *n >= 224 && *n < 255;
    if (partial) n = std::size_t{1} << (*n & 0x1f);
    else if (*n == 255) n = in.number(4);
    else if (*n >= 192) {
      const auto low = in.number(1);
      if (!low) return std::nullopt;
      n = ((*n - 192) << 8) + *low + 192;
    }
    if (!n || !add(in.take(*n))) return std::nullopt;
    if (!partial) return p;
  }
}

/// The passphrase key: a hash over salt and passphrase, repeated to `count` bytes.
Secret s2k(std::string_view passphrase, View salt, std::size_t count, const char *hash_name) {
  Secret unit(salt.begin(), salt.end());
  unit.insert(unit.end(), passphrase.begin(), passphrase.end());
  count = std::max(count, unit.size());
  Secret key;
  for (std::size_t zeros = 0; key.size() < kKeySize; zeros++) {
    auto hash = Botan::HashFunction::create_or_throw(hash_name);
    for (std::size_t i = 0; i < zeros; i++) hash->update(std::uint8_t{0});
    for (std::size_t left = count; left > 0;) {
      const std::size_t n = std::min(left, unit.size());
      hash->update(View(unit).first(n));
      left -= n;
    }
    const auto part = hash->final();
    key.insert(key.end(), part.begin(), part.end());
  }
  key.resize(kKeySize);
  return key;
}

std::size_t count_of(std::uint8_t c) { return (std::size_t{16} + (c & 15)) << ((c >> 4) + 6); }

std::optional<Secret> session_key(std::string_view passphrase, View skesk) {
  Reader in(skesk);
  const auto version = in.number(1), cipher = in.number(1), kind = in.number(1), hash = in.number(1);
  if (version != 4u || cipher != std::size_t{kAes256} || kind != std::size_t{kSaltedIterated}) return std::nullopt;
  if (hash != std::size_t{kSha1} && hash != std::size_t{kSha256}) return std::nullopt;
  const auto salt = in.take(kSalt);
  const auto count = in.number(1);
  if (!salt || !count) return std::nullopt;
  Secret key = s2k(passphrase, *salt, count_of(static_cast<std::uint8_t>(*count)), *hash == kSha1 ? "SHA-1" : "SHA-256");
  if (in.empty()) return key;
  Secret inner(in.rest().begin(), in.rest().end());  // the real key, encrypted
  cfb_decrypt(key, inner);
  if (inner.size() != 1 + kKeySize || inner[0] != kAes256) return std::nullopt;
  inner.erase(inner.begin());
  return inner;
}

/// zlib (or raw deflate) data, as gpg writes by default.
std::optional<Secret> inflate_all(View data, bool raw) {
  z_stream z{};
  if (inflateInit2(&z, raw ? -MAX_WBITS : MAX_WBITS) != Z_OK) return std::nullopt;
  const std::unique_ptr<z_stream, int (*)(z_stream *)> cleanup(&z, inflateEnd);
  Secret in(data.begin(), data.end()), out;  // zlib's input isn't const everywhere
  z.next_in = in.data();
  z.avail_in = static_cast<uInt>(in.size());
  Secret buffer(1 << 14);
  for (;;) {
    z.next_out = buffer.data();
    z.avail_out = static_cast<uInt>(buffer.size());
    const int r = inflate(&z, Z_NO_FLUSH);
    if (r != Z_OK && r != Z_STREAM_END) return std::nullopt;
    out.insert(out.end(), buffer.begin(), buffer.end() - z.avail_out);
    if (out.size() > kMaxPlain) return std::nullopt;
    if (r == Z_STREAM_END) return out;
  }
}

std::optional<Secret> literal(View data) {
  Reader in(data);
  auto p = next_packet(in);
  if (p && p->tag == kCompressed && !p->body.empty()) {
    enum { kZip = 1, kZlib = 2 };
    const int method = p->body[0];
    if (method != kZip && method != kZlib) return std::nullopt;
    const auto clear = inflate_all(View(p->body).subspan(1), method == kZip);
    if (!clear) return std::nullopt;
    Reader inner(*clear);
    p = next_packet(inner);
  }
  if (!p || p->tag != kLiteral) return std::nullopt;
  Reader body(p->body);
  const auto format = body.number(1), name = body.number(1);
  if (!format || !name || !body.take(*name) || !body.take(4)) return std::nullopt;  // file name and date
  return Secret(body.rest().begin(), body.rest().end());
}

template <class Out>
void put_packet(Out &out, int tag, View body) {
  out.push_back(static_cast<std::uint8_t>(0xc0 | tag));
  out.push_back(0xff);  // a length in 4 bytes follows
  for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::uint8_t>(body.size() >> shift));
  out.insert(out.end(), body.begin(), body.end());
}

}  // namespace

Bytes encrypt(std::string_view passphrase, View plain) {
  const Bytes salt = random_bytes(kSalt);
  Bytes skesk = {4, kAes256, kSaltedIterated, kSha256};
  skesk.insert(skesk.end(), salt.begin(), salt.end());
  skesk.push_back(kS2kCount);

  Secret body = {kBinary, 0, 0, 0, 0, 0};  // no file name, no date
  body.insert(body.end(), plain.begin(), plain.end());

  const Bytes prefix = random_bytes(kBlock);
  Secret clear(prefix.begin(), prefix.end());
  clear.insert(clear.end(), prefix.end() - 2, prefix.end());
  put_packet(clear, kLiteral, body);
  clear.push_back(kMdcTag);
  clear.push_back(kMdcLength);
  const Bytes mdc = sha1(clear);
  clear.insert(clear.end(), mdc.begin(), mdc.end());
  cfb_encrypt(s2k(passphrase, salt, count_of(kS2kCount), "SHA-256"), clear);
  clear.insert(clear.begin(), 1);  // version

  Bytes out;
  put_packet(out, kSkesk, skesk);
  put_packet(out, kSeipd, clear);
  return out;
}

std::optional<Secret> decrypt(std::string_view passphrase, View data) {
  Reader in(data);
  std::optional<Secret> key;
  while (auto p = next_packet(in)) {
    if (p->tag == kSkesk && !key) {
      key = session_key(passphrase, p->body);
    } else if (p->tag == kSeipd) {
      if (!key || p->body.size() < 1 + kBlock + 2 + kMdc || p->body[0] != 1) return std::nullopt;
      Secret clear(p->body.begin() + 1, p->body.end());
      cfb_decrypt(*key, clear);
      const View all(clear);
      const View mdc = all.last(kMdc);
      const Bytes sum = sha1(all.first(all.size() - kSha1Size));
      if (mdc[0] != kMdcTag || mdc[1] != kMdcLength || !Botan::constant_time_compare(mdc.subspan(2), sum)) return std::nullopt;
      return literal(all.subspan(kBlock + 2, all.size() - kBlock - 2 - kMdc));
    }
  }
  return std::nullopt;
}

}  // namespace nexopass::openpgp
