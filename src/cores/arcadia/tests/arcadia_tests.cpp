// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/arcadia/cartridge.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kGames = cores::testing::kLocalData / "consoles/arcadia/unpacked";

// Each byte is the number of the kilobyte it is in.
std::vector<std::uint8_t> numbered(std::size_t kilobytes) {
  std::vector<std::uint8_t> image(kilobytes * 0x400);
  for (std::size_t index = 0; index < image.size(); ++index) {
    image[index] = static_cast<std::uint8_t>(index / 0x400);
  }
  return image;
}

} // namespace

TEST_CASE("Arcadia 2001: cartridges of every size", "[arcadia]") {
  cores::arcadia::Cartridge cartridge;
  CHECK(cartridge.read(0) == 0xFF);
  cartridge.insert(numbered(2));
  CHECK(cartridge.read(0x0400) == 1);
  CHECK(cartridge.read(0x0C00) == 1);
  cartridge.insert(numbered(4));
  CHECK(cartridge.read(0x2C00) == 3);
  cartridge.insert(numbered(6));
  CHECK(cartridge.read(0x0C00) == 3);
  CHECK(cartridge.read(0x2000) == 4);
  CHECK(cartridge.read(0x4400) == 5);
  cartridge.insert(numbered(8));
  CHECK(cartridge.read(0x2000) == 4);
  cartridge.insert(numbered(12));
  CHECK(cartridge.read(0x2000) == 4);
  CHECK(cartridge.read(0x4000) == 8);
  CHECK(cartridge.read(0x6000) == 0xFF);
  CHECK_THROWS(cores::arcadia::Cartridge::check(numbered(17)));
  CHECK_THROWS(cores::arcadia::Cartridge::check({}));
}

TEST_CASE("Arcadia 2001: the keypads, and where each board has its video chip", "[arcadia]") {
  TestMachine machine("arcadia", "arcadia");
  machine.run(2);
  CHECK(machine.peek(0x1900) == 0xF0);
  machine.press({"P1 4"}, 2, 0);
  CHECK(machine.peek(0x1900) == 0xF4);
  CHECK(machine.peek(0x3900) == 0xF4);
  CHECK(machine.peek(0x1100) == 0xF4);
  machine.press({"Start", "Option"}, 2, 0);
  CHECK(machine.peek(0x1908) == 0xF5);
  CHECK(machine.peek(0x190F) == 0xF0);

  TestMachine other("arcadia", "palladium");
  other.press({"P2 16"}, 2, 0);
  CHECK(other.peek(0x1907) == 0xF8);
  CHECK(other.peek(0x1B07) == 0xF8);
  CHECK(other.peek(0x3907) == 0xFF);
  CHECK(other.peek(0x1107) == 0xFF);
}

TEST_CASE("Arcadia 2001: games show something and take their keys (local)", "[arcadia]") {
  for (const char* game : {"alieninv/alieninv.bin", "cattrax/cattrax.bin", "escape/escape.bin", "golf/golf.bin",
                           "jungler/jungler.bin", "spcevult/spcevult.bin", "capture/capture.bin"}) {
    DYNAMIC_SECTION(game) {
      TestMachine machine("arcadia", "arcadia");
      machine.insert_file("cartridge", kGames / game);
      machine.run(120);
      machine.press({"Start"}, 10, 60);
      CHECK(machine.lit_pixels() > 200);
    }
  }
}

TEST_CASE("Arcadia 2001: a game replays after going back to a state (local)", "[arcadia][determinism]") {
  TestMachine machine("arcadia", "arcadia");
  machine.insert_file("cartridge", kGames / "alieninv/alieninv.bin");
  machine.run(60);
  machine.press({"Start"}, 10, 30);
  cores::testing::check_replay(machine, 300, [](int frame) -> std::vector<std::string> {
    return frame % 40 < 20 ? std::vector<std::string>{"P1 Left"} : std::vector<std::string>{"P1 Right", "P1 2"};
  });
}
