// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "test.h"

#include <cstring>

int failures = 0;
std::vector<Test> &tests() {
  static std::vector<Test> all;
  return all;
}

/// ctest runs only the groups that CMakeLists.txt names: a test outside of them would never run.
int check_groups(int count, char **groups) {
  int missing = 0;
  for (const Test &t : tests()) {
    bool found = false;
    for (int i = 0; i < count; i++) found = found || std::strncmp(t.name, groups[i], std::strlen(groups[i])) == 0;
    if (found) continue;
    std::cerr << t.name << " is in no group of CMakeLists.txt\n";
    missing++;
  }
  return missing ? 1 : 0;
}

/// Runs all tests, or those whose name starts with the first argument.
int main(int argc, char **argv) {
  if (argc > 1 && std::strcmp(argv[1], "--groups") == 0) return check_groups(argc - 2, argv + 2);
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
