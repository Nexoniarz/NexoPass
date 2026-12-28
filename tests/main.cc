// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "test.h"

#include <cstring>

int failures = 0;
std::vector<Test> &tests() {
  static std::vector<Test> all;
  return all;
}

/// Runs all tests, or those whose name starts with the first argument.
int main(int argc, char **argv) {
  int ran = 0;
  for (const Test &t : tests()) {
    if (argc > 1 && std::strncmp(t.name, argv[1], std::strlen(argv[1])) != 0) continue;
    const int before = failures;
    try {
      t.run();
    } catch (const std::exception &e) {
      failures++;
      std::cerr << t.name << ": " << e.what() << "\n";
    }
    std::cout << (failures == before ? "ok      " : "FAILED  ") << t.name << "\n";
    ran++;
  }
  if (ran == 0) std::cerr << "No such test\n";
  std::cout << ran << " tests, " << failures << " failures\n";
  return failures || !ran ? 1 : 0;
}
