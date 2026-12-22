// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 80386 against SingleStepTests' recordings of a real 386EX in real mode, with every size prefix
// (tests/data/local/x86/80386, see docs/x86.md).

#include "devices/cpu/i80386/i80386.h"
#include "devices/cpu/x86/tests/sst_x86core.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <set>
#include <string>

namespace {

using vitrine::devices::X86Model;

// Left out: the bits that a 386 doesn't have, which are ones in the recordings, and the flags that both Intel and the
// suite call undefined. The 80386 leaves
// what its last addition step made of those, which isn't reproduced; shifts, rotations and bit tests are compared in
// full.
std::uint32_t flags_mask(const std::string& file) {
  constexpr std::uint32_t kAll = 0x3FFFF;
  std::string name = file;
  while (name.starts_with("66") || name.starts_with("67")) {
    if (name.size() < 4) {
      break; // opcodes 66h to 69h themselves
    }
    name.erase(0, 2);
  }
  const auto one_of = [&name](std::initializer_list<const char*> names) {
    return std::find(names.begin(), names.end(), name) != names.end();
  };
  if (one_of({"0FAF", "69", "6B", "F6.4", "F6.5", "F7.4", "F7.5"})) {
    return kAll & 0xFFFFFF2B; // products
  }
  if (one_of({"0FBC", "0FBD"})) {
    return kAll & 0xFFFFF76A; // BSF, BSR: only ZF
  }
  if (one_of({"F6.6", "F6.7", "F7.6", "F7.7"})) {
    return kAll & 0xFFFFF72A; // quotients
  }
  return kAll;
}

const std::set<std::string> kExcluded = {
    // IN of ports up to 22h, where the 80386EX has a register of its own (REMAPCFG). Other 80386s don't.
    "29c9c6b39824411334d44d57db62504bb4807fc6",
    "ab010dbcc86182e4ce40933f61f0864ddfd38bab",
    "f9d9686381f6845b06163938406074037c1768a2",
    "c923d58b0eca0d62696e03e56c9fd46ae645bee6",
    "62f9cffa058135d552793d2e2505fc93e353ffad",
    "4fb5d80f331625dd650d55e8a1ab9d1da3b38784",
    // REP MOVS and STOS over the HLT behind themselves. The chip has it in its queue; X86Core reads code when it is
    // executed.
    "83e700d32ec2f8b24b2d6868508f6f035622497a",
    "6b2abc067357767515f08c87818ee8164e3110b7",
    "d8b3564f727b41848d9e0e243363bf05a45cf078",
    "82e4dc7d0031b8d567e3146c754acbad3287c3de",
};

void run_suite(std::uint32_t per_file, bool timing = false) {
  const auto folder = vitrine::x86_tests::moo_suite("80386/v1_ex_real_mode");
  if (folder.empty()) {
    SKIP("no SingleStepTests for the 80386 (local)");
  }
  const auto totals = vitrine::x86_tests::run_x86_folder<X86Model::k80386Sx>(
      folder, folder.parent_path() / "revocation_list.txt", per_file, flags_mask, kExcluded, timing);
  CHECK(totals.passed > 0);
  CHECK(totals.failed == 0);
  if (timing) {
    WARN("clocks " << totals.clocks << ", recorded " << totals.recorded << "; within two clocks: " << totals.within_two
                   << " of " << totals.passed << "; withdrawn " << totals.withdrawn);
  }
}

} // namespace

TEST_CASE("80386: a sample of every opcode of SingleStepTests (local)", "[i80386][x86]") { run_suite(20); }

TEST_CASE("80386: all of SingleStepTests (local)", "[.][x86-full][i80386-full]") { run_suite(0); }

TEST_CASE("80386: how far the clocks are from SingleStepTests' (local)", "[.][x86-timing]") { run_suite(100, true); }
