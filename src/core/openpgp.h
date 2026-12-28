// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The small part of OpenPGP (RFC 4880) that `gpg --symmetric` files use:
// AES-256 with a passphrase and an integrity check.
#pragma once

#include "core/crypto.h"

#include <optional>
#include <string_view>

namespace nexopass::openpgp {

Bytes encrypt(std::string_view passphrase, View plain);
/// Empty when the passphrase is wrong, the data is damaged, or it isn't such a file.
std::optional<Secret> decrypt(std::string_view passphrase, View data);

}  // namespace nexopass::openpgp
