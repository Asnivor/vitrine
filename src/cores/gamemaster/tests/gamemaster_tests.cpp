// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Game Master with its cartridges and its ROM (local). Its own test ROM is in tests/roms/gamemaster.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/gamemaster/unpacked";

} // namespace

TEST_CASE("Game Master: the cartridges start and take their controls", "[gamemaster]") {
  for (const char* name : {"bublboy", "carracing", "kungfu", "tankwar", "tennis"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("gamemaster", "");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".bin"));
      machine.run(400);
      const auto before = machine.picture();
      machine.press({"P1 Start"}, 10, 200);
      machine.press({"P1 A"}, 10, 200);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Game Master: the same after going back to a state", "[gamemaster][determinism]") {
  TestMachine machine("gamemaster", "");
  machine.insert_file("cartridge", kCartridges / "tankwar.bin");
  cores::testing::check_replay(machine, 900, [](int frame) {
    return frame % 60 < 8 ? std::vector<std::string>{"P1 Start"} : std::vector<std::string>{"P1 Left", "P1 A"};
  });
}
