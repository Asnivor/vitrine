// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// vitrine-cli: the headless runner. Phase 0 stub - only reports its version.

#include "common/version.h"

#include <cstdio>
#include <string_view>

int main(int argc, char** argv) {
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--version" || arg == "-v") {
      std::printf("vitrine-cli %s\n", vitrine::version::kString);
      return 0;
    }
  }
  std::fprintf(stderr, "usage: vitrine-cli --version\n");
  return 2;
}
