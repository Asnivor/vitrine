// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Mega Duck with its cartridges (local). Its own test ROM is in tests/roms/megaduck.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/megaduck/unpacked";

} // namespace

TEST_CASE("Mega Duck: the cartridges start and take their controls", "[megaduck]") {
  for (const char* name : {"arczone", "bombdisp", "brckwall", "puptkngt", "railway", "treasure"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("megaduck", "");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".bin"));
      machine.run(400);
      const auto before = machine.picture();
      machine.press({"P1 Start"}, 10, 200);
      machine.press({"P1 A"}, 10, 200);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Mega Duck: the same after going back to a state", "[megaduck][determinism]") {
  TestMachine machine("megaduck", "");
  machine.insert_file("cartridge", std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/megaduck/megaduck.bin");
  cores::testing::check_replay(machine, 300, [](int frame) {
    return frame % 60 < 8 ? std::vector<std::string>{"P1 Start"} : std::vector<std::string>{"P1 Left", "P1 A"};
  });
}
