// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#pragma once

#include <string>

namespace nexopass {

/// Marked as sensitive: no preview, no keyboard history. Cleared by Android's
/// own timer, also while the app is in the background.
void android_copy_secret(const std::string &text, int seconds);
void android_clear_secret();
/// 0 while the app isn't in front, else how many times it came there.
int android_front();
/// Shows the home screen. The app keeps running.
void android_to_background();

}  // namespace nexopass
