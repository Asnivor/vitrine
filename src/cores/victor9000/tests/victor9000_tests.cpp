// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Victor 9000: both ROMs start, MS-DOS and CP/M-86 start through the 8048 and the GCR and answer the keyboard, and
// states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "victor9000";
const std::filesystem::path kDos = kSoftware / "tosec/MS-DOS v2.11Hj (1983)(Microsoft).img";
const std::filesystem::path kCpm = kSoftware / "mame-sl/cpm86/hl(v9k)__cpm86_1.1-2.4_12-22-82.ssdd.img";

} // namespace

TEST_CASE("Victor 9000 ROMs start (local)", "[victor9000][local]") {
  for (const char* rom : {"universal", "old"}) {
    DYNAMIC_SECTION(rom) {
      TestMachine machine("victor9000", "victor9000", {{"rom", std::string(rom)}});
      machine.run(900);
      CHECK(machine.lit_pixels() > 100); // an icon, or the ROM's number
    }
  }
}

TEST_CASE("Victor 9000 starts MS-DOS and answers its keyboard (local)", "[victor9000][local]") {
  TestMachine machine("victor9000", "victor9000");
  machine.insert_file("drive_a", kDos);
  machine.run(3000);
  CHECK(machine.session().core().service<emu::DriveActivity>()->drives().front().steps > 5);
  const int before = machine.lit_pixels();
  machine.type("\n\nDIR\n", 6, 6);
  machine.run(900);
  CHECK(machine.lit_pixels() < before / 2); // the bright box at the top has scrolled away
}

TEST_CASE("Victor 9000 starts CP/M-86 (local)", "[victor9000][local]") {
  TestMachine machine("victor9000", "victor9000");
  machine.insert_file("drive_a", kCpm);
  machine.run(3000);
  CHECK(machine.session().core().service<emu::DriveActivity>()->drives().front().steps > 5);
  CHECK(machine.lit_pixels() > 1000);
}

TEST_CASE("Victor 9000 states replay (local)", "[victor9000][local]") {
  TestMachine machine("victor9000", "victor9000");
  machine.insert_file("drive_a", kDos);
  machine.run(600);
  cores::testing::check_replay(machine, 400, [](int frame) {
    return frame % 20 < 6 ? std::vector<std::string>{"Key D"} : std::vector<std::string>{};
  });
}

TEST_CASE("Victor 9000 controls are bound (local)", "[victor9000][local]") {
  TestMachine machine("victor9000", "victor9000");
  cores::testing::check_controls(machine);
}
