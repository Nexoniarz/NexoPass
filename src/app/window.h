// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The window: which page is shown, and what its buttons do.
#pragma once

#include "app/idle.h"
#include "app/layout.h"
#include "app/state.h"

#include <NTK/N_Data_View.H>
#include <NTK/N_Double_Window.H>
#include <NTK/N_Input.H>
#include <NTK/N_Model.H>
#include <NTK/N_Search_Input.H>
#include <NTK/N_Segmented.H>
#include <NTK/N_Split_View.H>

#include <chrono>
#include <functional>
#include <string>

namespace nexopass {

class MainWindow : public N_Double_Window {
 public:
  explicit MainWindow(AppState &state);
  int handle(int event) override;
  void resize(int x, int y, int w, int h) override;
  /// Shows the page that fits the state.
  void show_stage();
  /// Looks at an event before anyone else does, for auto-lock. False when the
  /// time is over: the event must go nowhere then, the window locks right after.
  bool admit(int event);
  /// True while a slow call runs: nothing else may use the state.
  bool busy() const { return busy_; }

 private:
  // Pages before the sites.
  void password_page(const std::string &error = "");
  void master_page(const std::string &error = "");
  void old_pin_page(const std::string &error = "");
  void new_password_page(const std::string &error = "");
  void create_page(bool first, const std::string &name = "main", const std::string &error = "");
  // The site list and what is beside it.
  void main_page();
  void refresh_list();
  void overview();
  void protection();
  void detail(const Record &r);
  void copy_password(const Record &r);
  void add_page();
  void settings_page();

  void account_settings(Stack *parent);
  void security_settings(Stack *parent);
  void password_settings(Stack *parent);
  void breach_settings(Stack *parent);
  void look_settings(Stack *parent);

  /// A page in the whole window, with the name on top.
  Page *front_page(const std::string &text, const std::string &error);
  /// Runs `build` for a new page beside the list.
  void content(const std::function<void(Page *)> &build);
  /// Runs slow work with the window switched off, then `done` on the main thread.
  template <class Work, class Done>
  void slow(Work work, Done done);
  /// Asks for the app password, then runs `then`.
  void confirm(const std::string &why, std::function<void()> then);
  void unlocked(Keyring::Result r, bool pin);
  void unlock_touch();
  void enable_touch();
  /// Asks for the finger by itself, once each time the locked app comes to the front.
  void offer_touch();
  void export_list();
  void import_list();
  void update_breaches(bool asked);
  void check_leak(const Record &r, Text *answer);
  void changed(const std::function<void()> &change);
  void say(const std::string &text, bool error = false);
  void lock_now();
  std::chrono::minutes lock_limit() const;
  bool idle_too_long() const;
  void closing();
  void tick();

  AppState &state_;
  bool busy_ = false, updating_ = false;
  N_Widget *root_ = nullptr;
  // Only while the main page is shown.
  N_Split_View *split_ = nullptr;
  N_Group *side_ = nullptr;
  Page *content_ = nullptr;
  N_Widget *focus_ = nullptr;  // what a new page wants focused
  N_Data_View *list_ = nullptr;
  N_Search_Input *search_ = nullptr;
  N_Segmented *filter_ = nullptr;
  N_Text_Model rows_{3};
  Records shown_;
  std::string open_site_;
  Idle idle_;
  int offered_ = 0;  // android_front() when the finger was last asked for, or not needed
};

}  // namespace nexopass
