// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Game.com with its own ROMs and cartridges (local). Our own programs for it are in tests/roms/gamecom.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/gamecom";

} // namespace

TEST_CASE("Game.com: the same after going back to a state", "[gamecom][determinism]") {
  for (const std::string model : {"gamecom", "pocket"}) {
    TestMachine machine("gamecom", model);
    cores::testing::check_replay(machine, 400, [](int frame) {
      return frame % 40 < 8
                 ? std::vector<std::string>{"P1 Pen"}
                 : (frame % 40 < 20 ? std::vector<std::string>{"P1 Right"} : std::vector<std::string>{"P1 A"});
    });
  }
}

TEST_CASE("Game.com: the console comes on by itself", "[gamecom]") {
  TestMachine machine("gamecom", "gamecom");
  machine.run(5);
  const auto before = machine.picture();
  machine.run(1200);
  CHECK(machine.rows_changed(before) > 8);
}

TEST_CASE("Game.com: it runs with each cartridge", "[gamecom]") {
  std::error_code none;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(kCartridges, none)) {
    if (entry.path().extension() != ".bin") {
      continue;
    }
    DYNAMIC_SECTION(entry.path().parent_path().filename().string()) {
      TestMachine machine("gamecom", "gamecom");
      machine.insert_file("cartridge", entry.path());
      machine.run(600);
      const auto before = machine.picture();
      machine.press({"P1 A"}, 10, 300);
      machine.press({"P1 A"}, 10, 300);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}
