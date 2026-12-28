// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Game Pocket Computer with its cartridges and its ROM (local). Its own test ROM is in tests/roms/gamepock.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/gamepock/unpacked";

} // namespace

TEST_CASE("Game Pocket Computer: the cartridges start and take their controls", "[gamepock]") {
  for (const char* name : {"astrobom", "blockmaz", "pokemahj", "pokereve", "sokoban"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("gamepock", "");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".bin"));
      machine.run(400);
      const auto before = machine.picture();
      machine.press({"P1 Start"}, 10, 200);
      machine.press({"P1 B1"}, 10, 200); // which two of them wait for
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Game Pocket Computer: the same after going back to a state", "[gamepock][determinism]") {
  TestMachine machine("gamepock", "");
  machine.insert_file("cartridge", kCartridges / "astrobom.bin");
  cores::testing::check_replay(machine, 900, [](int frame) {
    return frame % 60 < 8 ? std::vector<std::string>{"P1 Start"} : std::vector<std::string>{"P1 Left", "P1 B3"};
  });
}
