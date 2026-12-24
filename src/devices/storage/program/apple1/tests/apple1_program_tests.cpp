// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/apple1/apple1_program.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string_view>
#include <vector>

using namespace vitrine;

namespace {

std::vector<std::uint8_t> bytes(std::string_view text) { return {text.begin(), text.end()}; }

} // namespace

TEST_CASE("Apple 1 snapshots are read", "[apple1][program]") {
  auto image = bytes("LOAD:");
  image.push_back(0x02);
  image.push_back(0x80);
  for (const char character : std::string_view("DATA:")) {
    image.push_back(static_cast<std::uint8_t>(character));
  }
  CHECK_FALSE(devices::is_apple1_snapshot(image)); // no data
  image.insert(image.end(), {0xA9, 0x00, 0x60});
  REQUIRE(devices::is_apple1_snapshot(image));
  const auto program = devices::read_apple1_program(image);
  REQUIRE(program.blocks.size() == 1);
  CHECK(program.blocks[0].load == 0x0280);
  CHECK(program.blocks[0].data == std::vector<std::uint8_t>{0xA9, 0x00, 0x60});
  CHECK_FALSE(program.run.has_value());

  image[5] = 0xFF;
  image[6] = 0xFE;
  CHECK_THROWS(devices::read_apple1_program(image)); // past the end of the memory
}

TEST_CASE("Apple 1 programs are read as the monitor takes them", "[apple1][program]") {
  const auto program = devices::read_apple1_program(bytes("0: A9 0 AA 20 EF FF\r\n: E8 8A\n\n0300: 4C 2 0\n0R\n"));
  REQUIRE(program.blocks.size() == 2);
  CHECK(program.blocks[0].load == 0);
  CHECK(program.blocks[0].data == std::vector<std::uint8_t>{0xA9, 0x00, 0xAA, 0x20, 0xEF, 0xFF, 0xE8, 0x8A});
  CHECK(program.blocks[1].load == 0x0300);
  CHECK(program.blocks[1].data == std::vector<std::uint8_t>{0x4C, 0x02, 0x00});
  CHECK(program.run == 0);

  // Lines that follow each other are one block.
  const auto joined = devices::read_apple1_program(bytes("280: 1 2\n282: 3\n"));
  REQUIRE(joined.blocks.size() == 1);
  CHECK(joined.blocks[0].data == std::vector<std::uint8_t>{1, 2, 3});

  CHECK_THROWS(devices::read_apple1_program(bytes("Dear reader, 300: A9")));
  CHECK_THROWS(devices::read_apple1_program(bytes("")));
  CHECK_THROWS(devices::read_apple1_program(bytes("FFFF: 1 2\n")));
}

TEST_CASE("Apple 1 programs are read from Intel HEX", "[apple1][program]") {
  const auto program =
      devices::read_apple1_program(bytes(":03030000A9C12070\r\n:0303030020EFFFE9\r\n:01100000608F\r\n:00000001FF\r\n"));
  REQUIRE(program.blocks.size() == 2);
  CHECK(program.blocks[0].load == 0x0300);
  CHECK(program.blocks[0].data == std::vector<std::uint8_t>{0xA9, 0xC1, 0x20, 0x20, 0xEF, 0xFF});
  CHECK(program.blocks[1].load == 0x1000);
  CHECK(program.blocks[1].data == std::vector<std::uint8_t>{0x60});
  CHECK_FALSE(program.run.has_value());

  CHECK_THROWS(devices::read_apple1_program(bytes(":03030000A9C12071\n"))); // its checksum is wrong
  CHECK_THROWS(devices::read_apple1_program(bytes(":03030000A9C1\n")));     // cut off
  CHECK_THROWS(devices::read_apple1_program(bytes(":00000001FF\n")));       // nothing in it
  CHECK_THROWS(devices::read_apple1_program(bytes(":02FFFF000102FD\n")));   // past the end of the memory
}
