// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// IBM's PC AT BIOS on the bench machine. Its power-on test goes through every chip of the board and sizes and tests the
// memory in protected mode, which it leaves by resetting the CPU through the keyboard controller.

#include "devices/cpu/i80286/i80286.h"
#include "devices/cpu/i80386/i80386.h"
#include "devices/cpu/x86/tests/at_bench.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace vitrine::x86_tests {

namespace {

constexpr std::uint64_t kClocksPerSecond = 6'000'000;

template <template <class> class Cpu>
void boot(const char* even, const char* odd) {
  const auto bench = std::make_unique<AtBench<Cpu>>(512, 256, true);
  if (!bench->load(even, odd)) {
    SKIP("the IBM PC AT's ROMs are not in tests/data/local/firmware/ibmpc/ibm5170 (local)");
  }
  bench->insert(boot_disk("READ FROM THE DISK"));
  const bool counted = bench->run_until("00768 KB OK", 60 * kClocksPerSecond);
  const bool started = bench->run_until("READ FROM THE DISK", 60 * kClocksPerSecond);
  INFO(bench->screen());
  std::string codes;
  for (const std::uint8_t code : bench->post_codes) {
    codes += std::to_string(code) + " ";
  }
  INFO("POST codes " << codes);
  CHECK(started);
  CHECK(counted);
  CHECK(bench->screen().find("-") == std::string::npos); // the errors are "101-System Board Error" and so on
  CHECK(bench->resets > 0);
}

} // namespace

TEST_CASE("IBM PC AT: the BIOS passes its power-on test and boots a disk (local)", "[devices][x86][i80286][pc-post]") {
  boot<devices::I80286>("ibm5170/6480090.u27", "ibm5170/6480091.u47");
}

// The first BIOS, as the one above stops at POST code 11h unless a loop takes as long as on an 80286 at 6 MHz.
TEST_CASE("IBM PC AT: the BIOS with an 80386 in the board (local)", "[devices][x86][i80386][pc-post]") {
  SECTION("80386SX") { boot<devices::I80386Sx>("ibm5170/6181028.u27", "ibm5170/6181029.u47"); }
  SECTION("80386DX") { boot<devices::I80386Dx>("ibm5170/6181028.u27", "ibm5170/6181029.u47"); }
}

TEST_CASE("IBM PC AT: the first BIOS (local)", "[.][devices][x86][i80286][pc-post]") {
  boot<devices::I80286>("ibm5170/6181028.u27", "ibm5170/6181029.u47");
}

} // namespace vitrine::x86_tests
