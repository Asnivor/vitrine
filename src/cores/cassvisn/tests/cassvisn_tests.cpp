// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Cassette Vision with its cartridges (local). Its own test cartridge is in tests/roms/cassvisn.

#include "cores/cassvisn/games.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/cassvisn/unpacked";
const std::filesystem::path kOurs = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/cassvisn/cassvisn.bin";

} // namespace

TEST_CASE("Cassette Vision: an unknown cartridge gets the usual wires", "[cassvisn]") {
  const auto& game = cores::cassvisn::find_game({});
  CHECK(game.patterns.empty());
  CHECK(game.strobes[0] == 1);
  CHECK(game.inputs == cores::cassvisn::kStraight);
}

TEST_CASE("Cassette Vision: only a whole cartridge fits", "[cassvisn]") {
  TestMachine machine("cassvisn", "");
  CHECK_THROWS(machine.insert("cartridge", std::vector<std::uint8_t>(3840), "program.bin"));
}

TEST_CASE("Cassette Vision: the same after going back to a state", "[cassvisn][determinism]") {
  TestMachine machine("cassvisn", "");
  machine.insert_file("cartridge", kOurs);
  cores::testing::check_replay(machine, 120, [](int frame) -> std::vector<std::string> {
    return frame % 20 < 8 ? std::vector<std::string>{"Start", "P1 Dial Down"} : std::vector<std::string>{"P1 Left"};
  });
}

TEST_CASE("Cassette Vision: the cartridges start and take their keys", "[cassvisn]") {
  for (const char* name : {"astrocmd", "baseball", "bigspt12", "btlvader", "elvpanic", "galaxian", "monstrbk",
                           "monstrmn", "nbasebal", "pakpak", "yosaku"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("cassvisn", "");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".bin"));
      machine.run(120);
      CHECK(machine.lit_pixels() > 1000);
      const auto before = machine.picture();
      machine.press({"Select"}, 6, 30);
      // A game that has begun may look as it did before for a while: the baseball field with its players.
      machine.press({"Start"}, 6);
      CHECK(machine.run_until([&] { return machine.rows_changed(before) > 8; }, 300));
    }
  }
}
