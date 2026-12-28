// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Video Art with its ROM and its cartridges (local). Its own test ROM is in tests/roms/videoart.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/videoart/unpacked";

} // namespace

TEST_CASE("Video Art: draws without a cartridge", "[videoart]") {
  TestMachine machine("videoart", "");
  machine.run(300);
  machine.press({"Clear"}, 20, 200);
  machine.press({"Colour Lime"}, 10, 30); // it begins with the paper's own
  const auto before = machine.picture();
  machine.press({"P1 Draw", "P1 Right"}, 40, 20);
  machine.press({"P1 Draw", "P1 Down"}, 40, 20);
  CHECK(machine.rows_changed(before) > 8);
}

TEST_CASE("Video Art: each cartridge shows its pictures", "[videoart]") {
  for (const char* name :
       {"activity", "disneycb", "disneysb", "dreamday", "favdoll", "looney", "marvel", "onmove", "tripzoo"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("videoart", "");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".bin"));
      machine.run(200);
      machine.press({"Clear"}, 20, 400); // from the title to the first picture
      const auto before = machine.picture();
      machine.press({"Page"}, 20, 400);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Video Art: the same after going back to a state", "[videoart][determinism]") {
  TestMachine machine("videoart", "");
  machine.insert_file("cartridge", kCartridges / "tripzoo.bin");
  cores::testing::check_replay(machine, 900, [](int frame) {
    return frame % 300 < 20 ? std::vector<std::string>{frame < 300 ? "Clear" : "Page"}
                            : std::vector<std::string>{"P1 Left", "P1 Draw"};
  });
}
