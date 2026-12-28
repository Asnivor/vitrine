// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The My Vision with its cartridges (local). Its own test ROM is in tests/roms/myvision.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/myvision/unpacked";

} // namespace

TEST_CASE("My Vision: the cartridges start and take their keys", "[myvision]") {
  for (const char* name : {"gomoku", "hanafuda", "mahjong", "tsumesho"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("myvision", "");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".bin"));
      machine.run(300);
      CHECK(machine.lit_pixels() > 1000);
      const auto before = machine.picture();
      machine.press({"Key 14"}, 10, 120);
      machine.press({"Key 1"}, 10, 120);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("My Vision: the same after going back to a state", "[myvision][determinism]") {
  TestMachine machine("myvision", "");
  machine.insert_file("cartridge", kCartridges / "mahjong.bin");
  cores::testing::check_replay(machine, 900, [](int frame) {
    return frame % 60 < 8 ? std::vector<std::string>{"Key 14"} : std::vector<std::string>{"P1 Left"};
  });
}
