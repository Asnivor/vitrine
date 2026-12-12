// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/long_path.h"

#include <catch2/catch_test_macros.hpp>

#include <string>

TEST_CASE("long_path: a long path, absolute or relative, gets the \\\\?\\ prefix on Windows", "[common]") {
  const std::filesystem::path short_rel = "a/b.txt";
  CHECK(vitrine::long_path(short_rel) == short_rel);
  const std::filesystem::path long_rel = std::filesystem::path(std::string(150, 'x')) / std::string(150, 'y') / "z.uef";
#ifdef _WIN32
  const auto p = vitrine::long_path(long_rel).native();
  CHECK(p.starts_with(L"\\\\?\\"));
  CHECK(p.ends_with(L"\\z.uef"));
#else
  CHECK(vitrine::long_path(long_rel) == long_rel);
#endif
}
