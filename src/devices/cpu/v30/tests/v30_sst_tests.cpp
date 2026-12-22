// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The V20 against SingleStepTests' recordings of a real one (native mode; tests/data/local/x86/v20, see docs/x86.md).

#include "devices/cpu/v30/v30.h"
#include "devices/cpu/x86/tests/sst_808x.h"

#include <catch2/catch_test_macros.hpp>

namespace {

using vitrine::devices::I8086Clock;
using vitrine::devices::V20;
using vitrine::devices::V30;

void run_suite(std::uint32_t per_file) {
  const auto folder = vitrine::x86_tests::moo_suite("v20/v1_native_binary");
  if (folder.empty()) {
    SKIP("no SingleStepTests for the V20 (local)");
  }
  const auto totals = vitrine::x86_tests::run_808x_folder<V20, I8086Clock>(folder, per_file);
  CHECK(totals.passed > 0);
  CHECK(totals.failed == 0);
  // No recording of a V30 exists. What it does is the same; its clocks are not.
  const auto v30 = vitrine::x86_tests::run_808x_folder<V30, I8086Clock>(folder, per_file, false, false);
  CHECK(v30.passed == totals.passed);
  CHECK(v30.failed == 0);
}

} // namespace

TEST_CASE("V20: a sample of every opcode of SingleStepTests, clock by clock (local)", "[v30][x86]") {
  run_suite(20);
}

TEST_CASE("V20: all of SingleStepTests, clock by clock (local)", "[.][x86-full][v30-full]") {
  run_suite(0);
}
