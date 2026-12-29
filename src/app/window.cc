// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "app/window.h"

#include "app/clipboard.h"
#include "platform/http.h"

#include <NTK/N_Accessible.H>
#include <NTK/N_Button.H>
#include <NTK/N_Choice.H>
#include <NTK/N_Flex.H>
#include <NTK/N_Language.H>
#include <NTK/N_Native_File_Chooser.H>
#include <NTK/N_Slider_Field.H>
#include <NTK/N_Switch.H>
#include <NTK/N_Task.H>
#include <NTK/N_Toast.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>

#include <algorithm>
#include <memory>
#include <utility>

#ifdef __ANDROID__
#include "platform/android.h"
#endif

namespace nexopass {

namespace {

#ifdef __ANDROID__
constexpr bool kOnPhone = true;
#else
constexpr bool kOnPhone = false;
#endif
constexpr int kFormWidth = 440, kPageWidth = 720;
constexpr int kMinSide = 340, kMaxSide = 460;
constexpr int kRow = 40, kField = 40;
constexpr double kTickSeconds = 1;

/// The list beside the content: a third of the window, within reason.
int side_width(int window) { return std::clamp(window / 3, kMinSide, kMaxSide); }

#ifndef __ANDROID__
int android_front() { return 0; }  // only phones have a front to come to
#endif
constexpr int kMaxFile = 16 << 20;

N_Button *button(const char *label, std::function<void()> action, Relief_Style style = RELIEF_STYLE_KEY) {
  auto *b = new N_Button(0, 0, 10, kRow);
  b->copy_label(literal(label, true).c_str());
  N_Relief::style(b, style);
  b->on([action = std::move(action)] { action(); });
  return b;
}

N_Flex *row(int height = kRow) {
  auto *r = new N_Flex(0, 0, 10, height, N_Flex::ROW);
  r->gap(8);
  return r;
}

/// A label, and the field under it.
N_Input *field(const char *label, bool secret = false) {
  new Text(label, RELIEF_TYPE_LABEL, RELIEF_TEXT_SECONDARY);
  auto *in = new N_Input(0, 0, 10, kField);
  if (secret) in->type(NTK_SECRET_INPUT);
  N_Accessible::name(in, label);
  return in;
}

void when_entered(N_Input *in, std::function<void()> action) {
  in->when(NTK_WHEN_ENTER_KEY_ALWAYS);
  in->on([action = std::move(action)] { action(); });
}

N_Switch *show_switch(const std::vector<N_Input *> &fields) {
  auto *s = new N_Switch(0, 0, 10, 32, n_tr("Show"));
  s->on([=] {
    for (N_Input *f : fields) {
      f->type(s->value() ? NTK_NORMAL_INPUT : NTK_SECRET_INPUT);
      f->redraw();
    }
  });
  return s;
}

/// A setting with a few fixed values, saved when chosen.
void choice(AppState &state, const char *label, const char *key, const std::string &now,
            const std::vector<std::pair<std::string, std::string>> &values, std::function<void()> then = {}) {
  auto *r = row();
  new Text(label);
  auto *c = new N_Choice(0, 0, 10, 10);
  for (const auto &[value, text] : values) {
    const int i = c->add("x");
    c->replace(i, text.c_str());  // add() would take "/" for a submenu
    if (value == now) c->value(i);
  }
  N_Accessible::name(c, label);
  c->on([&state, c, key = std::string(key), values, then = std::move(then)] {
    state.set_setting(key, values.at(static_cast<std::size_t>(c->value())).first);
    if (then) then();
  });
  r->fixed(c, 220);
  r->end();
}

void toggle(AppState &state, const char *label, const char *key, std::function<void()> then = {}) {
  auto *s = new N_Switch(0, 0, 10, 32);
  s->copy_label(label);
  s->value(state.bool_setting(key, true));
  s->on([&state, s, key = std::string(key), then = std::move(then)] {
    state.set_setting(key, s->value() ? "true" : "false");
    if (then) then();
  });
}

std::vector<std::pair<std::string, std::string>> seconds(std::initializer_list<int> list) {
  std::vector<std::pair<std::string, std::string>> out;
  for (const int n : list) out.emplace_back(std::to_string(n), n_trf(n_trn("%d second", "%d seconds", static_cast<unsigned long>(n)), n));
  return out;
}

std::string mode_text(const std::string &mode) {
  const auto m = Mode::parse(mode);
  if (!m) return mode;
  const auto n = static_cast<unsigned long>(m->count);
  return n_trf(m->words ? n_trn("%d word", "%d words", n) : n_trn("%d character", "%d characters", n), m->count);
}

/// Words or characters, and how many.
std::shared_ptr<Mode> mode_picker(Mode start, std::function<void(const Mode &)> changed = {}) {
  auto mode = std::make_shared<Mode>(start);
  auto *r = row();
  auto *kind = new N_Segmented(0, 0, 10, 10);
  kind->add(n_tr("Words"));
  kind->add(n_tr("Characters"));
  kind->value(start.words ? 0 : 1);
  auto *count = new N_Slider_Field(0, 0, 10, 10, n_tr("How many"));
  count->step(1);
  const auto fit = [=] {
    count->bounds(mode->words ? kMinWords : kMinLength, mode->words ? kMaxWords : kMaxLength);
    count->value(mode->count);
    count->redraw();
  };
  fit();
  kind->on([=] {
    constexpr int kUsualLength = 20;
    *mode = Mode{kind->value() == 0, kind->value() == 0 ? kMinWords : kUsualLength};
    fit();
    if (changed) changed(*mode);
  });
  count->on([=] {
    mode->count = static_cast<int>(count->value() + 0.5);
    if (changed) changed(*mode);
  });
  r->end();
  return mode;
}

std::string open_problem(Vault::Opened o, const std::string &account) {
  switch (o) {
    case Vault::Opened::Ok:
    case Vault::Opened::Restored: return "";
    case Vault::Opened::WrongKey: return n_trf(n_tr("That master doesn't open \"%s\"."), account.c_str());
    case Vault::Opened::Damaged:
      return n_trf(n_tr("The master is right, but the site list of \"%s\" and its backup are damaged. Make a new account with the same master and import an export."), account.c_str());
    case Vault::Opened::Missing: return n_trf(n_tr("The site list of \"%s\" is missing."), account.c_str());
  }
  return "";
}

std::string password_problem(const std::string &a, const std::string &b) {
  switch (Keyring::password_problem(a)) {
    case Keyring::Problem::Short: return n_tr("Use at least 8 characters.");
    case Keyring::Problem::OnlyDigits: return n_tr("Digits alone are easy to guess. Add letters or words.");
    case Keyring::Problem::None: break;
  }
  return a == b ? "" : n_tr("The passwords are different.");
}

std::string hardware_text(HardwareState s, bool used) {
  if (kOnPhone) return used ? n_tr("Copied files can't be opened on another device.") : n_tr("The phone's key store failed.");
  if (used) return n_tr("Locked to this computer's TPM. Copied files can't be opened elsewhere.");
  switch (s) {
    case HardwareState::Ready: return n_tr("The TPM will be used the next time you unlock.");
    case HardwareState::NoAccess: return n_tr("This computer has a TPM, but your user may not use it. On Linux, join the group \"tss\".");
    case HardwareState::Missing: return n_tr("No TPM 2.0 found on this computer.");
  }
  return "";
}

TouchPrompt touch_prompt() { return {n_tr("Unlock NexoPass"), n_tr("Use the password")}; }

fs::path utf8_path(const char *name) {
  const std::string_view s(name);
  return fs::path(std::u8string(s.begin(), s.end()));
}

/// Dialogs take printf formats; a translated text must never be one.
bool ask(const std::string &question, const char *yes) { return n_choice("%s", n_tr("Cancel"), yes, nullptr, literal(question).c_str()) == 1; }
void tell(const std::string &text) { n_message("%s", literal(text).c_str()); }

std::string take(N_Input *in) {
  std::string s = in->value();
  in->value("");
  return s;
}

}  // namespace

// ---------------------------------------------------------------- the window

MainWindow::MainWindow(AppState &state) : N_Double_Window(1040, 720, "NexoPass"), state_(state) {
  size_range(kOnPhone ? 300 : 360, kOnPhone ? 300 : 480);
  end();
  callback([](N_Widget *w, void *) { static_cast<MainWindow *>(w)->closing(); });
  Ntk::add_timeout(kTickSeconds, [](void *w) { static_cast<MainWindow *>(w)->tick(); }, this);
}

std::chrono::minutes MainWindow::lock_limit() const { return std::chrono::minutes(std::max(1, state_.int_setting("auto_lock", 5))); }

bool MainWindow::idle_too_long() const { return !busy_ && state_.stage() == AppState::Stage::Open && idle_.longer_than(lock_limit()); }

bool MainWindow::admit(int event) {
  const bool user = event == NTK_KEYDOWN || event == NTK_PUSH || event == NTK_MOVE || event == NTK_DRAG || event == NTK_MOUSEWHEEL;
  if (idle_too_long()) {
    // Also when the app only comes back to the front. Not here and now: NTK is in the middle of the event.
    const auto lock = [](void *w) { static_cast<MainWindow *>(w)->lock_now(); };
    if (!Ntk::has_timeout(lock, this)) Ntk::add_timeout(0, lock, this);
    return !user;
  }
  if (user) idle_.restart();
  offer_touch();  // the first event after coming back is faster than the next tick
  return true;
}

/// The window's X, and Back on a phone. There it goes to the list first, and
/// from the list to the home screen: ending the app would take back a copied
/// password before it is pasted.
void MainWindow::closing() {
#ifdef __ANDROID__
  if (split_ && split_->collapsed() && split_->showing_content()) {
    if (!busy_) { overview(); split_->show_content(false); }
  } else {
    android_to_background();
  }
#else
  hide();
#endif
}

/// Locks after some time without a key or the mouse, in front or not.
void MainWindow::tick() {
  Ntk::repeat_timeout(kTickSeconds, [](void *w) { static_cast<MainWindow *>(w)->tick(); }, this);
  if (idle_too_long()) lock_now();
  offer_touch();
}

void MainWindow::lock_now() {
  if (busy_) return;
  while (N_Window *m = Ntk::modal()) {  // an open question must not stay over a locked window
    if (m == this) break;
    m->hide();
  }
  clear_copied_secret();
  state_.lock();
  show_stage();
}

void MainWindow::resize(int X, int Y, int W, int H) {
  const bool wider = W != w();
  N_Double_Window::resize(X, Y, W, H);
  if (split_ && wider) split_->sidebar_width(side_width(W));
}

int MainWindow::handle(int event) {
  if (event == NTK_SHORTCUT && !busy_ && state_.stage() == AppState::Stage::Open) {
    if (Ntk::test_shortcut(NTK_COMMAND + 'l')) { lock_now(); return 1; }
    if (Ntk::test_shortcut(NTK_COMMAND + 'n')) { add_page(); return 1; }
    if (Ntk::test_shortcut(NTK_COMMAND + 'f')) { split_->show_content(false); search_->take_focus(); return 1; }
  }
  if (event == NTK_SHORTCUT && Ntk::event_key() == NTK_Escape) {  // goes back, never closes the app
    if (split_ && !busy_) { overview(); split_->show_content(false); }
    return 1;
  }
  return N_Double_Window::handle(event);
}

template <class Work, class Done>
void MainWindow::slow(Work work, Done done) {
  using Result = decltype(work());
  struct Outcome { std::optional<Result> value; std::string error; };
  busy_ = true;
  if (root_) root_->deactivate();
  cursor(NTK_CURSOR_WAIT);
  N_Task::run(
      [work]() mutable -> Outcome {
        try {
          return {work(), ""};
        } catch (const std::exception &e) {
          return {std::nullopt, e.what()};
        }
      },
      [this, done](Outcome o) mutable {
        busy_ = false;
        idle_.restart();  // the work itself doesn't count
        cursor(NTK_CURSOR_DEFAULT);
        if (root_) root_->activate();
        if (o.value) done(std::move(*o.value));
        else say(n_trf(n_tr("That didn't work: %s"), o.error.c_str()), true);
      },
      this);
}

void MainWindow::say(const std::string &text, bool error) {
  N_Toast::show(this, literal(text).c_str(), nullptr, nullptr, nullptr, error ? N_TOAST_ERROR : N_TOAST_INFO);
}

void MainWindow::changed(const std::function<void()> &change) {
  try {
    change();
  } catch (const ChangedElsewhere &) {
    say(n_tr("This entry was changed in another window. The list is up to date now."), true);
    state_.choose_account(state_.account());
  } catch (const std::exception &e) {
    say(n_trf(n_tr("Could not save: %s"), e.what()), true);
  }
}

void MainWindow::show_stage() {
  using Stage = AppState::Stage;
  switch (state_.stage()) {
    case Stage::FirstRun: return create_page(true);
    case Stage::Password:
    case Stage::OldSecret: return password_page();
    case Stage::Master:
    case Stage::AccountMaster: return master_page();
    case Stage::NewPassword: return new_password_page();
    case Stage::Open: return main_page();
  }
}

// ------------------------------------------------------- pages before the sites

Page *MainWindow::front_page(const std::string &text, const std::string &error) {
  N_Group::current(nullptr);
  if (root_) {
    remove(root_);
    Ntk::delete_widget(root_);  // may be running a callback of its own
  }
  split_ = nullptr;
  side_ = nullptr;
  content_ = nullptr;
  list_ = nullptr;
  auto *page = new Page(kFormWidth);
  page->center_vertically(true);
  root_ = page;
  page->stack()->begin();
  new Text("NexoPass", RELIEF_TYPE_2XL, RELIEF_ACCENT);
  new Text(text, RELIEF_TYPE_BODY, RELIEF_TEXT_SECONDARY);
  if (!error.empty()) new Text(error, RELIEF_TYPE_BODY, RELIEF_TEXT_DANGER);
  return page;
}

namespace {
/// Puts a finished page into the window.
void place(N_Window *w, Page *page, N_Widget *focus) {
  N_Group::current(nullptr);
  w->add(page);
  w->resizable(page);
  page->resize(0, 0, w->w(), w->h());
  if (focus) focus->take_focus();
  w->redraw();
}
}  // namespace

void MainWindow::password_page(const std::string &error) {
  Page *page = front_page(n_tr("Enter your app password."), error);
  auto *card = new Stack(true);
  N_Input *in = field(n_tr("App password"), true);
  const auto go = [=, this] {
    if (busy_ || !in->size()) return;
    slow([this, s = take(in)] { return state_.unlock(s); }, [this](Keyring::Result r) { unlocked(r, false); });
  };
  when_entered(in, go);
  show_switch({in});
  button(n_tr("Unlock"), go, RELIEF_STYLE_PRIMARY);
  if (state_.uses_touch()) button(n_tr("Use the fingerprint"), [this] { unlock_touch(); });
  card->end();
  button(n_tr("Forgot it? Use a master"), [this] { master_page(); }, RELIEF_STYLE_QUIET);
  place(this, page, in);
}

void MainWindow::offer_touch() {
  if (!kOnPhone || busy_) return;
  const int front = android_front();
  if (front == 0 || front == offered_) return;
  const auto stage = state_.stage();
  if (stage == AppState::Stage::Open && idle_too_long()) return;  // locks in a moment, and asks then
  offered_ = front;
  if (stage != AppState::Stage::Password || !state_.uses_touch()) return;
  Ntk::add_timeout(0, [](void *w) { static_cast<MainWindow *>(w)->unlock_touch(); }, this);
}

void MainWindow::unlock_touch() {
  if (busy_ || state_.stage() != AppState::Stage::Password || !state_.uses_touch()) return;
  slow([this, prompt = touch_prompt()] { return state_.unlock_touch(prompt); }, [this](Touch t) {
    switch (t) {
      case Touch::Ok: return show_stage();
      case Touch::Cancelled: return;
      case Touch::Unavailable: return password_page(n_tr("The fingerprint doesn't work right now. Use the password."));
      case Touch::Gone: return password_page(n_tr("The fingerprints on this phone were changed. Use the password, then turn the fingerprint on again in Settings."));
    }
  });
}

/// The app password was just entered.
void MainWindow::enable_touch() {
  slow([this, prompt = TouchPrompt{n_tr("Unlock NexoPass with a fingerprint"), n_tr("Cancel")}] { return state_.enable_touch(prompt); }, [this](Touch t) {
    show_stage();
    if (t == Touch::Ok) say(n_tr("Fingerprint unlock is on."));
    else if (t != Touch::Cancelled) say(n_tr("The fingerprint could not be turned on."), true);
  });
}

void MainWindow::old_pin_page(const std::string &error) {
  Page *page = front_page(n_tr("Your old PIN or pattern opens NexoPass one last time. Then you choose a password."), error);
  auto *card = new Stack(true);
  const bool pattern = state_.old_pin() == "pattern";
  if (pattern) new Text(n_tr("Type the pattern as digits. The dots are 1 2 3 on top, 4 5 6 and 7 8 9 at the bottom."), RELIEF_TYPE_LABEL, RELIEF_TEXT_SECONDARY);
  N_Input *in = field(pattern ? n_tr("Pattern") : n_tr("PIN"), true);
  const auto go = [=, this] {
    if (busy_ || !in->size()) return;
    slow([this, s = take(in)] { return state_.unlock(s); }, [this](Keyring::Result r) { unlocked(r, true); });
  };
  when_entered(in, go);
  button(n_tr("Unlock"), go, RELIEF_STYLE_PRIMARY);
  card->end();
  button(n_tr("Use the master"), [this] { master_page(); }, RELIEF_STYLE_QUIET);
  place(this, page, in);
}

void MainWindow::unlocked(Keyring::Result r, bool pin) {
  const auto n = static_cast<unsigned long>(std::max(0, state_.attempts_left()));
  switch (r) {
    case Keyring::Result::Ok: return show_stage();
    case Keyring::Result::Wrong: {
      const std::string left = n_trf(n_trn("Wrong. %d attempt left.", "Wrong. %d attempts left.", n), static_cast<int>(n));
      return pin ? old_pin_page(left) : password_page(left);
    }
    case Keyring::Result::Removed: return master_page(n_tr("Too many wrong attempts: the app password was removed. Your site lists are safe."));
    case Keyring::Result::HardwareGone:
      return master_page(n_tr("The app password is locked to a TPM that doesn't open it: this is another computer, the TPM was cleared, or you may not use it. Nothing was removed."));
    case Keyring::Result::Damaged: return master_page(n_tr("The file with the app password is damaged. Your site lists are safe."));
  }
}

void MainWindow::master_page(const std::string &error) {
  const bool one = state_.stage() == AppState::Stage::AccountMaster;
  const bool pin = !state_.old_pin().empty();
  Page *page = front_page(
      one ? n_trf(n_tr("The account \"%s\" needs its master once."), state_.account().c_str())
      : pin ? n_tr("NexoPass now unlocks only with a password. Enter your master, then choose a password.")
            : n_tr("Enter the master of an account, then choose an app password."),
      error);
  auto *card = new Stack(true);
  N_Choice *which = nullptr;
  if (state_.accounts().size() > 1) {
    new Text(n_tr("Account"), RELIEF_TYPE_LABEL, RELIEF_TEXT_SECONDARY);
    which = new N_Choice(0, 0, 10, kField);
    for (const auto &a : state_.accounts()) {
      const int i = which->add(a.c_str());
      if (a == state_.account()) which->value(i);
    }
    N_Accessible::name(which, n_tr("Account"));
  }
  N_Input *in = field(n_tr("Master"), true);
  const auto go = [=, this] {
    if (busy_ || !in->size()) return;
    const std::string account = which ? state_.accounts().at(static_cast<std::size_t>(which->value())) : state_.account();
    slow([this, account, m = take(in)] { return state_.unlock_with_master(account, m); },
         [this, account](Vault::Opened o) {
           const std::string problem = open_problem(o, account);
           if (problem.empty()) show_stage();
           else master_page(problem);
         });
  };
  when_entered(in, go);
  show_switch({in});
  button(n_tr("Open"), go, RELIEF_STYLE_PRIMARY);
  card->end();
  if (state_.stage() == AppState::Stage::Password || state_.stage() == AppState::Stage::OldSecret) {
    button(n_tr("Back to the app password"), [this] { password_page(); }, RELIEF_STYLE_QUIET);
  }
  if (pin && !one) button(n_tr("I don't remember the master"), [this] { old_pin_page(); }, RELIEF_STYLE_QUIET);
  if (one) button(n_tr("Lock"), [this] { lock_now(); }, RELIEF_STYLE_QUIET);
  place(this, page, in);
}

void MainWindow::new_password_page(const std::string &error) {
  Page *page = front_page(n_tr("Choose an app password. It opens all your accounts on this device."), error);
  auto *card = new Stack(true);
  N_Input *a = field(n_tr("New app password"), true);
  N_Input *b = field(n_tr("Repeat it"), true);
  const auto go = [=, this] {
    if (busy_) return;
    const std::string problem = password_problem(a->value(), b->value());
    if (!problem.empty()) return new_password_page(problem);
    slow([this, p = std::string(a->value())] { state_.set_password(p); return true; }, [this](bool) {
      show_stage();
      if (state_.can_use_touch() && ask(n_tr("Unlock NexoPass with a fingerprint from now on? The password still works."), n_tr("Turn on"))) enable_touch();
    });
  };
  when_entered(b, go);
  show_switch({a, b});
  button(n_tr("Save"), go, RELIEF_STYLE_PRIMARY);
  card->end();
  new Text(n_tr("Keep your master as well: without it a new device can't be set up."), RELIEF_TYPE_LABEL, RELIEF_TEXT_MUTED);
  place(this, page, a);
}

void MainWindow::create_page(bool first, const std::string &start_name, const std::string &error) {
  Page *page = front_page(first ? n_tr("Welcome. Create your first account.") : n_tr("Each account has its own master and site list."), error);
  auto *card = new Stack(true);
  N_Input *name = field(n_tr("Account name"));
  name->value(start_name.c_str());
  N_Input *a = field(n_tr("Master: at least 3 different words"), true);
  N_Input *b = field(n_tr("Repeat the master"), true);
  auto *strength = new Text(" ", RELIEF_TYPE_LABEL, RELIEF_TEXT_MUTED);
  const auto rate = [=] {
    const std::string m = normalize_master(a->value());
    if (m.empty()) return strength->set(" ", RELIEF_TEXT_MUTED);
    switch (master_strength(m)) {
      case Strength::TooShort: return strength->set(n_tr("Too weak: use at least 3 different words, 12 characters."), RELIEF_TEXT_DANGER);
      case Strength::Minimum: return strength->set(n_tr("Weak: 3 words. One leaked password is enough to start guessing it."), RELIEF_TEXT_DANGER);
      case Strength::Recommended: return strength->set(n_tr("Good if the words are random."), RELIEF_TEXT);
      case Strength::Strong: return strength->set(n_tr("Strong if the words are random."), RELIEF_TEXT);
      case Strength::Safest: return strength->set(n_tr("The strongest, if the words are random."), RELIEF_TEXT);
    }
  };
  a->when(NTK_WHEN_CHANGED);
  a->on(rate);
  auto *line = row();
  auto *show = show_switch({a, b});
  button(n_tr("Random 6 words"), [=, this] {
    const std::string m = new_master(state_.words());
    a->value(m.c_str());
    b->value(m.c_str());
    show->value(1);
    show->do_callback();
    rate();
  });
  line->end();
  const auto go = [=, this] {
    if (busy_) return;
    const std::string n = normalize_user(name->value()).value_or("");
    const std::string m = normalize_master(a->value());
    std::string problem;
    if (!AppState::valid_account_name(n)) problem = n_tr("Account name: small letters, digits, - or _.");
    else if (std::ranges::find(state_.accounts(), n) != state_.accounts().end()) problem = n_trf(n_tr("There is already an account \"%s\"."), n.c_str());
    else if (m.size() > kMaxMasterBytes) problem = n_tr("The master is too long.");
    else if (master_strength(m) == Strength::TooShort) problem = n_tr("Too weak: use at least 3 different words, 12 characters.");
    else if (m != normalize_master(b->value())) problem = n_tr("The masters are different.");
    if (!problem.empty()) return create_page(first, name->value(), problem);
    slow([this, n, m] { state_.create_account(n, m); return state_.check_words(); },
         [this](const std::string &words) {
           show_stage();
           tell(n_trf(n_tr("Check words: %s\n\nEvery device shows the same two words for the same master."), words.c_str()));
         });
  };
  when_entered(b, go);
  button(n_tr("Create account"), go, RELIEF_STYLE_PRIMARY);
  card->end();
  if (!first) button(n_tr("Cancel"), [this] { show_stage(); }, RELIEF_STYLE_QUIET);
  place(this, page, a);
}

// ------------------------------------------------------------ the site list

void MainWindow::main_page() {
  N_Group::current(nullptr);
  if (root_) {
    remove(root_);
    Ntk::delete_widget(root_);
  }
  open_site_.clear();
  split_ = new N_Split_View(0, 0, w(), h());
  split_->sidebar_width(side_width(w()));
  root_ = split_;

  auto *side = new N_Flex(0, 0, 360, h(), N_Flex::COLUMN);
  side_ = side;
  side->margin(kPagePadding, kPagePadding, kPagePadding, kPagePadding);
  side->gap(10);
  auto *top = row();
  auto *account = new N_Choice(0, 0, 10, 10);
  for (const auto &a : state_.accounts()) {
    const int i = account->add(a.c_str());
    if (a == state_.account()) account->value(i);
  }
  const int add_account = account->add(n_tr("New account…"));
  N_Accessible::name(account, n_tr("Account"));
  account->on([=, this] {
    if (busy_) return;
    if (account->value() == add_account) return create_page(false, "");
    const std::string name = state_.accounts().at(static_cast<std::size_t>(account->value()));
    slow([this, name] { state_.choose_account(name); return true; }, [this](bool) { show_stage(); });
  });
  top->fit(button(n_tr("Lock"), [this] { lock_now(); }));
  top->end();
  side->fixed(top, kRow);

  search_ = new N_Search_Input(0, 0, 10, 10);
  search_->placeholder(n_tr("Search sites or logins"));
  search_->when(NTK_WHEN_CHANGED);
  search_->on([this] { refresh_list(); });
  N_Accessible::name(search_, n_tr("Search sites or logins"));
  side->fixed(search_, kField);
  filter_ = new N_Segmented(0, 0, 10, 10);
  filter_->add(n_tr("All"));
  filter_->add(n_tr("Favorites"));
  filter_->add(n_tr("Alerts"));
  filter_->value(0);
  filter_->on([this] { refresh_list(); });
  side->fixed(filter_, 34);

  list_ = new N_Data_View(0, 0, 10, 10);
  list_->column(n_tr("Site"));
  list_->column(n_tr("Login"));
  list_->column("", 34, NTK_ALIGN_CENTER);
  list_->model(&rows_);
  N_Accessible::name(list_, n_tr("Sites"));
  list_->on([this] {
    const int r = list_->value();
    if (busy_ || r < 0 || r >= static_cast<int>(shown_.size())) return;
    detail(shown_[static_cast<std::size_t>(r)]);
    split_->show_content(true);
  });
  list_->activated.connect([this](int r) {
    if (!busy_ && r >= 0 && r < static_cast<int>(shown_.size())) copy_password(shown_[static_cast<std::size_t>(r)]);
  });
  if (kOnPhone && !(state_.uses_hardware() && state_.in_hardware())) {  // the overview, which says it, is out of sight here
    auto *off = new Text(n_tr("Secure hardware: off, only the password protects the masters"), RELIEF_TYPE_LABEL, RELIEF_TEXT_DANGER);
    side->fixed(off, off->height_for(w() - 2 * kPagePadding));
  }
  auto *bottom = row();
  button(n_tr("Add site"), [this] { add_page(); }, RELIEF_STYLE_PRIMARY);
  bottom->fit(button(n_tr("Settings"), [this] { settings_page(); }));
  bottom->end();
  side->fixed(bottom, kRow);
  side->end();

  content_ = new Page(kPageWidth, Page::Place::Side);
  split_->sidebar(side);
  split_->content(content_);
  split_->end();
  N_Group::current(nullptr);
  add(split_);
  resizable(split_);
  split_->resize(0, 0, w(), h());
  split_->show_content(false);
  refresh_list();
  overview();
  if (!kOnPhone) search_->take_focus();  // there it would open the keyboard over the list
  redraw();
  if (state_.take_restored()) {
    n_alert("%s", n_tr("The site list was damaged, so NexoPass went back to the previous copy. Your last change may be missing. The damaged file was kept."));
  }
  update_breaches(false);
}

void MainWindow::refresh_list() {
  if (!list_) return;
  const std::string q = normalize_user(search_->value()).value_or("");
  const bool address = q.find('.') != q.npos && q.find('@') == q.npos;
  const auto site = address ? normalize_site(q) : std::nullopt;
  shown_.clear();
  for (const Record &r : state_.vault()->current()) {
    if (filter_->value() == 1 && !state_.favorite(r)) continue;
    if (filter_->value() == 2 && state_.alerts(r).empty()) continue;
    if (r.site.find(q) != r.site.npos || r.user.find(q) != r.user.npos || site == r.site) shown_.push_back(r);
  }
  const std::string order = state_.text_setting("site_order", "name");
  if (order == "recent") std::ranges::stable_sort(shown_, std::greater{}, &Record::since);
  if (order == "oldest") std::ranges::stable_sort(shown_, {}, &Record::since);
  const bool hide = state_.bool_setting("hide_logins", false);
  rows_.clear();
  for (const Record &r : shown_) {
    rows_.add({r.site, r.user.empty() || !hide ? r.user : "••••••", !state_.alerts(r).empty() ? "!" : state_.favorite(r) ? "★" : ""});
  }
  list_->empty_text(q.empty() ? n_tr("Nothing here yet") : n_tr("No matching sites"));
  for (std::size_t i = 0; i < shown_.size(); i++) if (shown_[i].site + "\n" + shown_[i].user == open_site_) list_->value(static_cast<int>(i));
}

void MainWindow::content(const std::function<void(Page *)> &build) {
  N_Group::current(nullptr);
  Page *old = content_;
  content_ = new Page(kPageWidth, Page::Place::Side);
  content_->resize(old->x(), old->y(), old->w(), old->h());
  content_->stack()->begin();
  auto *top = row();
  top->fit(button(n_tr("Back"), [this] { overview(); split_->show_content(false); }));
  new N_Box(0, 0, 10, 10);  // the rest of the line
  top->end();
  N_Widget *back = content_->stack()->child(0);
  if (!split_->collapsed()) back->hide();
  focus_ = nullptr;
  build(content_);
  N_Group::current(nullptr);
  split_->remove(old);
  Ntk::delete_widget(old);
  split_->content(content_);
  split_->resize(split_->x(), split_->y(), split_->w(), split_->h());
  content_->arrange();
  if (focus_) focus_->take_focus();  // only now it is in the window
}

void MainWindow::overview() {
  list_->deselect_all();  // a click on the site that was open opens it again
  open_site_.clear();
  content([this](Page *) {
    const Records current = state_.vault()->current();
    new Text(n_tr("Your sites"), RELIEF_TYPE_2XL);
    const auto n = static_cast<unsigned long>(current.size());
    new Text(n_trf(n_trn("%d site in \"%s\"", "%d sites in \"%s\"", n), static_cast<int>(n), state_.account().c_str()), RELIEF_TYPE_BODY, RELIEF_TEXT_SECONDARY);
    Records alerts;
    for (const Record &r : current) if (!state_.alerts(r).empty()) alerts.push_back(r);
    auto *card = new Stack(true);
    if (current.empty()) {
      new Text(n_tr("Add a site and choose how its password looks. Then copy it here whenever you need it."));
    } else if (alerts.empty()) {
      new Text(n_tr("No breach reports for your sites."), RELIEF_TYPE_STRONG);
    } else {
      new Text(n_tr("Check these sites: passwords leaked from them after you saved yours."), RELIEF_TYPE_STRONG, RELIEF_TEXT_DANGER);
      for (const Record &r : alerts) button(r.label().c_str(), [this, r] { detail(r); split_->show_content(true); });
    }
    new Text(n_trf(n_tr("Have I Been Pwned, list from %s"), state_.breaches().updated().c_str()), RELIEF_TYPE_CAPTION, RELIEF_TEXT_MUTED);
    card->end();
    protection();
  });
}

/// Whether the TPM guards the masters is said here, not left to be guessed.
void MainWindow::protection() {
  const bool on = state_.uses_hardware() && state_.in_hardware();
  auto *card = new Stack(true);
  const char *const title = kOnPhone ? (on ? n_tr("Secure hardware: on") : n_tr("Secure hardware: off, only the password protects the masters"))
                                     : (on ? n_tr("TPM: on") : n_tr("TPM: off, only the password protects the masters"));
  new Text(title, RELIEF_TYPE_STRONG, on ? RELIEF_TEXT : RELIEF_TEXT_DANGER);
  new Text(hardware_text(state_.hardware(), state_.uses_hardware()), RELIEF_TYPE_LABEL, RELIEF_TEXT_SECONDARY);
  if (on) new Text(kOnPhone ? n_tr("Keep your masters on paper: after a reset of the phone, only they open the app.")
                          : n_tr("Keep your masters on paper: after clearing the TPM or changing the mainboard, only they open the app."), RELIEF_TYPE_LABEL, RELIEF_TEXT_SECONDARY);
  card->end();
}

namespace {

/// Runs something later, unless the widgets around it are gone by then.
class HideTimer : public N_Box {
 public:
  HideTimer(double seconds, std::function<void()> run) : N_Box(0, 0, 0, 0), run_(std::move(run)) {
    hide();
    Ntk::add_timeout(seconds, ring, this);
  }
  ~HideTimer() override { Ntk::remove_timeout(ring, this); }

 private:
  static void ring(void *self) {
    auto *t = static_cast<HideTimer *>(self);
    Ntk::delete_widget(t);
    t->run_();
  }
  std::function<void()> run_;
};

std::string copied_text(int s) {
  return n_trf(n_trn("Copied. The clipboard is cleared in %d second.", "Copied. The clipboard is cleared in %d seconds.", static_cast<unsigned long>(s)), s);
}

/// A password in dots, with Copy and Show. It is made on another thread.
class PasswordRow {
 public:
  PasswordRow(AppState &state, const Record &r, std::function<void(const std::string &)> say) {
    auto *text = new Text("••••••••••••", RELIEF_TYPE_LG);
    text->labelfont(NTK_COURIER);
    text->break_anywhere();
    auto *line = row();
    // The widgets own this together: it is wiped with the last of them.
    struct Hidden { std::string value; ~Hidden() { wipe(value); } };
    auto password = std::make_shared<Hidden>();
    auto *copy = new N_Button(0, 0, 10, 10, n_tr("Copy password"));
    auto *show = new N_Button(0, 0, 10, 10, n_tr("Show"));
    N_Relief::style(copy, r.current() ? RELIEF_STYLE_PRIMARY : RELIEF_STYLE_KEY);
    show->deactivate();
    copy->deactivate();
    line->end();
    const auto arrange = [text] {
      for (N_Group *g = text->parent(); g; g = g->parent()) if (auto *p = dynamic_cast<Page *>(g)) return p->arrange();
    };
    auto shown = std::make_shared<int>(0);  // counts, so that an old timer doesn't hide a new view
    const auto hide = [=] {
      ++*shown;
      text->set("••••••••••••", RELIEF_TEXT);
      show->label(n_tr("Show"));
      arrange();
    };
    show->on([=, &state] {
      if (*shown % 2) return hide();
      const int now = ++*shown;
      text->set(password->value, RELIEF_TEXT);
      show->label(n_tr("Hide"));
      arrange();
      N_Group::current(nullptr);
      show->parent()->add(new HideTimer(std::max(1, state.int_setting("reveal_seconds", 15)), [=] { if (*shown == now) hide(); }));
    });
    copy->on([=, &state] {
      const int s = std::max(1, state.int_setting("clip_seconds", 30));
      copy_secret(password->value, s);
      say(copied_text(s));
    });
    const auto mode = Mode::parse(r.mode);
    if (!mode) {
      text->set(n_trf(n_tr("This version can't make a password of the kind \"%s\"."), r.mode.c_str()), RELIEF_TEXT_DANGER);
      return;
    }
    N_Task::run([master = state.master(), words = &state.words(), r, mode = *mode] { return make_password(master, *words, r.site, r.user, r.version, mode); },
                [=](std::string p) {
                  password->value = p;
                  wipe(p);
                  show->activate();
                  copy->activate();
                },
                text);
  }
};

}  // namespace

/// Without opening the site: a double click in the list, or Enter.
void MainWindow::copy_password(const Record &r) {
  const auto mode = Mode::parse(r.mode);
  if (!mode) return;
  slow([this, r, mode = *mode] { return make_password(state_.master(), state_.words(), r.site, r.user, r.version, mode); }, [this](std::string p) {
    const int s = std::max(1, state_.int_setting("clip_seconds", 30));
    copy_secret(p, s);
    wipe(p);
    say(copied_text(s));
  });
}

void MainWindow::detail(const Record &r) {
  open_site_ = r.site + "\n" + r.user;
  content([this, r](Page *page) {
    auto *head = row();
    new Text(r.site, RELIEF_TYPE_2XL);
    head->fit(button(state_.favorite(r) ? n_tr("Remove from favorites") : n_tr("Add to favorites"), [this, r] {
      changed([&] { state_.toggle_option(Vault::favorite_id(r)); });
      refresh_list();
      detail(r);
    }));
    head->end();
    if (!r.user.empty()) new Text(r.user, RELIEF_TYPE_BODY, RELIEF_TEXT_SECONDARY);
    auto *card = new Stack(true);
    new Text(n_trf(n_tr("Version %d, %s, since %s"), r.version, mode_text(r.mode).c_str(), r.since.c_str()), RELIEF_TYPE_LABEL, RELIEF_TEXT_SECONDARY);
    const PasswordRow password(state_, r, [this](const std::string &t) { say(t); });
    auto *answer = new Text(n_tr("Asks Have I Been Pwned with the first 5 characters of the password's SHA-1, nothing else."), RELIEF_TYPE_CAPTION, RELIEF_TEXT_MUTED);
    button(n_tr("Check if this password leaked"), [=, this] { check_leak(r, answer); });
    card->end();

    const auto &reports = state_.breaches().reports(r.site);
    if (state_.bool_setting("breach_alerts", true) && !reports.empty()) {
      const bool open = !state_.alerts(r).empty();
      auto *breaches = new Stack(true);
      new Text(open ? n_tr("Passwords leaked from this site") : n_tr("Breach history"), RELIEF_TYPE_LG, open ? RELIEF_TEXT_DANGER : RELIEF_TEXT);
      new Text(n_tr("Only the short site name was compared. Look at the address before you act."), RELIEF_TYPE_LABEL, RELIEF_TEXT_SECONDARY);
      for (const BreachReport &b : reports) {
        auto *line = row();
        new Text(b.domain + "  ·  " + b.date);
        if (b.concerns(r)) {
          line->fit(button(state_.dismissed(r, b) ? n_tr("Restore") : n_tr("Not my site"), [this, r, b] {
            changed([&] { state_.toggle_option(Vault::dismissal_id(r, b.domain, b.date)); });
            refresh_list();
            detail(r);
          }));
        } else {
          auto *old = new Text(n_tr("before your version"), RELIEF_TYPE_LABEL, RELIEF_TEXT_MUTED);
          old->align(NTK_ALIGN_RIGHT | NTK_ALIGN_INSIDE | NTK_ALIGN_WRAP);
          line->fit(old);
        }
        line->end();
      }
      breaches->end();
    }

    auto *change = new Stack(true);
    new Text(n_tr("Change the password"), RELIEF_TYPE_LG);
    new Text(n_trf(n_tr("Makes version %d. The old one stays in the history. Then set the new password on the site."), r.version + 1), RELIEF_TYPE_LABEL, RELIEF_TEXT_SECONDARY);
    const auto mode = mode_picker(Mode::parse(r.mode).value_or(Mode{}));
    button(n_tr("Make a new version"), [this, r, mode] {
      Record next = r;
      changed([&] { next = state_.vault()->rotate(r, *mode); });
      refresh_list();
      detail(next);
    });
    change->end();

    Records old;
    for (const Record &o : state_.vault()->records()) if (o.same_site(r) && !o.current()) old.push_back(o);
    std::ranges::sort(old, std::greater{}, &Record::version);
    if (!old.empty()) new Text(n_tr("Older versions"), RELIEF_TYPE_LG);
    for (const Record &o : old) {
      auto *line = row();
      new Text(n_trf(n_tr("Version %d, %s, until %s"), o.version, mode_text(o.mode).c_str(), o.until.c_str()));
      auto *box = new Stack(true);
      box->end();
      box->hide();
      line->remove(box);
      page->stack()->add(box);
      auto *open = button(n_tr("Open"), {});
      open->on([=, this] {
        if (!box->children()) {
          box->begin();
          const PasswordRow password(state_, o, [this](const std::string &t) { say(t); });
          button(n_tr("Delete this version"), [this, r, o] {
            if (!ask(n_trf(n_tr("Delete version %d from the history?"), o.version), n_tr("Delete"))) return;
            if (state_.stage() != AppState::Stage::Open) return;
            changed([&] { state_.vault()->remove_version(o); });
            detail(r);
          }, RELIEF_STYLE_DANGER);
          box->end();
        }
        if (box->visible()) box->hide();
        else box->show();
        open->label(box->visible() ? n_tr("Close") : n_tr("Open"));
        content_->arrange();
      });
      line->fixed(open, 96);
      line->end();
      page->stack()->insert(*line, box);  // the opened version goes below its line
    }

    // Last, far from what is used every day.
    button(n_tr("Remove site"), [this, r] {
      if (!ask(n_trf(n_tr("Remove %s and its history? The password doesn't change: you can add the site again."), r.label().c_str()), n_tr("Remove"))) return;
      if (state_.stage() != AppState::Stage::Open) return;  // locked meanwhile
      changed([&] { state_.vault()->remove_site(r); });
      refresh_list();
      overview();
    }, RELIEF_STYLE_DANGER);
  });
}

void MainWindow::check_leak(const Record &r, Text *answer) {
  const auto mode = Mode::parse(r.mode);
  if (busy_ || !mode) return;
  answer->set(n_tr("Checking…"), RELIEF_TEXT_MUTED);
  struct Answer { long count = -1; };
  N_Task::run(
      [master = state_.master(), words = &state_.words(), r, mode = *mode]() -> Answer {
        std::string password = make_password(master, *words, r.site, r.user, r.version, mode);
        const RangeQuery q = range_query(password);
        wipe(password);
        try {
          return {count_in_range(https_get(kRangeUrl + q.prefix), q.suffix)};
        } catch (const std::exception &) {
          return {};
        }
      },
      [this, answer](Answer a) {
        if (a.count < 0) answer->set(n_tr("Could not reach Have I Been Pwned. Nothing was checked."), RELIEF_TEXT_DANGER);
        else if (a.count == 0) answer->set(n_tr("This password is in no known leak. That is no proof that it never leaked."), RELIEF_TEXT);
        else answer->set(n_tr("This password is in known leaks, most likely from this site. Make a new version and set it on the site now."), RELIEF_TEXT_DANGER);
        if (content_) content_->arrange();
      },
      answer);
}

void MainWindow::add_page() {
  list_->deselect_all();
  if (!split_ || busy_) return;
  open_site_.clear();
  content([this](Page *page) {
    new Text(n_tr("Add a site"), RELIEF_TYPE_2XL);
    auto *card = new Stack(true);
    N_Input *site = field(n_tr("Site: a name or an address"));
    auto *saved = new Text(n_tr("For example discord, allegro.pl or a link."), RELIEF_TYPE_LABEL, RELIEF_TEXT_MUTED);
    auto *instead = new N_Button(0, 0, 10, kRow);
    instead->hide();
    N_Input *user = field(n_tr("Login (optional)"));
    auto *hint = new Text("", RELIEF_TYPE_LABEL, RELIEF_TEXT_DANGER);
    hint->hide();
    new Text(n_tr("Start at version (1, unless you changed this password before)"), RELIEF_TYPE_LABEL, RELIEF_TEXT_SECONDARY);
    auto *version = new N_Slider_Field(0, 0, 10, kRow, n_tr("Version"));
    version->bounds(1, 9999);
    version->step(1);
    version->value(1);
    const auto mode = mode_picker(Mode::parse(state_.text_setting("default_mode", "words")).value_or(Mode{}));
    const auto look = [=, this] {
      const auto name = normalize_site(site->value());
      const auto other = distinct_site(site->value());
      const auto login = normalize_user(user->value());
      if (!site->size()) saved->set(n_tr("For example discord, allegro.pl or a link."), RELIEF_TEXT_MUTED);
      else if (!name) saved->set(n_tr("This isn't a site name."), RELIEF_TEXT_DANGER);
      else if (other) saved->set(n_trf(n_tr("Unrelated sites are shortened to \"%s\", too. They would get the same password for the same login."), name->c_str()), RELIEF_TEXT_DANGER);
      else saved->set(n_trf(n_tr("Saved as: %s"), name->c_str()), RELIEF_TEXT);
      if (other) {
        instead->copy_label(n_trf(n_tr("Use \"%s\""), other->c_str()).c_str());
        instead->show();
      } else {
        instead->hide();
      }
      hint->hide();
      if (name && login) {
        const Records current = state_.vault()->current();
        const Records similar = similar_sites(*name, *login, current);
        if (std::ranges::any_of(current, [&](const Record &r) { return r.site == *name && r.user == *login; })) {
          hint->set(n_tr("This site and login are on your list already."), RELIEF_TEXT_DANGER);
          hint->show();
        } else if (!similar.empty()) {
          hint->set(n_trf(n_tr("Did you mean %s?"), similar.front().label().c_str()), RELIEF_TEXT);
          hint->show();
        }
      }
      page->arrange();
    };
    for (N_Input *in : {site, user}) {
      in->when(NTK_WHEN_CHANGED);
      in->on(look);
    }
    instead->on([=] {
      if (const auto other = distinct_site(site->value())) site->value(other->c_str());
      look();
    });
    button(n_tr("Add"), [=, this] {
      const auto name = normalize_site(site->value());
      const auto login = normalize_user(user->value());
      if (!name || !login) return say(n_tr("Enter a site first."), true);
      std::optional<Record> added;
      changed([&] { added = state_.vault()->add(*name, *login, static_cast<int>(version->value()), *mode); });
      refresh_list();
      if (added) detail(*added);
    }, RELIEF_STYLE_PRIMARY);
    card->end();
    focus_ = site;
  });
  split_->show_content(true);
}

// --------------------------------------------------------------- settings

void MainWindow::confirm(const std::string &why, std::function<void()> then) {
  const char *typed = n_password("%s", "", why.c_str());
  std::string password = typed ? typed : "";
  if (password.empty() || state_.stage() != AppState::Stage::Open) return;
  slow([this, password] { return state_.confirm(password); },
       [this, then = std::move(then)](Keyring::Result r) {
         if (r == Keyring::Result::Ok) return then();
         if (r == Keyring::Result::Removed) lock_now();
         else say(n_tr("Wrong password."), true);
       });
  wipe(password);
}

void MainWindow::settings_page() {
  list_->deselect_all();
  if (!split_ || busy_) return;
  open_site_.clear();
  content([this](Page *page) {
    new Text(n_tr("Settings"), RELIEF_TYPE_2XL);
    account_settings(page->stack());
    security_settings(page->stack());
    password_settings(page->stack());
    breach_settings(page->stack());
    look_settings(page->stack());
    new Text(n_trf(n_tr("NexoPass %s, made by Nexoniarz. Apache License 2.0."), NEXOPASS_VERSION), RELIEF_TYPE_LABEL, RELIEF_TEXT_MUTED);
  });
  split_->show_content(true);
}

namespace {
/// A plane with a title in the page; closes itself.
class Section {
 public:
  Section(Stack *parent, const char *title) : parent_(parent) {
    parent->begin();
    new Text(title, RELIEF_TYPE_LG);
    card_ = new Stack(true);
  }
  ~Section() {
    card_->end();
    parent_->begin();
  }
  Section(const Section &) = delete;
  Section &operator=(const Section &) = delete;

 private:
  Stack *parent_, *card_;
};
}  // namespace

void MainWindow::account_settings(Stack *parent) {
  const Section section(parent, n_trf(n_tr("Account \"%s\""), state_.account().c_str()).c_str());
  auto *files = row();
  button(n_tr("Export…"), [this] { export_list(); });
  button(n_tr("Import…"), [this] { import_list(); });
  files->end();
  new Text(n_tr("An export opens only with this account's master."), RELIEF_TYPE_LABEL, RELIEF_TEXT_MUTED);
  auto *more = row();
  button(n_tr("Show master"), [this] {
    confirm(n_tr("App password, to show the master:"), [this] { tell(n_trf(n_tr("Make sure nobody is looking.\n\n%s"), text(state_.master()).c_str())); });
  });
  button(n_tr("Check words"), [this] {
    slow([this] { return state_.check_words(); }, [](const std::string &w) { tell(w); });
  });
  button(n_tr("Rename…"), [this] {
    const char *typed = n_input("%s", state_.account().c_str(), n_tr("New name of the account:"));
    const std::string name = normalize_user(typed ? typed : "").value_or("");
    if (name.empty() || name == state_.account() || state_.stage() != AppState::Stage::Open) return;
    if (!AppState::valid_account_name(name)) return say(n_tr("Account name: small letters, digits, - or _."), true);
    slow([this, name] { state_.rename_account(name); return true; }, [this](bool) { show_stage(); });
  });
  more->end();
  button(n_tr("Remove this account from the device…"), [this] {
    if (!ask(n_trf(n_tr("Remove \"%s\" with its site list from this device? Export it first if you have no other copy."), state_.account().c_str()), n_tr("Remove"))) return;
    confirm(n_tr("App password, to remove the account:"), [this] {
      slow([this] { state_.detach_account(); return true; }, [this](bool) { show_stage(); });
    });
  }, RELIEF_STYLE_DANGER);
}

void MainWindow::security_settings(Stack *parent) {
  const Section section(parent, n_tr("App password"));
  protection();
  button(n_tr("Change the app password…"), [this] {
    confirm(n_tr("Your app password now:"), [this] { new_password_page(); });
  });
  if (state_.can_use_touch()) {
    auto *touch = new N_Switch(0, 0, 10, 32, n_tr("Unlock with a fingerprint"));
    touch->value(state_.uses_touch());
    touch->on([=, this] {
      const bool on = touch->value();
      touch->value(state_.uses_touch());  // moves only when it is done
      if (on) confirm(n_tr("App password, to turn on the fingerprint:"), [this] { enable_touch(); });
      else changed([&] { state_.disable_touch(); touch->value(0); });
    });
    new Text(n_tr("Every finger set up on this phone opens NexoPass. Adding one turns this off."), RELIEF_TYPE_LABEL, RELIEF_TEXT_MUTED);
  }
  std::vector<std::pair<std::string, std::string>> minutes;
  for (const int n : {1, 5, 15, 30, 60}) minutes.emplace_back(std::to_string(n), n_trf(n_trn("%d minute", "%d minutes", static_cast<unsigned long>(n)), n));
  choice(state_, n_tr("Lock when not used for"), "auto_lock", std::to_string(std::max(1, state_.int_setting("auto_lock", 5))), minutes);
  choice(state_, n_tr("Wrong attempts allowed"), "max_attempts", std::to_string(state_.max_attempts()), {{"3", "3"}, {"5", "5"}, {"10", "10"}});
}

void MainWindow::password_settings(Stack *parent) {
  const Section section(parent, n_tr("Passwords"));
  new Text(n_tr("New sites get"), RELIEF_TYPE_LABEL, RELIEF_TEXT_SECONDARY);
  mode_picker(Mode::parse(state_.text_setting("default_mode", "words")).value_or(Mode{}), [this](const Mode &m) { state_.set_setting("default_mode", m.str()); });
  choice(state_, n_tr("Hide a shown password after"), "reveal_seconds", std::to_string(state_.int_setting("reveal_seconds", 15)), seconds({5, 10, 15, 30, 60}));
  choice(state_, n_tr("Clear the clipboard after"), "clip_seconds", std::to_string(state_.int_setting("clip_seconds", 30)), seconds({10, 15, 30, 60, 120}));
}

void MainWindow::breach_settings(Stack *parent) {
  const Section section(parent, n_tr("Breach alerts"));
  toggle(state_, n_tr("Warn about sites that leaked passwords"), "breach_alerts", [this] { refresh_list(); });
  toggle(state_, n_tr("Download the list every day"), "live_breaches");
  new Text(n_tr("The whole public list from Have I Been Pwned is downloaded and compared here. Your sites and logins are never sent."), RELIEF_TYPE_LABEL, RELIEF_TEXT_MUTED);
  button(n_trf(n_tr("Update now (list from %s)"), state_.breaches().updated().c_str()).c_str(), [this] { update_breaches(true); });
}

void MainWindow::look_settings(Stack *parent) {
  const Section section(parent, n_tr("Look"));
  choice(state_, n_tr("Theme"), "theme", state_.text_setting("theme", "system"),
         {{"system", n_tr("Like the system")}, {"dark", n_tr("Dark")}, {"light", n_tr("Light")}}, [this] {
           const std::string t = state_.text_setting("theme", "system");
           if (t == "system") N_Relief::follow_system(true);
           else N_Relief::theme(t == "dark" ? RELIEF_DARK : RELIEF_LIGHT);
         });
  choice(state_, n_tr("Sort sites by"), "site_order", state_.text_setting("site_order", "name"),
         {{"name", n_tr("Name")}, {"recent", n_tr("Newest password first")}, {"oldest", n_tr("Oldest password first")}}, [this] { refresh_list(); });
  auto *hide = new N_Switch(0, 0, 10, 32, n_tr("Hide logins in the list"));
  hide->value(state_.bool_setting("hide_logins", false));
  hide->on([=, this] {
    state_.set_setting("hide_logins", hide->value() ? "true" : "false");
    refresh_list();
  });
}

void MainWindow::export_list() {
  // Encrypted before the dialog opens: the app may lock while it is open.
  slow([this] { return state_.export_list(); }, [this](const Bytes &data) {
    N_Native_File_Chooser chooser(N_Native_File_Chooser::BROWSE_SAVE_FILE);
    chooser.title(n_tr("Export the site list"));
    chooser.options(N_Native_File_Chooser::SAVEAS_CONFIRM);
    chooser.preset_file(("nexopass-" + state_.account() + "-" + today() + ".pgp").c_str());
    if (chooser.show() != 0 || !chooser.filename()) return;
    try {
      write_file(utf8_path(chooser.filename()), data);
      say(n_tr("Exported."));
    } catch (const std::exception &e) {
      say(n_trf(n_tr("Could not save: %s"), e.what()), true);
    }
  });
}

void MainWindow::import_list() {
  N_Native_File_Chooser chooser(N_Native_File_Chooser::BROWSE_FILE);
  chooser.title(n_tr("Import a site list"));
  if (chooser.show() != 0 || !chooser.filename() || state_.stage() != AppState::Stage::Open) return;
  slow(
      [this, path = utf8_path(chooser.filename())] {
        if (fs::file_size(path) > kMaxFile) throw std::runtime_error("The file is too big");
        return state_.import_list(read_file(path).value());
      },
      [this](std::optional<int> n) {
        refresh_list();
        if (!n) return say(n_tr("Can't open it: it is from another master, or not a NexoPass export."), true);
        say(n_trf(n_trn("Imported %d new entry.", "Imported %d new entries.", static_cast<unsigned long>(*n)), *n));
      });
}

/// Once a day after unlocking, or when asked to. Fails silently unless asked.
void MainWindow::update_breaches(bool asked) {
  if (updating_) return;
  if (!asked && (!state_.bool_setting("live_breaches", true) || !state_.bool_setting("breach_alerts", true) || !state_.breaches_are_old())) return;
  updating_ = true;
  N_Task::run(
      [date = today()]() -> std::string {
        try {
          return catalogue_to_tsv(https_get(kCatalogueUrl), date);
        } catch (const std::exception &) {
          return "";
        }
      },
      [this, asked](const std::string &tsv) {
        updating_ = false;
        if (tsv.empty()) {
          if (asked) say(n_tr("Could not download the list. The old one is still used."), true);
          return;
        }
        if (busy_) return;  // tomorrow, or when asked
        changed([&] { state_.set_breaches(tsv); });
        if (state_.stage() != AppState::Stage::Open) return;
        refresh_list();
        if (asked) {
          say(n_tr("The breach list is up to date."));
          settings_page();
        } else if (open_site_.empty() && content_ && !split_->showing_content()) {
          overview();
        }
      },
      this);
}

}  // namespace nexopass
