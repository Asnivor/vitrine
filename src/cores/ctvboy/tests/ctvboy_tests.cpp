// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TV Boy with its cartridges (local). Its own test ROM is in tests/roms/ctvboy.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/ctvboy/unpacked";

} // namespace

TEST_CASE("TV Boy: the cartridges start and are played", "[ctvboy]") {
  for (const char* name : {"chitaikuu", "einvader", "frogger", "mrbomb", "robotan", "shigaisen"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("ctvboy", "");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".bin"));
      machine.run(300);
      const auto before = machine.picture();
      machine.press({"P1 Start/B"}, 10, 120);
      machine.press({"P1 A"}, 10, 120);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("TV Boy: the same after going back to a state", "[ctvboy][determinism]") {
  TestMachine machine("ctvboy", "");
  machine.insert_file("cartridge", kCartridges / "frogger.bin");
  cores::testing::check_replay(machine, 900, [](int frame) {
    return frame % 60 < 8 ? std::vector<std::string>{"P1 Start/B"} : std::vector<std::string>{"P1 Up"};
  });
}
