// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 8088 and 8086 against the SingleStepTests suites (github.com/SingleStepTests/8088 and /8086, MIT), recorded from
// real chips. Local test data: tests/data/local/x86/8088 and x86/8086. The default run takes a few tests of every
// opcode; "[x86-full]" runs all of them.

#include "devices/cpu/i8086/i8086.h"
#include "devices/cpu/x86/tests/sst_808x.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>

namespace vitrine {

namespace {

using devices::I8086;
using devices::I8086Clock;
using devices::I8088;
using x86_tests::moo_suite;

constexpr std::uint32_t kSample = 12;

void run_8088(std::uint32_t per_file) {
  const auto folder = moo_suite("8088/v2_binary");
  if (folder.empty()) {
    SKIP("SingleStepTests/8088 is not in tests/data/local/x86/8088 (local)");
  }
  const auto totals = x86_tests::run_808x_folder<I8088, I8086Clock>(folder, per_file);
  CHECK(totals.failed == 0);
  CHECK(totals.passed != 0);
}

void run_8086(std::uint32_t per_file) {
  const auto suite = moo_suite("8086/v2/full");
  if (suite.empty()) {
    SKIP("SingleStepTests/8086 is not in tests/data/local/x86/8086 (local)");
  }
  // The folders are the ordinary tests, then interrupts at every clock, at every instruction, and so on.
  for (const char* folder : {"core", "supplemental", "tin_cycle", "tin_halt_tf", "tin_instruction", "tin_rep_prefix",
                             "wait", "undefined/core", "undefined/tin_cycle", "undefined/tin_instruction"}) {
    DYNAMIC_SECTION(folder) {
      // With one interrupt an instruction, NMI was already up when the recording started.
      const bool nmi_at_entry = std::string(folder).find("tin_instruction") != std::string::npos;
      const auto totals = x86_tests::run_808x_folder<I8086, I8086Clock>(suite / folder, per_file, nmi_at_entry);
      CHECK(totals.failed == 0);
      CHECK(totals.passed != 0);
    }
  }
}

} // namespace

TEST_CASE("8088: SingleStepTests, a sample of every opcode (local)", "[devices][x86][i8086]") {
  run_8088(kSample);
}

TEST_CASE("8086: SingleStepTests, a sample of every opcode (local)", "[devices][x86][i8086]") {
  run_8086(kSample);
}

TEST_CASE("8088: SingleStepTests, all of them (local)", "[.slow][x86-full][i8086]") {
  run_8088(0);
}

TEST_CASE("8086: SingleStepTests, all of them (local)", "[.slow][x86-full][i8086]") {
  run_8086(0);
}

} // namespace vitrine
