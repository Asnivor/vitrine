// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 80286 against SingleStepTests' recordings of a real one in real mode (tests/data/local/x86/80286, see
// docs/x86.md).

#include "devices/cpu/i80286/i80286.h"
#include "devices/cpu/x86/tests/sst_x86core.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>

namespace {

using vitrine::devices::X86Model;

// Every flag is compared, the ones that Intel calls undefined and the suite masks too: how the chip makes them is
// known.
std::uint32_t flags_mask(const std::string&) { return 0xFFFF; }

void run_suite(std::uint32_t per_file, bool timing = false) {
  const auto folder = vitrine::x86_tests::moo_suite("80286/v1_real_mode");
  if (folder.empty()) {
    SKIP("no SingleStepTests for the 80286 (local)");
  }
  const auto totals = vitrine::x86_tests::run_x86_folder<X86Model::k80286>(
      folder, folder.parent_path() / "revocation_list.txt", per_file, flags_mask, {}, timing);
  CHECK(totals.passed > 0);
  CHECK(totals.failed == 0);
  if (timing) {
    WARN("clocks " << totals.clocks << ", recorded " << totals.recorded << "; within two clocks: " << totals.within_two
                   << " of " << totals.passed << "; withdrawn " << totals.withdrawn);
  }
}

} // namespace

TEST_CASE("80286: a sample of every opcode of SingleStepTests (local)", "[i80286][x86]") { run_suite(40); }

TEST_CASE("80286: all of SingleStepTests (local)", "[.][x86-full][i80286-full]") { run_suite(0); }

TEST_CASE("80286: how far the clocks are from SingleStepTests' (local)", "[.][x86-timing]") { run_suite(200, true); }
