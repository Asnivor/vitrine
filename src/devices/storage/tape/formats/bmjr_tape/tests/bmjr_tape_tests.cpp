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

TEST_CASE("Basic Master tape: 256 bytes use zero length and have a final start record", "[tape][bmjr_tape]") {
  const auto image = bmjr_tape_of(program_of(256), "EDGE");
  REQUIRE(is_bmjr_tape(image));

  // Header: more=1, version=1, name EDGE + spaces, dot, B, record 1, zero length, address 1000h.
  CHECK(image[66] == 0x01);
  CHECK(image[67] == 0x01);
  CHECK(image[68] == 'E');
  CHECK(image[69] == 'D');
  CHECK(image[70] == 'G');
  CHECK(image[71] == 'E');
  CHECK(image[72] == ' ');
  CHECK(image[73] == ' ');
  CHECK(image[74] == '.');
  CHECK(image[75] == 'B');
  CHECK(image[76] == 0x01);
  CHECK(image[77] == 0x00); // zero means 256 bytes
  CHECK(image[78] == 0x10);
  CHECK(image[79] == 0x00);
  int header_sum = 0;
  for (std::size_t at = 66; at < 81; ++at) {
    header_sum += image[at];
  }
  CHECK((header_sum & 0xFF) == 0);

  const auto files = bmjr_tape_files(image);
  REQUIRE(files.size() == 1);
  CHECK(files[0].file.address == 0x1000);
  CHECK(files[0].start == 0x1004);
  REQUIRE(files[0].data.size() == 256);
  CHECK(files[0].problem.empty());
  CHECK(files[0].data[0] == 0);
  CHECK(files[0].data[255] == static_cast<std::uint8_t>(255 * 7)); // 1785 wraps to 0xF9
  CHECK(read_bmjr_tape(image).size() == 2);
}

TEST_CASE("Basic Master tape: a bad data sum is reported on the file", "[tape][bmjr_tape]") {
  auto image = bmjr_tape_of(program_of(20), "GAME");
  // The first record's 20 data bytes start at 81h and its sum is at 101h.
  image[101] ^= 0x01;
  CHECK(is_bmjr_tape(image));
  const auto files = bmjr_tape_files(image);
  REQUIRE(files.size() == 1);
  CHECK(files[0].problem == "a record's sum is wrong");
}

TEST_CASE("Basic Master tape: consecutive files keep separate names and data", "[tape][bmjr_tape]") {
  auto first = bmjr_tape_of(program_of(16), "ONE");
  const auto second = bmjr_tape_of(program_of(12), "TWO");
  first.insert(first.end(), second.begin(), second.end());
  const auto files = bmjr_tape_files(first);
  REQUIRE(files.size() == 2);
  CHECK(files[0].file.name == "ONE");
  CHECK(files[1].file.name == "TWO");
  CHECK(files[0].data.size() == 16);
  CHECK(files[1].data.size() == 12);
  CHECK(files[0].problem.empty());
  CHECK(files[1].problem.empty());
}

TEST_CASE("Basic Master tape: names keep only the first six letters and digits", "[tape][bmjr_tape]") {
  const auto image = bmjr_tape_of(program_of(1), "A-B2 C_D");
  const auto file = bmjr_tape_file(image);
  REQUIRE(file.has_value());
  // Hyphens, spaces and underscores are omitted; AB2CD is the first six alphanumerics.
  CHECK(file->name == "AB2CD");
  CHECK(file->type == 'B');
  CHECK(file->address == 0x1000);
}

TEST_CASE("S-record: one byte at the 64 KB end is accepted", "[tape][bmjr_tape]") {
  // S1 count 04: two address bytes, one data byte and one checksum.
  const auto image = text("S104FFFFAABB\r\n");
  REQUIRE(is_s_record_program(image));
  const auto program = read_s_record_program(image);
  CHECK(program.address == 0xFFFF);
  CHECK(program.start == 0xFFFF);
  CHECK(program.data == std::vector<std::uint8_t>{0xAA});
}

TEST_CASE("Basic Master tape handles empty, all-zero and all-FF inputs", "[tape][bmjr_tape][damage]") {
  CHECK_FALSE(is_bmjr_tape(std::span<const std::uint8_t>{}));
  CHECK_THROWS_AS(read_bmjr_tape(std::span<const std::uint8_t>{}), TapeFormatError);
  CHECK_FALSE(is_bmjr_tape(std::vector<std::uint8_t>(300, 0)));
  CHECK_FALSE(is_bmjr_tape(std::vector<std::uint8_t>(300, 0xFF)));
  CHECK_THROWS_AS(read_bmjr_tape(std::vector<std::uint8_t>(300, 0)), TapeFormatError);
  CHECK_THROWS_AS(read_bmjr_tape(std::vector<std::uint8_t>(300, 0xFF)), TapeFormatError);
}
