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

} // namespace vitrine::devices
