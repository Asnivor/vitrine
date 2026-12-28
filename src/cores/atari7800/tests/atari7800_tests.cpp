// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The cartridges' boards, and the console with real cartridges and its own ROMs (local). The console's own test ROM is
// in tests/roms/atari7800.

#include "cores/atari7800/cartridge.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::atari7800::Board;
using cores::atari7800::Cartridge;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/a7800/unpacked";

// Each 16K full of its own number.
std::vector<std::uint8_t> numbered(std::size_t banks) {
  std::vector<std::uint8_t> image(banks * 0x4000);
  for (std::size_t place = 0; place < image.size(); ++place) {
    image[place] = static_cast<std::uint8_t>(place / 0x4000);
  }
  return image;
}

Board with(Board::Banks banks) {
  Board board;
  board.banks = banks;
  return board;
}

std::vector<std::uint8_t> with_header(std::uint8_t high, std::uint8_t low, std::uint8_t controller) {
  constexpr std::string_view kMark = "ATARI7800";
  std::vector<std::uint8_t> image(128 + 0x8000);
  std::ranges::copy(kMark, image.begin() + 1);
  image[53] = high;
  image[54] = low;
  image[55] = controller;
  return image;
}

} // namespace

TEST_CASE("Atari 7800: the boards", "[atari7800]") {
  Cartridge cartridge;
  SECTION("none: at the top") {
    const auto image = numbered(2);
    cartridge.insert(image, Board{});
    CHECK(cartridge.read(0x7FFF) == 0xFF);
    CHECK(cartridge.read(0x8000) == 0);
    CHECK(cartridge.read(0xC000) == 1);
  }
  SECTION("Atari's") {
    const auto image = numbered(8);
    cartridge.insert(image, with(Board::Banks::SuperGame));
    cartridge.write(0x8000, 3);
    CHECK(cartridge.read(0x4000) == 6);
    CHECK(cartridge.read(0x8000) == 3);
    CHECK(cartridge.read(0xBFFF) == 3);
    CHECK(cartridge.read(0xC000) == 7);
  }
  SECTION("with a ninth bank") {
    const auto image = numbered(9);
    cartridge.insert(image, with(Board::Banks::NineBanks));
    cartridge.write(0x8000, 3);
    CHECK(cartridge.read(0x4000) == 0);
    CHECK(cartridge.read(0x8000) == 4);
    CHECK(cartridge.read(0xC000) == 8);
  }
  SECTION("Activision's") {
    const auto image = numbered(8);
    cartridge.insert(image, with(Board::Banks::Activision));
    cartridge.write(0xFF82, 0);
    CHECK(cartridge.read(0x4000) == 6);
    CHECK(cartridge.read(0x8000) == 7);
    CHECK(cartridge.read(0xA000) == 2);
    CHECK(cartridge.read(0xDFFF) == 2);
    CHECK(cartridge.read(0xE000) == 7);
  }
  SECTION("Absolute's") {
    const auto image = numbered(4);
    cartridge.insert(image, with(Board::Banks::Absolute));
    CHECK(cartridge.read(0x4000) == 0);
    cartridge.write(0x8000, 2);
    CHECK(cartridge.read(0x4000) == 1);
    CHECK(cartridge.read(0x8000) == 2);
    CHECK(cartridge.read(0xC000) == 3);
  }
  SECTION("with RAM, and with the RAM that lacks a line") {
    const auto image = numbered(8);
    Board board = with(Board::Banks::SuperGame);
    board.ram = true;
    cartridge.insert(image, board);
    cartridge.write(0x4123, 0x55);
    CHECK(cartridge.read(0x4123) == 0x55);
    CHECK(cartridge.read(0x4023) == 0);
    board = Board{};
    board.ram = board.mirrored_ram = true;
    const auto small = numbered(2);
    cartridge.insert(small, board);
    cartridge.write(0x4123, 0x55);
    CHECK(cartridge.read(0x4023) == 0x55);
  }
}

TEST_CASE("Atari 7800: what an image is", "[atari7800]") {
  using cores::atari7800::find_game;
  CHECK_FALSE(find_game(std::vector<std::uint8_t>(0x1000)).has_value()); // a 2600's
  auto image = numbered(3);
  image[image.size() - 8] = 0xFF;
  image[image.size() - 7] = 0x47;
  REQUIRE(find_game(image).has_value());
  CHECK(find_game(image)->board.banks == Board::Banks::None);
  const auto big = find_game(with_header(0, 0x06, 1));
  REQUIRE(big.has_value());
  CHECK(big->board.banks == Board::Banks::SuperGame);
  CHECK(big->board.ram);
  CHECK_FALSE(big->light_gun);
  const auto gun = find_game(with_header(0x01, 0x40, 2));
  REQUIRE(gun.has_value());
  CHECK(gun->board.banks == Board::Banks::Activision);
  CHECK(gun->board.pokey_at_450);
  CHECK(gun->light_gun);
}

TEST_CASE("Atari 7800: a cartridge of each board starts and takes the joystick", "[atari7800]") {
  for (const char* name : {"asteroid", "ballblaz", "commando", "ddragon", "f18", "impmiss", "xevious", "alienbrg",
                           "fractal", "dkongxm", "foodf"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("atari7800", "ntsc", {{"bios", "false"}});
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".bin"));
      machine.run(300);
      const auto before = machine.picture();
      machine.press({"P1 Button"}, 10, 200);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Atari 7800: the same after going back to a state", "[atari7800][determinism]") {
  TestMachine machine("atari7800", "ntsc", {{"bios", "false"}});
  machine.insert_file("cartridge", kCartridges / "ballblaz.bin");
  cores::testing::check_replay(machine, 900, [](int frame) {
    return frame % 60 < 8 ? std::vector<std::string>{"P1 Button"} : std::vector<std::string>{"P1 Left", "P1 Button 2"};
  });
}
