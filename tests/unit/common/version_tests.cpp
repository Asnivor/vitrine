// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/version.h"

#include <catch2/catch_test_macros.hpp>

#include <regex>
#include <string>

using namespace vitrine;

TEST_CASE("The full version starts with the release's number, and names the commit of a build between releases",
          "[version]") {
  const std::string full = version::full();
  INFO(full);
  CHECK(full.starts_with(version::kString));
  CHECK(std::regex_match(full, std::regex(R"(\d+\.\d+\.\d+(-dev(\.\d+\+[0-9a-f]{9,})?)?)")));
}
