// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/odyssey2/cartridge.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::odyssey2::Cartridge;
using cores::testing::TestMachine;

const std::filesystem::path kGames = cores::testing::kLocalData / "odyssey2/unpacked";

// Each 1K of it full of its own number.
std::vector<std::uint8_t> numbered(std::size_t kilobytes) {
  std::vector<std::uint8_t> image;
  for (std::size_t index = 0; index < kilobytes; ++index) {
    image.insert(image.end(), 1024, static_cast<std::uint8_t>(index));
  }
  return image;
}

Cartridge make(const std::vector<std::uint8_t>& image) {
  Cartridge cartridge;
  cartridge.set_bios(std::vector<std::uint8_t>(Cartridge::kBios, 0xBB));
  cartridge.insert(image);
  return cartridge;
}

} // namespace

TEST_CASE("Odyssey 2: cartridges of 2K, 4K and 8K behind port 1's lines", "[odyssey2]") {
  const Cartridge small = make(numbered(2));
  CHECK(small.program()[0x000] == 0xBB);
  CHECK(small.program()[0x400] == 0);
  CHECK(small.program()[0x800] == 1);
  CHECK(small.program()[0xC00] == 1);

  Cartridge large = make(numbered(8));
  for (std::uint8_t bank = 0; bank < 4; ++bank) {
    large.port1(static_cast<std::uint8_t>(0xFC | bank));
    CHECK(large.program()[0x400] == 2 * bank);
    CHECK(large.program()[0x800] == 2 * bank + 1);
    CHECK(large.program()[0xC00] == 2 * bank + 1);
  }
  CHECK_THROWS(Cartridge::check(std::vector<std::uint8_t>(100)));
  CHECK_THROWS(Cartridge::check(std::vector<std::uint8_t>(0x8000)));
}

TEST_CASE("Odyssey 2: a cartridge of 16K with a latch", "[odyssey2]") {
  auto image = numbered(16);
  image[1] = 0xEE; // four empty kilobytes would make it one with banks of 3K
  Cartridge cartridge = make(image);
  cartridge.port1(0xFF);
  CHECK(cartridge.program()[0x400] == 14); // the last bank
  cartridge.port1(0xEE);
  cartridge.write(0x80, 3);
  CHECK(cartridge.program()[0x400] == 6);
  cartridge.write(0x00, 5); // too low
  CHECK(cartridge.program()[0x400] == 6);
  cartridge.port1(0xFE);
  cartridge.write(0x80, 5); // not selected
  CHECK(cartridge.program()[0x400] == 6);
}

TEST_CASE("Odyssey 2: a cartridge of 4K whose first is data", "[odyssey2]") {
  auto image = numbered(4);
  for (std::size_t jump = 0; jump < 6; ++jump) {
    image[0x400 + 2 * jump] = 0x04;
  }
  Cartridge cartridge = make(image);
  CHECK(cartridge.program()[0x400] == 0x04);
  CHECK(cartridge.program()[0xC00] == 3);
  cartridge.port1(0xFD);
  CHECK_FALSE(cartridge.read(0x10));
  cartridge.port1(0xFF);
  cartridge.port2(0x02);
  REQUIRE(cartridge.read(0x10));
  CHECK(*cartridge.read(0x10) == 0);
  cartridge.port2(0x0B);
  CHECK(*cartridge.read(0x10) == 2);
}

TEST_CASE("Odyssey 2: the games show something and take their keys (local)", "[odyssey2]") {
  struct Game {
    const char* model;
    const char* file;
  };
  for (const Game game : {Game{"odyssey2", "kcmunch.bin"}, Game{"odyssey2", "turtlesu.bin"}, Game{"g7000", "4in1.bin"},
                          Game{"g7000", "backgamm.bin"}, Game{"c52", "satellit.bin"}, Game{"g7400", "helicopt.bin"},
                          Game{"g7400", "norseman.bin"}, Game{"g7400", "airbattl.bin"}, Game{"jo7400", "exojet.bin"},
                          Game{"odyssey3", "flashp.bin"}, Game{"odyssey2", "ktaa.bin"}}) {
    DYNAMIC_SECTION(game.model << ", " << game.file) {
      TestMachine machine("odyssey2", game.model);
      if (!std::filesystem::exists(kGames / game.file)) {
        SKIP("Local software is missing: " << game.file);
      }
      machine.insert_file("cartridge", kGames / game.file);
      machine.run(120);
      const auto title = machine.picture();
      machine.press({"Key 1"}, 10, 120);
      CHECK(machine.rows_changed(title) > 10);
    }
  }
}

TEST_CASE("Odyssey 2: The Voice speaks (local)", "[odyssey2]") {
  TestMachine machine("odyssey2", "odyssey2", {{"module", std::string("voice")}});
  if (!std::filesystem::exists(kGames / "sidspell.bin")) {
    SKIP("Local software is missing: sidspell.bin");
  }
  machine.insert_file("cartridge", kGames / "sidspell.bin");
  machine.run(120);
  const auto title = machine.picture();
  machine.press({"Key 1"}, 10, 120);
  CHECK(machine.rows_changed(title) > 10);
}

TEST_CASE("Odyssey 2: a game replays after going back to a state (local)", "[odyssey2][determinism]") {
  for (const char* model : {"odyssey2", "g7400"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("odyssey2", model);
      if (!std::filesystem::exists(kGames / "helicopt.bin")) {
        SKIP("Local software is missing: helicopt.bin");
      }
      machine.insert_file("cartridge", kGames / "helicopt.bin");
      machine.run(60);
      machine.press({"Key 1"}, 10, 30);
      cores::testing::check_replay(machine, 300, [](int frame) -> std::vector<std::string> {
        return frame % 40 < 20 ? std::vector<std::string>{"P1 Left"} : std::vector<std::string>{"P1 Up", "P1 Fire"};
      });
    }
  }
}
