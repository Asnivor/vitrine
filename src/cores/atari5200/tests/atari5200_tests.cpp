// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Atari 5200: its cartridge boards, with real cartridges (local) and with AltirraOS, which Vitrine has.

#include "cores/atari5200/cartridge.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::atari5200::Cartridge;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/a5200/unpacked";

// Each 4K has its number all over, and the last two bytes say where to begin.
std::vector<std::uint8_t> numbered(std::size_t size, std::uint16_t start) {
  std::vector<std::uint8_t> rom(size);
  for (std::size_t at = 0; at < size; ++at) {
    rom[at] = static_cast<std::uint8_t>(at / 0x1000);
  }
  rom[size - 2] = static_cast<std::uint8_t>(start & 0xFF);
  rom[size - 1] = static_cast<std::uint8_t>(start >> 8);
  return rom;
}

Cartridge inserted(const std::vector<std::uint8_t>& file) {
  Cartridge::check(file);
  Cartridge cartridge;
  cartridge.insert(file);
  return cartridge;
}

int at(const Cartridge& cartridge, std::uint16_t address) { return cartridge.peek(address, 0xEE); }

} // namespace

TEST_CASE("Atari 5200: what each size of cartridge answers with", "[atari5200]") {
  CHECK_THROWS(Cartridge::check(std::vector<std::uint8_t>(0x3000)));
  CHECK_THROWS(Cartridge::check(std::vector<std::uint8_t>()));

  const Cartridge eight = inserted(numbered(0x2000, 0xA000));
  CHECK(at(eight, 0x4000) == 0xEE);
  CHECK(at(eight, 0x8000) == 0);
  CHECK(at(eight, 0x9000) == 1);
  CHECK(at(eight, 0xB000) == 1);

  const Cartridge two = inserted(numbered(0x4000, 0x6000));
  CHECK(two.board() == Cartridge::Board::TwoChips);
  CHECK(at(two, 0x5000) == 1);
  CHECK(at(two, 0x6000) == 0);
  CHECK(at(two, 0x8000) == 2);
  CHECK(at(two, 0xB000) == 3);

  auto rom = numbered(0x4000, 0x8400);
  rom[0x0400] = 0x78; // where one chip has the first instruction
  CHECK(inserted(rom).board() == Cartridge::Board::OneChip);
  CHECK(at(inserted(rom), 0x4000) == 0xEE);
  rom[0x0400] = 0x02;
  rom[0x2400] = 0x78; // and where the second of two has it
  CHECK(inserted(rom).board() == Cartridge::Board::TwoChips);

  std::vector<std::uint8_t> named = {'C', 'A', 'R', 'T', 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0, 0};
  named.insert(named.end(), rom.begin(), rom.end());
  CHECK(inserted(named).board() == Cartridge::Board::OneChip);

  CHECK(at(inserted(numbered(0x8000, 0x4000)), 0xB000) == 7);
}

TEST_CASE("Atari 5200: the cartridges that switch", "[atari5200]") {
  // Bounty Bob's, with the 8K that stay at the end as CAR files have them, and at the start
  Cartridge bounty = inserted(numbered(0xA000, 0xA14F));
  CHECK(at(bounty, 0x8000) == 8);
  CHECK(at(bounty, 0x4000) == 0);
  CHECK(at(bounty, 0x5000) == 4);
  CHECK(at(bounty, 0x6000) == 0xEE);
  (void)bounty.read(0x4FF8, 0);
  bounty.write(0x5FF9);
  CHECK(at(bounty, 0x4000) == 2);
  CHECK(at(bounty, 0x5000) == 7);
  CHECK(at(inserted(numbered(0xA000, 0x6070)), 0x8000) == 0);
  CHECK(at(inserted(numbered(0xA000, 0x6070)), 0x4000) == 2);

  Cartridge super = inserted(numbered(0x80000, 0x5FBC));
  CHECK(at(super, 0x4000) == 15 * 8);
  (void)super.read(0xBFC4, 0); // the upper two bits
  CHECK(at(super, 0x4000) == 7 * 8);
  (void)super.read(0xBFD8, 0); // the lower two
  CHECK(at(super, 0x4000) == 6 * 8);
  (void)super.read(0xBFE0, 0);
  CHECK(at(super, 0x4000) == 15 * 8);
  super.reset();
  Cartridge small = inserted(numbered(0x10000, 0x5FBC));
  (void)small.read(0xBFD0, 0);
  CHECK(at(small, 0x4000) == 0);
}

TEST_CASE("Atari 5200: real cartridges show a picture and answer", "[atari5200]") {
  for (const char* name : {"riveraid", "kaboom", "decathln", "montezum", "pengo", "bbsb", "bosco"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("atari5200", "a5200");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".bin"));
      const auto blank = machine.picture();
      REQUIRE(machine.run_until([&] { return machine.rows_changed(blank) > 20; }, 400));
      machine.run(300);
      const auto before = machine.picture();
      int changed = 0;
      for (int turn = 0; turn < 20 && changed <= 20; ++turn) {
        machine.press({turn % 2 == 0 ? "P1 Start" : "P1 Fire", "P1 Right"}, 20, 40);
        changed = std::max(changed, machine.rows_changed(before));
      }
      CHECK(changed > 20);
    }
  }
}

TEST_CASE("Atari 5200: the same after going back to a state", "[atari5200][determinism]") {
  TestMachine machine("atari5200", "a5200");
  machine.insert_file("cartridge", kCartridges / "bbsb.bin");
  cores::testing::check_replay(machine, 600, [](int frame) {
    return frame % 60 < 10 ? std::vector<std::string>{"P1 Start"} : std::vector<std::string>{"P1 Right", "P1 Fire"};
  });
}
