// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/atom_atm/atm.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace vitrine::devices {

TEST_CASE("Atom ATM: name, load address, run address and bytes", "[atom_atm]") {
  std::vector<std::uint8_t> file(22);
  const std::array<std::uint8_t, 16> name = {'T', 'E', 'S', 'T', ' ', ' ', ' ', ' ',
                                             ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' '};
  std::copy(name.begin(), name.end(), file.begin());
  file[0x10] = 0x00; // load address &2900
  file[0x11] = 0x29;
  file[0x12] = 0x00; // run address &2900
  file[0x13] = 0x29;
  file[0x14] = 3; // length 3
  file[0x15] = 0;
  file.insert(file.end(), {0xEA, 0x01, 0x02});

  const auto program = read_atm(file);
  REQUIRE(program.has_value());
  CHECK(std::string(reinterpret_cast<const char*>(program->name.data()), program->name.size()) == "TEST            ");
  CHECK(program->load == 0x2900);
  CHECK(program->run == 0x2900);
  REQUIRE(program->data.size() == 3);
  CHECK(program->data[0] == 0xEA);
  CHECK(program->data[1] == 0x01);
  CHECK(program->data[2] == 0x02);

  std::vector<std::uint8_t> basic = file;
  basic[0x12] = static_cast<std::uint8_t>(AtmProgram::kBasic);
  basic[0x13] = static_cast<std::uint8_t>(AtmProgram::kBasic >> 8);
  const auto basic_program = read_atm(basic);
  REQUIRE(basic_program.has_value());
  CHECK(basic_program->run == AtmProgram::kBasic);
}

TEST_CASE("Atom ATM: damaged headers and lengths are rejected", "[atom_atm]") {
  CHECK_FALSE(read_atm({}).has_value());
  CHECK_FALSE(read_atm(std::vector<std::uint8_t>(21, 0)).has_value());

  std::vector<std::uint8_t> too_short(22);
  too_short[0x14] = 1;
  too_short[0x15] = 0;
  CHECK_FALSE(read_atm(too_short).has_value());

  std::vector<std::uint8_t> past_end(22);
  past_end[0x14] = 0xFF;
  past_end[0x15] = 0xFF;
  CHECK_FALSE(read_atm(past_end).has_value());

  std::vector<std::uint8_t> good(22);
  good[0x14] = 0;
  good[0x15] = 0;
  const auto program = read_atm(good);
  REQUIRE(program.has_value());
  CHECK(program->data.empty());
}

TEST_CASE("Atom ATM rejects every short prefix of a complete file", "[atom_atm][damage]") {
  std::vector<std::uint8_t> file(22 + 278);
  file[0x10] = 0x00;
  file[0x11] = 0x29;
  file[0x12] = 0x00;
  file[0x13] = 0x29;
  file[0x14] = 0x16;
  file[0x15] = 0x01;
  std::fill(file.begin() + 22, file.end(), 0xEA);

  for (std::size_t length = 0; length < file.size(); ++length) {
    CHECK_FALSE(read_atm(std::span<const std::uint8_t>(file.data(), length)).has_value());
  }

  const auto program = read_atm(file);
  REQUIRE(program.has_value());
  CHECK(program->data.size() == 278);
}

TEST_CASE("Atom ATM handles uniform hostile and empty files", "[atom_atm][damage]") {
  CHECK_FALSE(read_atm({}).has_value());
  CHECK_FALSE(read_atm(std::vector<std::uint8_t>(300, 0xFF)).has_value());
  const auto all_zero = read_atm(std::vector<std::uint8_t>(300, 0x00));
  REQUIRE(all_zero.has_value());
  CHECK(all_zero->data.empty());

  std::vector<std::uint8_t> zeros(22);
  const auto zero_program = read_atm(zeros);
  REQUIRE(zero_program.has_value());
  CHECK(zero_program->load == 0);
  CHECK(zero_program->run == 0);
  CHECK(zero_program->data.empty());
}

TEST_CASE("Atom ATM treats maximum and zero header words exactly", "[atom_atm][damage]") {
  std::vector<std::uint8_t> file(24);
  file[0x10] = 0xFF;
  file[0x11] = 0xFF;
  file[0x12] = 0;
  file[0x13] = 0;
  file[0x14] = 2;
  file[0x15] = 0;
  file[22] = 0xA5;
  file[23] = 0x5A;

  const auto program = read_atm(file);
  REQUIRE(program.has_value());
  CHECK(program->load == 0xFFFF);
  CHECK(program->run == 0);
  CHECK(std::ranges::equal(program->data, std::array<std::uint8_t, 2>{0xA5, 0x5A}));

  file[0x14] = 0xFF;
  file[0x15] = 0xFF;
  CHECK_FALSE(read_atm(file).has_value());
}

TEST_CASE("Atom ATM rejects a cut in its name and address fields", "[atom_atm][damage]") {
  std::vector<std::uint8_t> file(22);
  std::fill(file.begin(), file.begin() + 16, 0x20);
  file[0x10] = 0x00;
  file[0x11] = 0x40;
  file[0x12] = 0x10;
  file[0x13] = 0x40;
  file[0x14] = 1;
  file[0x15] = 0;
  file.push_back(0xD3);

  for (std::size_t length = 16; length <= 21; ++length) {
    CHECK_FALSE(read_atm(std::span<const std::uint8_t>(file.data(), length)).has_value());
  }
  REQUIRE(read_atm(file).has_value());
}

} // namespace vitrine::devices
