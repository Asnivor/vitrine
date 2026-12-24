// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/bmjr_tape/bmjr_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine::devices;

std::vector<std::uint8_t> text(std::string_view characters) { return {characters.begin(), characters.end()}; }

SRecordProgram program_of(std::size_t size) {
  SRecordProgram program;
  program.address = 0x1000;
  program.start = 0x1004;
  for (std::size_t index = 0; index < size; ++index) {
    program.data.push_back(static_cast<std::uint8_t>(index * 7));
  }
  return program;
}

} // namespace

TEST_CASE("Basic Master tape: records, their names and addresses", "[tape][bmjr_tape]") {
  const auto image = bmjr_tape_of(program_of(600), "mazy (2020)");
  REQUIRE(is_bmjr_tape(image));
  const auto file = bmjr_tape_file(image);
  REQUIRE(file.has_value());
  CHECK(file->name == "MAZY20");
  CHECK(file->type == 'B');
  CHECK(file->address == 0x1000);
  // the leader, the mark, the header and its sum
  CHECK(std::all_of(image.begin(), image.begin() + 65, [](std::uint8_t value) { return value == 0xFF; }));
  CHECK(image[65] == 0x01);
  CHECK(image[66] == 0x01);
  int sum = 0;
  for (std::size_t at = 66; at < 66 + 15; ++at) {
    sum += image[at];
  }
  CHECK((sum & 0xFF) == 0);
  const auto blocks = read_bmjr_tape(image);
  REQUIRE(blocks.size() == 4); // 256 + 256 + 88 bytes and the end
  CHECK(blocks[0].data.size() == 65 + 1 + 15 + 256 + 1);
  CHECK(blocks[2].data.size() == 65 + 1 + 15 + 88 + 1);
}

TEST_CASE("Basic Master tape: the signal of a byte", "[tape][bmjr_tape]") {
  const auto blocks = read_bmjr_tape(bmjr_tape_of(program_of(1), "A"));
  const auto& periods = blocks.at(0).periods;
  // a second of ones, then FFh: a zero of eight half waves and ten ones of sixteen
  constexpr std::size_t kCarrier = 300 * 16;
  REQUIRE(periods.size() > kCarrier + 8 + 160);
  CHECK(periods[kCarrier - 1] == 729);
  CHECK(periods[kCarrier] == 1458);
  CHECK(periods[kCarrier + 7] == 1458);
  CHECK(periods[kCarrier + 8] == 729);
  CHECK(periods[kCarrier + 8 + 159] == 729);
  CHECK(periods[kCarrier + 8 + 160] == 1458);
}

TEST_CASE("Basic Master tape: a last record without data, and damage", "[tape][bmjr_tape]") {
  auto image = bmjr_tape_of(program_of(20), "GAME");
  image.pop_back();
  image.pop_back();
  CHECK(read_bmjr_tape(image).size() == 2);
  auto damaged = image;
  damaged[70] ^= 1;
  CHECK_FALSE(is_bmjr_tape(damaged));
  CHECK_THROWS_AS(read_bmjr_tape(damaged), TapeFormatError);
  CHECK_FALSE(is_bmjr_tape(std::vector<std::uint8_t>(200, 0xFF)));
  CHECK_FALSE(is_bmjr_tape({}));
}

TEST_CASE("S-records: a program for the Basic Master", "[tape][bmjr_tape]") {
  const auto image = text("S107100001020304DE\r\nS1051006AABB7F\r\nS9031002EA\r\n");
  REQUIRE(is_s_record_program(image));
  const auto program = read_s_record_program(image);
  CHECK(program.address == 0x1000);
  CHECK(program.start == 0x1002);
  CHECK(program.data == std::vector<std::uint8_t>{1, 2, 3, 4, 0, 0, 0xAA, 0xBB});
  CHECK(is_s_record_program(text("S107100001020304DD\r\n"))); // TOSEC's have wrong sums
  CHECK_FALSE(is_s_record_program(text("S108100001020304DE\r\n")));
  CHECK_FALSE(is_s_record_program(text("SAVE")));
  CHECK_THROWS_AS(read_s_record_program(text("S9031002EA\r\n")), TapeFormatError);
}
