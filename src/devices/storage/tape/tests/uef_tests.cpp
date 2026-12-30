// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/compress.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <string>
#include <vector>

using namespace vitrine;
using namespace vitrine::devices;

namespace {

void put16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
  bytes.push_back(static_cast<std::uint8_t>(value));
  bytes.push_back(static_cast<std::uint8_t>(value >> 8));
}

void put32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
  put16(bytes, static_cast<std::uint16_t>(value));
  put16(bytes, static_cast<std::uint16_t>(value >> 16));
}

void put_chunk(std::vector<std::uint8_t>& bytes, std::uint16_t type,
               const std::vector<std::uint8_t>& payload) {
  put16(bytes, type);
  put32(bytes, static_cast<std::uint32_t>(payload.size()));
  bytes.insert(bytes.end(), payload.begin(), payload.end());
}

std::vector<std::uint8_t> uef(const std::vector<std::uint8_t>& chunks) {
  std::vector<std::uint8_t> bytes;
  const std::string header = "UEF File!";
  bytes.insert(bytes.end(), header.begin(), header.end());
  bytes.push_back(0);
  bytes.push_back(0);
  bytes.push_back(10);
  bytes.insert(bytes.end(), chunks.begin(), chunks.end());
  return bytes;
}

std::vector<std::uint8_t> chunk(std::uint16_t type, const std::vector<std::uint8_t>& payload) {
  std::vector<std::uint8_t> bytes;
  put_chunk(bytes, type, payload);
  return bytes;
}

std::vector<std::uint8_t> le_float(float value) {
  std::uint32_t bits = 0;
  static_assert(sizeof(value) == sizeof(bits));
  std::memcpy(&bits, &value, sizeof(bits));
  std::vector<std::uint8_t> bytes;
  put32(bytes, bits);
  return bytes;
}

} // namespace

TEST_CASE("UEF: a carrier, data and gap form one plain tape", "[uef]") {
  std::vector<std::uint8_t> chunks;
  put_chunk(chunks, 0x0110, {4, 0});
  put_chunk(chunks, 0x0100, {0xA5});
  put_chunk(chunks, 0x0112, {100, 0});

  const auto bytes = uef(chunks);
  CHECK(is_uef(bytes));
  const auto blocks = read_uef(bytes);
  REQUIRE(blocks.size() == 3);
  CHECK(blocks[0].type == TapeBlockType::UefCarrier);
  CHECK(blocks[0].periods.size() == 8);
  CHECK(blocks[1].type == TapeBlockType::UefData);
  CHECK(blocks[1].periods.size() == 30);
  CHECK(blocks[2].type == TapeBlockType::UefGap);
  REQUIRE(blocks[2].periods.size() == 1);
  CHECK(blocks[2].periods[0] == 145833);
}

TEST_CASE("UEF: gzip-compressed input gives the same blocks", "[uef]") {
  std::vector<std::uint8_t> chunks;
  put_chunk(chunks, 0x0110, {4, 0});
  put_chunk(chunks, 0x0100, {0xA5});
  put_chunk(chunks, 0x0112, {100, 0});
  const auto plain = uef(chunks);
  const auto compressed = gzip(plain);
  REQUIRE(compressed.has_value());
  CHECK(is_uef(*compressed));
  const auto plain_blocks = read_uef(plain);
  const auto compressed_blocks = read_uef(*compressed);
  REQUIRE(compressed_blocks.size() == plain_blocks.size());
  for (std::size_t i = 0; i < plain_blocks.size(); ++i) {
    CHECK(compressed_blocks[i].type == plain_blocks[i].type);
    CHECK(compressed_blocks[i].periods == plain_blocks[i].periods);
    CHECK(compressed_blocks[i].levels == plain_blocks[i].levels);
  }
}

TEST_CASE("UEF: explicit bit and defined-format chunks encode their framing", "[uef]") {
  SECTION("0102 explicit bits") {
    const auto bytes = uef(chunk(0x0102, {0, 0xA5}));
    const auto blocks = read_uef(bytes);
    REQUIRE(blocks.size() == 1);
    CHECK(blocks[0].type == TapeBlockType::UefData);
    CHECK(blocks[0].periods.size() == 24);
  }

  SECTION("0104 seven-bit even parity and two stop bits") {
    const auto bytes = uef(chunk(0x0104, {7, 'E', 2, 0x00}));
    const auto blocks = read_uef(bytes);
    REQUIRE(blocks.size() == 1);
    CHECK(blocks[0].periods.size() == 28);
  }
}

TEST_CASE("UEF: carrier, dummy-byte and gap chunks have the code's effects", "[uef]") {
  SECTION("0111 carrier, dummy &AA, carrier") {
    const auto bytes = uef(chunk(0x0111, {1, 0, 1, 0}));
    const auto blocks = read_uef(bytes);
    REQUIRE(blocks.size() == 1);
    CHECK(blocks[0].type == TapeBlockType::UefCarrier);
    CHECK(blocks[0].periods.size() == 34);
  }

  SECTION("0112 gap in baud units") {
    const auto bytes = uef(chunk(0x0112, {100, 0}));
    const auto blocks = read_uef(bytes);
    REQUIRE(blocks.size() == 1);
    REQUIRE(blocks[0].periods.size() == 1);
    CHECK(blocks[0].periods[0] == 145833);
  }

  SECTION("0116 floating-point gap") {
    const auto bytes = uef(chunk(0x0116, le_float(0.01f)));
    const auto blocks = read_uef(bytes);
    REQUIRE(blocks.size() == 1);
    REQUIRE(blocks[0].periods.size() == 1);
    // 0.01f is a hair under 0.01 s, and the writer carries the fraction: 34,999 or 35,000 T-states.
    CHECK(blocks[0].periods[0] >= 34999);
    CHECK(blocks[0].periods[0] <= 35000);
  }
}

TEST_CASE("UEF: base-frequency and baud chunks change emitted pulses", "[uef]") {
  SECTION("0113 changes the base frequency") {
    std::vector<std::uint8_t> chunks;
    put_chunk(chunks, 0x0113, le_float(2400.0f));
    put_chunk(chunks, 0x0110, {1, 0});
    const auto blocks = read_uef(uef(chunks));
    REQUIRE(blocks.size() == 1);
    REQUIRE(blocks[0].periods.size() == 2);
    CHECK(blocks[0].periods[0] == 364);
  }

  SECTION("0117 selects 300 baud") {
    std::vector<std::uint8_t> chunks;
    put_chunk(chunks, 0x0117, {300 & 0xFF, 300 >> 8});  // 300, little-endian
    put_chunk(chunks, 0x0100, {0x00});
    const auto blocks = read_uef(uef(chunks));
    REQUIRE(blocks.size() == 1);
    CHECK(blocks[0].periods.size() == 88);
  }
}

TEST_CASE("UEF: security-cycle and origin chunks are handled", "[uef]") {
  SECTION("0114 security cycles") {
    const std::vector<std::uint8_t> payload = {8, 0, 0, 'P', 'W', 0x55};
    const auto blocks = read_uef(uef(chunk(0x0114, payload)));
    REQUIRE(blocks.size() == 1);
    // Eight cycles are sixteen half-cycles; 'P' drops the first cycle's first half and 'W' the last cycle's
    // second half.
    CHECK(blocks[0].periods.size() == 14);
  }

  SECTION("0000 makes MakeUEF parity correction apply") {
    std::vector<std::uint8_t> chunks;
    put_chunk(chunks, 0x0000, {'M', 'a', 'k', 'e', 'U', 'E', 'F', ' ', 'V', '2', '.', '4'});
    put_chunk(chunks, 0x0104, {8, 'E', 1, 0x00});
    const auto blocks = read_uef(uef(chunks));
    REQUIRE(blocks.size() == 1);
    CHECK(blocks[0].periods.size() == 24);
  }
}

TEST_CASE("UEF: malformed and unknown chunks are safe", "[uef]") {
  CHECK_FALSE(is_uef(std::vector<std::uint8_t>{'B', 'A', 'D', '!' }));
  CHECK_THROWS_AS(read_uef(std::vector<std::uint8_t>{'B', 'A', 'D', '!'}), TapeFormatError);

  std::vector<std::uint8_t> truncated = uef({});
  put16(truncated, 0x0100);
  put32(truncated, 4);
  truncated.push_back(0xAA);
  CHECK_THROWS_AS(read_uef(truncated), TapeFormatError);

  std::vector<std::uint8_t> unknown;
  put_chunk(unknown, 0x7FFF, {1, 2, 3});
  CHECK_THROWS_AS(read_uef(uef(unknown)), TapeFormatError);

  unknown.clear();
  put_chunk(unknown, 0x0110, {2, 0});
  put_chunk(unknown, 0x7FFF, {1, 2, 3});
  put_chunk(unknown, 0x0112, {10, 0});
  const auto blocks = read_uef(uef(unknown));
  CHECK(blocks.size() == 2);

  // One byte says 255 of that byte's bits are unused, even though it has no payload bits.
  std::vector<std::uint8_t> explicit_bits;
  put_chunk(explicit_bits, 0x0102, {255});
  CHECK_THROWS_AS(read_uef(uef(explicit_bits)), TapeFormatError);
}
