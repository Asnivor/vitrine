// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/memory_image/memory_image.h"

#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <string_view>

namespace {

using namespace vitrine::devices;
using Bytes = std::vector<std::uint8_t>;

Bytes text(std::string_view value) { return {value.begin(), value.end()}; }

} // namespace

TEST_CASE("Memory image: Intel HEX", "[memory_image]") {
  const auto file = text(":0302000001020DEB\r\n:020203000A0BE4\r\n:01030000FFFD\r\n:0002000 1FD\r\n");
  CHECK(is_intel_hex(file));
  CHECK_THROWS_AS(read_memory_image(file), std::runtime_error); // the space in the last record

  const auto good = text(":0302000001020DEB\r\n:020203000A0BE4\r\n:01030000FFFD\r\n:00020001FD\r\n");
  const auto image = read_memory_image(good);
  REQUIRE(image.blocks.size() == 2);
  CHECK(image.blocks[0].address == 0x200);
  CHECK(image.blocks[0].data == Bytes{0x01, 0x02, 0x0D, 0x0A, 0x0B});
  CHECK(image.blocks[1].address == 0x300);
  CHECK(image.start == 0x200);
  CHECK(image.size() == 6);
  CHECK_THROWS_AS(read_memory_image(text(":0302000001020DEC\r\n")), std::runtime_error);
}

TEST_CASE("Memory image: MOS paper tape", "[memory_image]") {
  // the KIM-1 manual's own example is 18h bytes a record; these are shorter
  const auto file = text("\r\n;030200A9008501330\r\n;0000010001\r\n");
  CHECK_FALSE(is_intel_hex(file));
  CHECK(is_mos_paper_tape(file));
  const auto image = read_memory_image(text(";030200A900850133\r\n;0000010001\r\n"));
  REQUIRE(image.blocks.size() == 1);
  CHECK(image.blocks[0].address == 0x200);
  CHECK(image.blocks[0].data == Bytes{0xA9, 0x00, 0x85});
  CHECK_THROWS_AS(read_memory_image(text(";030200A900850134\r\n")), std::runtime_error);
}

TEST_CASE("Memory image: a dump with its listing", "[memory_image]") {
  const auto file = text("0200: A9 01 85 F1\n0204  4C 00 02  JMP START\n\n0300 EA\n");
  CHECK(is_hex_dump(file));
  const auto image = read_memory_image(file);
  REQUIRE(image.blocks.size() == 2);
  CHECK(image.blocks[0].data == Bytes{0xA9, 0x01, 0x85, 0xF1, 0x4C, 0x00, 0x02});
  CHECK_FALSE(is_memory_image(text("nothing here\n")));
  CHECK_FALSE(is_memory_image(Bytes{0x00, 0x01, 0x02}));
  CHECK_THROWS_AS(read_memory_image(text("nothing here\n")), std::runtime_error);
}
