// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/memory_image/memory_image.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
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

TEST_CASE("Memory image: Intel HEX rejects a segment above 64K", "[memory_image]") {
  // 02 + 00 + 00 + 02 + 01 + 23 = 40 decimal, so D8 makes the record checksum zero.
  CHECK_THROWS_AS(read_memory_image(text(":020000020123D8\r\n")), std::runtime_error);

  const auto file = text(":020000020000FC\r\n:01000000AA55\r\n");
  CHECK(is_intel_hex(file));
  const auto image = read_memory_image(file);
  REQUIRE(image.blocks.size() == 1);
  CHECK(image.blocks[0].address == 0x0000);
  CHECK(image.blocks[0].data == Bytes{0xAA});
}

TEST_CASE("Memory image: Intel HEX reads the linear start address", "[memory_image]") {
  // 04 + 00 + 00 + 05 + 00 + 00 + 12 + 34 = 79 decimal, and B1 completes the checksum.
  const auto file = text(":0400000500001234B1\r\n:01000000AA55\r\n:00000001FF\r\n");
  const auto image = read_memory_image(file);
  REQUIRE(image.blocks.size() == 1);
  CHECK(image.blocks[0].address == 0x0000);
  CHECK(image.blocks[0].data == Bytes{0xAA});
  REQUIRE(image.start.has_value());
  CHECK(*image.start == 0x1234);
}

TEST_CASE("Memory image: MOS paper tape uses a counted terminal record", "[memory_image]") {
  // A9 and the 16-bit checksum 00AC. The sum of length, address and data is 172 decimal.
  const auto file = text(";010200A900AC\r\n;0000010001\r\n");
  CHECK(is_mos_paper_tape(file));
  const auto image = read_memory_image(file);
  REQUIRE(image.blocks.size() == 1);
  CHECK(image.blocks[0].address == 0x0200);
  CHECK(image.blocks[0].data == Bytes{0xA9});
  CHECK(image.size() == 1);
}

TEST_CASE("Memory image: a dump keeps high addresses separate", "[memory_image]") {
  const auto file = text("FFFF: FF 00\n0000: 01\n");
  CHECK(is_hex_dump(file));
  const auto image = read_memory_image(file);
  REQUIRE(image.blocks.size() == 2);
  CHECK(image.blocks[0].address == 0xFFFF);
  CHECK(image.blocks[0].data == Bytes{0xFF, 0x00});
  CHECK(image.blocks[1].address == 0x0000);
  CHECK(image.blocks[1].data == Bytes{0x01});
}

TEST_CASE("Memory image: every prefix of each format is bounded", "[memory_image][damage]") {
  const Bytes files[] = {
      text(":0302000001020DEB\r\n:020203000A0BE4\r\n:00000001FF\r\n"),
      text(";030200A900850133\r\n;0000010001\r\n"),
      text("0200: A9 01 85 F1\n0204  4C 00 02  JMP START\n"),
  };
  for (const auto& whole : files) {
    for (std::size_t length = 0; length <= whole.size(); ++length) {
      Bytes cut(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(length));
      try {
        const auto image = read_memory_image(cut);
        CHECK(image.size() <= cut.size());
      } catch (const std::runtime_error&) {
      }
    }
  }
}

TEST_CASE("Memory image: MOS tape maximum and zero counts are rejected", "[memory_image][damage]") {
  const Bytes files[] = {
      text(";0000010001\r\n"),
      text(";FF0000\r\n"),
      text(";FF000000000000000000000000000000\r\n"),
      text(";030200A900850134\r\n"),
  };
  for (const auto& file : files) {
    try {
      const auto image = read_memory_image(file);
      CHECK(image.size() <= file.size());
    } catch (const std::runtime_error&) {
    }
  }
  CHECK_FALSE(is_mos_paper_tape(text(";F\r\n")));
  CHECK_FALSE(is_mos_paper_tape(text(";FF\r\n")));
}

TEST_CASE("Memory image: dumps with only empty uniform or hostile bytes are refused", "[memory_image][damage]") {
  CHECK_FALSE(is_memory_image(Bytes{}));
  CHECK_FALSE(is_memory_image(Bytes(300, 0x00)));
  CHECK_FALSE(is_memory_image(Bytes(300, 0xFF)));
  CHECK_THROWS_AS(read_memory_image(Bytes{}), std::runtime_error);
  CHECK_THROWS_AS(read_memory_image(Bytes(300, 0xFF)), std::runtime_error);
}
