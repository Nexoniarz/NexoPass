// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#pragma once

#include <chrono>

namespace nexopass {

struct Now {
  std::chrono::steady_clock::time_point steady = std::chrono::steady_clock::now();
  std::chrono::system_clock::time_point system = std::chrono::system_clock::now();
};

/// How long nobody touched the app. The steady clock may stand still while the
/// device sleeps, and the other one can be set back, so both are asked.
class Idle {
 public:
  void restart(Now now = {}) { last_ = now; }
  bool longer_than(std::chrono::minutes limit, Now now = {}) const {
    return now.steady - last_.steady >= limit || now.system - last_.system >= limit;
  }
  /// Somebody touched the app. False, and nothing restarts, when the limit is
  /// over already: after sleep an event may come before the timer looks.
  bool touch(std::chrono::minutes limit, Now now = {}) {
    if (longer_than(limit, now)) return false;
    restart(now);
    return true;
  }

 private:
  Now last_;
};

}  // namespace nexopass
