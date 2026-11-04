// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

// A temporary path unique to this test process. CTest runs each test case in its own process, several
// at once (ctest -j), so a fixed name in the temp folder shared by two test cases would collide.

#include <filesystem>
#include <random>
#include <string>

namespace vitrine::test {

inline std::filesystem::path temp_path(const std::string& name) {
  static const std::string tag = std::to_string(std::random_device{}());
  const std::filesystem::path p(name);
  return std::filesystem::temp_directory_path() / (p.stem().string() + "-" + tag + p.extension().string());
}

}  // namespace vitrine::test
