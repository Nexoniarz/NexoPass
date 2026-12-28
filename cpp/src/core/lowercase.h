// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#pragma once

#include <string>
#include <string_view>

namespace nexopass {

/// Lower case per code point, the same on every system and in every locale.
/// Bytes that aren't UTF-8 stay as they are.
std::string lowercase(std::string_view utf8);

}  // namespace nexopass
