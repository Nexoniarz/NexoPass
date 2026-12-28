// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#pragma once

#include <string>

namespace nexopass {

/// GET over HTTPS only, without redirects, with a time limit and a size limit.
/// Throws std::runtime_error unless the answer is 200. Call it off the main thread.
std::string https_get(const std::string &url);

}  // namespace nexopass
