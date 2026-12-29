// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Pages that scroll: things below each other, texts that wrap.
#pragma once

#include <NTK/N_Box.H>
#include <NTK/N_Card.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scroll.H>

#include <string>

namespace nexopass {

/// Room around a page. The scrollbar (16) is in it, so both sides look the same.
constexpr int kPagePadding = 20;

/// Text that wraps to its width and is as high as it needs. An @ in it is only
/// an @: labels of NTK would draw a symbol, and swallow part of a password.
class Text : public N_Box {
 public:
  explicit Text(const std::string &text, Relief_Type type = RELIEF_TYPE_BODY, Relief_Role role = RELIEF_TEXT);
  void set(const std::string &text, Relief_Role role);
  int height_for(int width);
  /// For passwords: long ones go on in the next line, after a "-" if there is one.
  void break_anywhere() { break_anywhere_ = true; }

 protected:
  void draw() override;

 private:
  std::string text_;
  bool break_anywhere_ = false;
};

/// For the labels that do draw symbols and shortcuts: doubles each @ and, for
/// buttons, each &.
std::string literal(const std::string &text, bool button = false);

/// Children below each other, each as wide as the stack. Heights are kept,
/// except for texts and stacks in it, which follow the width.
class Stack : public N_Card {
 public:
  /// A plane has a line around it and room inside.
  explicit Stack(bool plane = false);
  /// Moves the children; returns the height. `side` and `above` are empty room
  /// that belongs to the stack, on both sides and on top and bottom.
  int arrange(int x, int y, int width, int side = 0, int above = 0);
  void gap(int g) { gap_ = g; }

 protected:
  void draw() override;

 private:
  bool plane_;
  int gap_;
};

/// A page: one stack, not wider than is good to read.
class Page : public N_Scroll {
 public:
  /// In the middle of the window, or at its side, near the list.
  enum class Place { Middle, Side };
  explicit Page(int max_width, Place place = Place::Middle);
  Stack *stack() { return stack_; }
  /// Call it after adding, hiding or changing something.
  void arrange();
  void center_vertically(bool on) { center_ = on; }
  void resize(int x, int y, int w, int h) override;

 private:
  Stack *stack_;
  int max_width_;
  Place place_;
  bool center_ = false;
};

}  // namespace nexopass
