// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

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

void put_tag(std::vector<std::uint8_t>& bytes, const char* tag, const std::vector<std::uint8_t>& body) {
  bytes.insert(bytes.end(), tag, tag + 4);
  put32(bytes, static_cast<std::uint32_t>(body.size()));
  bytes.insert(bytes.end(), body.begin(), body.end());
}

std::vector<std::uint8_t> pzx_header() {
  std::vector<std::uint8_t> bytes;
  put_tag(bytes, "PZXT", {});
  return bytes;
}

} // namespace

TEST_CASE("PZX PULS emits short, repeated and 31-bit durations", "[pzx]") {
  std::vector<std::uint8_t> body;
  put16(body, 500);
  put16(body, 600);
  put16(body, 0x8003);
  put16(body, 700);
  put16(body, 0x8001);
  put16(body, 0x8001);
  put16(body, 0x1234);

  std::vector<std::uint8_t> bytes = pzx_header();
  put_tag(bytes, "PULS", body);
  const auto blocks = read_pzx(bytes);
  REQUIRE(blocks.size() == 1);
  REQUIRE(blocks[0].type == TapeBlockType::PzxPulses);
  CHECK(blocks[0].periods == std::vector<int>{500, 600, 700, 700, 700, 65536 + 4660});
  CHECK(blocks[0].levels == std::vector<std::uint8_t>{0, 1, 0, 1, 0, 1});
  CHECK(blocks[0].initial_level == false);
}

TEST_CASE("PZX DATA encodes bits MSB first with pulse lists and tail", "[pzx]") {
  std::vector<std::uint8_t> body;
  put32(body, 3);    // 3 bits, initial low
  put16(body, 50);   // tail
  body.push_back(1); // one p0 pulse
  body.push_back(1); // one p1 pulse
  put16(body, 100);
  put16(body, 200);
  body.push_back(0xA0); // 101 in the first three MSB positions

  std::vector<std::uint8_t> bytes = pzx_header();
  put_tag(bytes, "DATA", body);
  const auto blocks = read_pzx(bytes);
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].type == TapeBlockType::PzxData);
  CHECK(blocks[0].data == std::vector<std::uint8_t>{0xA0});
  CHECK(blocks[0].periods == std::vector<int>{200, 100, 200, 50});
  CHECK(blocks[0].levels == std::vector<std::uint8_t>{0, 1, 0, 1});
  CHECK(blocks[0].initial_level == false);
}

TEST_CASE("PZX DATA honours initial high level", "[pzx]") {
  std::vector<std::uint8_t> body;
  put32(body, 0x80000001u);
  put16(body, 25);
  body.push_back(1);
  body.push_back(1);
  put16(body, 80);
  put16(body, 160);
  body.push_back(0);

  std::vector<std::uint8_t> bytes = pzx_header();
  put_tag(bytes, "DATA", body);
  const auto blocks = read_pzx(bytes);
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].initial_level == true);
  CHECK(blocks[0].periods == std::vector<int>{80, 25});
  CHECK(blocks[0].levels == std::vector<std::uint8_t>{1, 0});
}

TEST_CASE("PZX PAUS, STOP and metadata blocks have the code's block types", "[pzx]") {
  std::vector<std::uint8_t> bytes = pzx_header();
  std::vector<std::uint8_t> low_pause;
  put32(low_pause, 1234);
  put_tag(bytes, "PAUS", low_pause);

  std::vector<std::uint8_t> high_pause;
  put32(high_pause, 0x80000000u | 5678u);
  put_tag(bytes, "PAUS", high_pause);

  std::vector<std::uint8_t> stop48;
  put16(stop48, 1);
  put_tag(bytes, "STOP", stop48);

  std::vector<std::uint8_t> stop;
  put16(stop, 0);
  put_tag(bytes, "STOP", stop);

  std::vector<std::uint8_t> browse{'H', 'e', 'l', 'l', 'o'};
  put_tag(bytes, "BRWS", browse);

  std::vector<std::uint8_t> unknown{'X', 'Y', 'Z', 'W'};
  put_tag(bytes, "NOPE", unknown);

  const auto blocks = read_pzx(bytes);
  REQUIRE(blocks.size() == 5);
  CHECK(blocks[0].type == TapeBlockType::PzxPause);
  CHECK(blocks[0].initial_level == false);
  CHECK(blocks[0].periods == std::vector<int>{0, 1234, 0});
  CHECK(blocks[1].type == TapeBlockType::PzxPause);
  CHECK(blocks[1].initial_level == true);
  CHECK(blocks[1].periods == std::vector<int>{0, 5678, 0});
  CHECK(blocks[2].type == TapeBlockType::StopTheTape48K);
  CHECK(blocks[2].command == TapeCommand::StopTheTape48K);
  CHECK(blocks[3].type == TapeBlockType::PauseOrStop);
  CHECK(blocks[3].command == TapeCommand::StopTheTape);
  CHECK(blocks[4].type == TapeBlockType::PzxBrowse);
}

TEST_CASE("PZX malformed input is rejected rather than crashing", "[pzx]") {
  CHECK_FALSE(is_pzx(std::vector<std::uint8_t>{'B', 'A', 'D', '!'}));
  CHECK_THROWS_AS(read_pzx(std::vector<std::uint8_t>{'B', 'A', 'D', '!'}), TapeFormatError);

  std::vector<std::uint8_t> truncated = pzx_header();
  put_tag(truncated, "PULS", {1});
  CHECK_THROWS_AS(read_pzx(truncated), TapeFormatError);

  std::vector<std::uint8_t> bad_length = pzx_header();
  bad_length.insert(bad_length.end(), {'P', 'U', 'L', 'S'});
  put32(bad_length, 0xFFFFFFFFu);
  CHECK_THROWS_AS(read_pzx(bad_length), TapeFormatError);
}
