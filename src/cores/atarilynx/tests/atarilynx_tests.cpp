// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Atari Lynx with cards (local). Its own test program is in tests/roms/atarilynx.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCards = cores::testing::kLocalData / "consoles/lynx/unpacked";

} // namespace

TEST_CASE("Atari Lynx: cards start, with the console's ROM and without", "[atarilynx]") {
  for (const std::string model : {"lynx", "lynx2"}) {
    for (const bool boot_rom : {true, false}) {
      for (const char* card : {"chipchal", "calgames", "klax", "nflfoot", "bluelght", "stunrun"}) {
        DYNAMIC_SECTION(model << (boot_rom ? " with its ROM, " : ", ") << card) {
          TestMachine machine("atarilynx", model, {{"boot_rom", boot_rom}});
          machine.insert_file("cartridge", kCards / (std::string(card) + ".bin"));
          machine.run(900);
          const auto before = machine.picture();
          const int lit = machine.lit_pixels();
          machine.press({"P1 A"}, 8, 200);
          machine.press({"P1 A"}, 8, 200);
          CHECK((lit > 500 || machine.lit_pixels() > 500));
          CHECK(machine.rows_changed(before) > 8);
        }
      }
    }
  }
}

TEST_CASE("Atari Lynx: a game that is played on its side has an upright picture", "[atarilynx]") {
  const auto width = [](const char* card, const char* held) {
    TestMachine machine("atarilynx", "lynx2", {{"rotation", std::string(held)}});
    machine.insert_file("cartridge", kCards / (std::string(card) + ".bin"));
    machine.run(2);
    return machine.session().core().video().width;
  };
  const int turned = width("klax", "auto"); // apart from the checks, as each may skip
  const int as_held = width("klax", "none");
  const int level = width("chipchal", "auto");
  const int turned_by_hand = width("chipchal", "left");
  CHECK(turned == 102);
  CHECK(as_held == 160);
  CHECK(level == 160);
  CHECK(turned_by_hand == 102);
}

TEST_CASE("Atari Lynx: the same after going back to a state", "[atarilynx][determinism]") {
  TestMachine machine("atarilynx", "lynx2");
  machine.insert_file("cartridge", kCards / "chipchal.bin");
  cores::testing::check_replay(machine, 1200, [](int frame) {
    return frame % 60 < 8 ? std::vector<std::string>{"P1 A"} : std::vector<std::string>{"P1 Left", "P1 B"};
  });
}
