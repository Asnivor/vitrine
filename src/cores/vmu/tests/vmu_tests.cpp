// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Visual Memory with its own ROM and games (local). Our own programs for it are in tests/roms/vmu.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kGames = cores::testing::kLocalData / "consoles/svmu";

// What the loading script types: the date, and the game's mode.
void start_game(TestMachine& machine) {
  constexpr int kHeld = 12;
  machine.run(220);
  for (int part = 0; part < 5; ++part) {
    machine.press({"P1 A"}, kHeld, 20);
  }
  machine.run(30);
  machine.press({"P1 Left"}, kHeld, 20);
  machine.press({"P1 A"}, kHeld, 60);
  machine.press({"P1 Mode"}, kHeld, 60);
  machine.press({"P1 A"}, kHeld, 0);
}

} // namespace

TEST_CASE("Visual Memory: the same after going back to a state", "[vmu][determinism]") {
  TestMachine machine("vmu", "");
  cores::testing::check_replay(machine, 400, [](int frame) {
    return frame % 60 < 20 ? std::vector<std::string>{"P1 A"} : std::vector<std::string>{};
  });
}

TEST_CASE("Visual Memory: both ROMs ask for the date", "[vmu]") {
  for (const std::string rom : {"west", "japan"}) {
    DYNAMIC_SECTION(rom) {
      TestMachine machine("vmu", "", {{"rom", rom}});
      machine.run(4);
      const auto before = machine.picture();
      machine.run(200);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Visual Memory: games start", "[vmu]") {
  std::error_code none;
  int games = 0;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(kGames, none)) {
    if (entry.path().extension() != ".vms") {
      continue;
    }
    ++games;
    DYNAMIC_SECTION(entry.path().parent_path().filename().string()) {
      TestMachine machine("vmu", "");
      machine.insert_file("flash", entry.path());
      start_game(machine);
      // The game's sign, by itself, comes on when one runs; some are over in a moment.
      constexpr std::uint16_t kGame = 0x102, kFile = 0x101, kClock = 0x103;
      CHECK(machine.run_until(
          [&machine] {
            return (machine.peek(kGame, "Display RAM") & 0x10) != 0 &&
                   (machine.peek(kFile, "Display RAM") & 0x40) == 0 && (machine.peek(kClock, "Display RAM") & 4) == 0;
          },
          300));
    }
  }
  if (games == 0) {
    SKIP("Local software is missing: " << kGames.string());
  }
}
