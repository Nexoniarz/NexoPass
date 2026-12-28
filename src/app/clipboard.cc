// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "app/clipboard.h"

#include "core/crypto.h"

#include <NTK/N_Box.H>
#include <NTK/N_Group.H>
#include <NTK/Ntk.H>

#ifdef __ANDROID__
#include "platform/android.h"

namespace nexopass {

void copy_secret(const std::string &text, int seconds) { android_copy_secret(text, seconds); }
void clear_copied_secret() { android_clear_secret(); }

}  // namespace nexopass

#else

namespace nexopass {

namespace {

constexpr int kClipboard = 1;             // 0 is the mouse selection
constexpr double kAnswerSeconds = 1;

void forget(void *);

/// Asks for the clipboard's text to see whether it is still the secret.
class Guard : public N_Box {
 public:
  Guard() : N_Box(0, 0, 0, 0) {}
  int handle(int event) override {
    if (event != NTK_PASTE) return N_Box::handle(event);
    const std::string now(Ntk::event_text(), static_cast<std::size_t>(Ntk::event_length()));
    if (!hash.empty() && sha256(view(now)) != hash) hash.clear();  // something else was copied: leave it
    forget(nullptr);
    return 1;
  }
  Bytes hash;  // of the secret; empty when there is nothing to take back
};

Guard &guard() {
  static Guard *g = [] {
    N_Group::current(nullptr);
    return new Guard;  // lives as long as the program
  }();
  return *g;
}

/// Also runs when nobody answers: then clearing is the safe choice.
void forget(void *) {
  Ntk::remove_timeout(forget);
  if (guard().hash.empty()) return;
  guard().hash.clear();
  Ntk::copy("", 0, kClipboard);
}

void ask(void *) {
  if (guard().hash.empty()) return;
  Ntk::add_timeout(kAnswerSeconds, forget);
  Ntk::paste(guard(), kClipboard);
}

}  // namespace

void copy_secret(const std::string &text, int seconds) {
  N_Group *const current = N_Group::current();
  Ntk::remove_timeout(ask);
  Ntk::remove_timeout(forget);
  Ntk::copy(text.data(), static_cast<int>(text.size()), kClipboard);
  guard().hash = sha256(view(text));
  Ntk::add_timeout(seconds, ask);
  N_Group::current(current);
}

void clear_copied_secret() {
  Ntk::remove_timeout(ask);
  if (!guard().hash.empty()) forget(nullptr);
}

}  // namespace nexopass

#endif
