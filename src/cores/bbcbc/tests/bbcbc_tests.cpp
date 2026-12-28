// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The BBC Bridge Companion with its cartridges and its ROM (local). Its own test ROM is in tests/roms/bbcbc.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/bbcbc_joined";

} // namespace

TEST_CASE("Bridge Companion: the cartridges start and take their buttons", "[bbcbc]") {
  for (const char* name : {"advbidng", "advdefnc", "bbuilder", "bbuildera", "convent1", "cplay1", "cplay2", "cplay2a",
                           "cplay3", "duplict1", "mplay1"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("bbcbc", "");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".bin"));
      machine.run(300);
      CHECK(machine.lit_pixels() > 1000);
      const auto before = machine.picture();
      machine.press({"Start"}, 10, 120);
      machine.press({"Play Yes"}, 10, 120);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Bridge Companion: the same after going back to a state", "[bbcbc][determinism]") {
  TestMachine machine("bbcbc", "");
  machine.insert_file("cartridge", kCartridges / "cplay1.bin");
  cores::testing::check_replay(machine, 900, [](int frame) {
    return frame % 60 < 8 ? std::vector<std::string>{"Start"} : std::vector<std::string>{"Play Yes"};
  });
}
