// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 32X with Sega's boot ROMs and games (local). Its own test ROM is in tests/roms/megadrive.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

struct Game {
  const char* file;
  const char* model;
};
const auto kFolder = cores::testing::kLocalData / "consoles/32x/unpacked";
constexpr std::array<Game, 5> kGames = {{{"doom/doom (japan, usa).bin", "genesis_32x"},
                                         {"vf/virtua fighter (japan, usa).bin", "genesis_32x"},
                                         {"chaotix/chaotix ~ knuckles' chaotix (japan, usa).bin", "genesis_32x"},
                                         {"kolibri/mpr-18439-u.ic1", "genesis_32x"},
                                         {"vrdx/virtua racing deluxe (usa).bin", "genesis_32x"}}};

} // namespace

TEST_CASE("32X: games start (local)", "[mega32x]") {
  for (const Game& game : kGames) {
    DYNAMIC_SECTION(game.file) {
      if (!std::filesystem::exists(kFolder / game.file))
        SKIP("tests/data/local/consoles/32x isn't there");
      TestMachine machine("megadrive", game.model);
      machine.insert_file("cartridge", kFolder / game.file);
      machine.run(900);
      machine.press({"P1 Start"}, 10, 300);
      CHECK(machine.run_until([&] { return machine.lit_pixels() > 5000; }, 1200));
      // The SH-2s' own colours have been set.
      int colours = 0;
      for (std::uint16_t address = 0; address < 0x200; ++address)
        colours += machine.peek(address, "32X Palette") != 0 ? 1 : 0;
      int dots = 0;
      for (std::uint32_t address = 0x400; address < 0x4400; ++address)
        dots += machine.peek(static_cast<std::uint16_t>(address), "32X Frame buffers") != 0 ? 1 : 0;
      CHECK(std::max(colours, dots) > 50);
    }
  }
}

TEST_CASE("32X: discs made for the Mega-CD and the 32X together start (local)", "[mega32x][megacd]") {
  const auto folder = cores::testing::kLocalData / "consoles/megacd32x";
  // Corpse Killer asks the DMA how far it is during a burst; Surgical Strike has a jump in another jump's slot.
  for (const char* disc : {"Corpse Killer (USA) (Sega CD 32X).chd", "Surgical Strike (Brazil) (Sega CD 32X).chd"}) {
    DYNAMIC_SECTION(disc) {
      if (!std::filesystem::exists(folder / disc))
        SKIP("tests/data/local/consoles/megacd32x isn't there");
      TestMachine machine("megadrive", "genesis_cd_32x");
      machine.insert_file("cdrom", folder / disc);
      machine.run(600);
      machine.press({"P1 Start"}, 10, 1400);
      // Each picture of the film is another, down to its last lines.
      int most = 0;
      for (int count = 0; count < 100 && most <= 120; ++count) {
        const auto before = machine.picture();
        machine.run(15);
        most = std::max(most, machine.rows_changed(before));
      }
      CHECK(most > 120);
    }
  }
}

TEST_CASE("32X: an ordinary cartridge runs through it (local)", "[mega32x]") {
  // Without the 32X switched on, the console sees the cartridge as ever.
  TestMachine machine("megadrive", "genesis_32x");
  const auto rom = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/megadrive/megadrive.bin";
  machine.insert_file("cartridge", rom);
  machine.run(300);
  CHECK(machine.lit_pixels() > 1000);
}

TEST_CASE("32X: the same after going back to a state (local)", "[mega32x][determinism]") {
  if (!std::filesystem::exists(kFolder / kGames[0].file))
    SKIP("tests/data/local/consoles/32x isn't there");
  TestMachine machine("megadrive", kGames[0].model);
  machine.insert_file("cartridge", kFolder / kGames[0].file);
  cores::testing::check_replay(machine, 900, [](int frame) {
    return frame % 200 < 6 ? std::vector<std::string>{"P1 Start"} : std::vector<std::string>{"P1 Up"};
  });
}
