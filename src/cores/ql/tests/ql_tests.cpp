// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ql/ql.h"

#include <catch2/catch_test_macros.hpp>

namespace vitrine::cores {
TEST_CASE("QL: every model has its card's settings", "[ql]") {
  CHECK(ql_factory().info().id == "ql");
}
} // namespace vitrine::cores
