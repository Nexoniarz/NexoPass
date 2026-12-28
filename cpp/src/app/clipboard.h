// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#pragma once

#include <string>

namespace nexopass {

/// Copies a password and takes it back after some seconds, unless something
/// else was copied meanwhile.
void copy_secret(const std::string &text, int seconds);
/// Takes it back now: on lock and at the end.
void clear_copied_secret();

}  // namespace nexopass
