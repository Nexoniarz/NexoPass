// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Tests without a framework: TEST(name) { CHECK(...); }
#pragma once

#include "core/files.h"

#include <iostream>
#include <string>
#include <vector>

struct Test {
  const char *name;
  void (*run)();
};
std::vector<Test> &tests();
extern int failures;

#define TEST(name)                                                  \
  static void name();                                               \
  static const bool name##_known = (tests().push_back({#name, name}), true); \
  static void name()

#define CHECK(x)                                                                        \
  do {                                                                                  \
    if (!(x)) { failures++; std::cerr << __FILE__ << ":" << __LINE__ << ": " #x "\n"; } \
  } while (0)

#define CHECK_EQ(a, b)                                                                                    \
  do {                                                                                                    \
    const auto a_ = (a);                                                                                  \
    const auto b_ = (b);                                                                                  \
    if (!(a_ == b_)) { failures++; std::cerr << __FILE__ << ":" << __LINE__ << ": " #a " is " << a_ << ", not " << b_ << "\n"; } \
  } while (0)

#define CHECK_THROWS(type, x)                                                                        \
  do {                                                                                               \
    bool thrown_ = false;                                                                            \
    try { (void)(x); } catch (const type &) { thrown_ = true; }                                      \
    if (!thrown_) { failures++; std::cerr << __FILE__ << ":" << __LINE__ << ": no " #type " from " #x "\n"; } \
  } while (0)

/// A folder that is gone at the end of the test.
struct TempDir {
  nexopass::fs::path path = nexopass::fs::temp_directory_path() / ("nexopass-test-" + nexopass::hex(nexopass::random_bytes(8)));
  TempDir() { nexopass::fs::create_directories(path); }
  ~TempDir() { std::error_code e; nexopass::fs::remove_all(path, e); }
};
