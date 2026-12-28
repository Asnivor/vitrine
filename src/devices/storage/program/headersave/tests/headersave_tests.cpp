// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/headersave/headersave.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

TEST_CASE("Headersave fields and data", "[headersave]") {
  std::vector<std::uint8_t> file(32 + 4);
  file[0] = 0x00;
  file[1] = 0x40; // load address 0x4000
  file[2] = 0x03;
  file[3] = 0x40; // end address 0x4003
  file[4] = 0x10;
  file[5] = 0x40; // start address 0x4010
  file[12] = 'C';
  std::fill_n(file.begin() + 13, 3, 0xd3);
  std::copy_n(std::string_view("TEST").begin(), 4, file.begin() + 16);
  file[32] = 0x11;
  file[33] = 0x22;
  file[34] = 0x33;
  file[35] = 0x44;

  REQUIRE(is_headersave(file));
  const auto program = read_headersave(file, "TEST.Z80");
  CHECK(program.load == 0x4000);
  CHECK(program.end == 0x4003);
  CHECK(program.start == 0x4010);
  CHECK(program.type == 'C');
  CHECK(program.name == "TEST");
  CHECK(program.header.size() == 32);
  CHECK(program.data == std::vector<std::uint8_t>({0x11, 0x22, 0x33, 0x44}));
}

TEST_CASE("Headersave truncates a short body and rejects invalid headers", "[headersave]") {
  std::vector<std::uint8_t> file(32 + 2);
  file[0] = 0x00;
  file[1] = 0x20;
  file[2] = 0x00;
  file[3] = 0x20;
  file[13] = 0xd3;
  file[14] = 0xd3;
  file[15] = 0xd3;
  file[32] = 0xab;
  const auto program = read_headersave(file, "SHORT.Z80");
  CHECK(program.data == std::vector<std::uint8_t>({0xab}));
  REQUIRE(is_headersave(file));
  CHECK_THROWS_AS(read_headersave(std::vector<std::uint8_t>{}, "EMPTY.Z80"), TapeFormatError);
  file[2] = 0xff;
  file[3] = 0x1f;
  CHECK_THROWS_AS(read_headersave(file, "REVERSE.Z80"), TapeFormatError);
}

TEST_CASE("KC tape records become a Headersave program", "[headersave]") {
  constexpr std::string_view kSignature = "\xC3KC-TAPE by AF. ";
  std::vector<std::uint8_t> file;
  for (const char character : kSignature) {
    file.push_back(static_cast<std::uint8_t>(character));
  }
  std::vector<std::uint8_t> block(128);
  block[0] = 'P';
  block[1] = 'R';
  block[2] = 'G';
  block[16] = 3; // three addresses follow
  block[17] = 0x00;
  block[18] = 0x40;
  block[19] = 0x04;
  block[20] = 0x40; // end address after the four data bytes
  block[21] = 0x10;
  block[22] = 0x40;
  file.push_back(0);
  file.insert(file.end(), block.begin(), block.end());
  file.push_back(1);
  std::array<std::uint8_t, 128> program_data{};
  program_data[0] = 0x10;
  program_data[1] = 0x20;
  program_data[2] = 0x30;
  program_data[3] = 0x40;
  file.insert(file.end(), program_data.begin(), program_data.end());

  REQUIRE(is_z1013_kc_tap(file));
  const auto program = read_headersave(file, "TAPE.TAP");
  CHECK(program.name == "PRG");
  CHECK(program.load == 0x4000);
  CHECK(program.end == 0x4003);
  CHECK(program.start == 0x4010);
  CHECK(program.data == std::vector<std::uint8_t>({0x10, 0x20, 0x30, 0x40}));
}

} // namespace vitrine::devices
