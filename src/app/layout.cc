// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "app/layout.h"

#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>

namespace nexopass {

namespace {
constexpr int kGap = 12, kPlanePadding = 18;
}

Text::Text(const std::string &text, Relief_Type type, Relief_Role role) : N_Box(0, 0, 10, 10) {
  const Relief_Type_Style style = N_Relief::type(type);
  box(NTK_NO_BOX);
  align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_WRAP);  // centered beside a button
  labelsize(style.size);
  if (style.weight >= 600) labelfont(NTK_HELVETICA_BOLD);
  set(text, role);
}

void Text::set(const std::string &text, Relief_Role role) {
  text_ = text;
  copy_label(text.c_str());
  labelcolor(N_Relief::color(role));
  redraw_label();
}

int Text::height_for(int width) {
  n_font(labelfont(), labelsize());
  if (break_anywhere_) {
    std::string lines, line;
    for (std::size_t i = 0; i < text_.size();) {
      std::size_t next = i + 1;
      while (next < text_.size() && (static_cast<unsigned char>(text_[next]) & 0xC0) == 0x80) next++;  // the rest of a UTF-8 character
      const std::string letter = text_.substr(i, next - i);
      if (!line.empty() && n_width((line + letter).c_str()) > width) {
        const std::size_t dash = line.rfind('-');
        const std::size_t end = dash == std::string::npos ? line.size() : dash + 1;
        (lines += line.substr(0, end)) += '\n';
        line.erase(0, end);
      }
      line += letter;
      i = next;
    }
    copy_label((lines + line).c_str());
  }
  int w = width, h = 0;
  n_measure(label(), w, h, 0);
  return h + 2;
}

void Text::draw() {
  n_font(labelfont(), labelsize());
  n_color(labelcolor());
  n_draw(label(), x(), y(), w(), h(), align() & ~NTK_ALIGN_INSIDE, nullptr, 0);
}

std::string literal(const std::string &text, bool button) {
  std::string out;
  for (const char c : text) {
    if (c == '@' || (button && c == '&')) out += c;
    out += c;
  }
  return out;
}

Stack::Stack(bool plane) : N_Card(0, 0, 10, 10), plane_(plane), gap_(kGap) {
  resizable(nullptr);
  if (!plane_) color(N_Relief::color(RELIEF_GROUND));  // the round corners of the cards in it show this
}

int Stack::arrange(int left, int top, int width, int side, int above) {
  const int pad = (plane_ ? kPlanePadding : 0) + side;
  const int edge = (plane_ ? kPlanePadding : 0) + above;
  int at = top + edge;
  bool any = false;
  for (int i = 0; i < children(); i++) {
    N_Widget *c = child(i);
    if (!c->visible()) continue;
    if (any) at += gap_;
    any = true;
    const int inner = width - 2 * pad;
    if (auto *stack = dynamic_cast<Stack *>(c)) {
      at += stack->arrange(left + pad, at, inner);
      continue;
    }
    auto *text = dynamic_cast<Text *>(c);
    const int height = text ? text->height_for(inner) : c->h();
    c->resize(left + pad, at, inner, height);
    at += height;
  }
  const int height = at + edge - top;
  N_Widget::resize(left, top, width, height);  // the children are in place already
  init_sizes();
  return height;
}

void Stack::draw() {
  if (plane_) N_Card::draw();
  else draw_children();
}

Page::Page(int max_width, Place place) : N_Scroll(0, 0, 10, 10), max_width_(max_width), place_(place) {
  type(N_Scroll::VERTICAL);
  box(NTK_FLAT_BOX);
  color(N_Relief::color(RELIEF_GROUND));
  stack_ = new Stack;
  stack_->end();
  end();
}

void Page::arrange() {
  // The stack starts at the very corner, its margins inside: N_Scroll counts
  // from the first pixel of its child, and would take a margin for scrolling.
  int room = std::max(w(), 4 * kPagePadding);
  if (place_ == Place::Side) room = std::min(room, max_width_ + 2 * kPagePadding);
  const int side = std::max(kPagePadding, (room - max_width_) / 2);
  const int scrolled = std::max(0, y() - stack_->y());
  const int height = stack_->arrange(x(), y() - scrolled, room, side, kPagePadding);
  const int most = std::max(0, height - h());
  if (center_ && most == 0) {
    stack_->arrange(x(), y(), room, side, kPagePadding + (h() - height) / 2);
  } else if (scrolled > most) {  // it got shorter
    stack_->arrange(x(), y() - most, room, side, kPagePadding);
  }
  redraw();
}

void Page::resize(int X, int Y, int W, int H) {
  N_Scroll::resize(X, Y, W, H);
  arrange();
}

}  // namespace nexopass
