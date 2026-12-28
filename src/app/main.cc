// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "app/clipboard.h"
#include "app/window.h"

#include <NTK/N_Language.H>
#include <NTK/N_Relief.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>

#include "resources.h"

using namespace nexopass;

namespace {

MainWindow *window = nullptr;

/// Sees every event of the app, dialogs too: the user is there.
int dispatch(int event, N_Window *w) {
  if (event == NTK_KEYDOWN || event == NTK_PUSH || event == NTK_MOVE || event == NTK_DRAG || event == NTK_MOUSEWHEEL) window->touched();
  return Ntk::handle_(event, w);
}

}  // namespace

int main(int argc, char **argv) {
  // The user's desktop decides; English needs no catalog.
  if (std::string_view(N_Language::code()).starts_with("pl")) N_Language::load_data(kPolish.data(), kPolish.size());
  try {
    AppState state(Paths::standard(), kWords, kBreaches, find_hardware());
    const std::string theme = state.text_setting("theme", "system");
    if (theme != "system") N_Relief::theme(theme == "dark" ? RELIEF_DARK : RELIEF_LIGHT);
    MainWindow w(state);
    w.xclass("NexoPass");  // the .desktop file finds the window, and its icon, by it
    window = &w;
    w.show_stage();
    Ntk::event_dispatch(dispatch);
    w.show(argc, argv);
    const int r = Ntk::run();
    clear_copied_secret();
    return r;
  } catch (const std::exception &e) {
    n_alert("%s", literal(n_trf(n_tr("NexoPass can't start: %s"), e.what())).c_str());
    return 1;
  }
}
