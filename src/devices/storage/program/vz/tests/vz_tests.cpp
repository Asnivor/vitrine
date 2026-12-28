// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME src/mame/vtech/vtech1.cpp (the .vz loader)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#include "devices/storage/program/vz/vz.h"

#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <vector>

namespace vitrine::devices {

TEST_CASE("VZ BASIC heading and payload", "[vz]") {
  std::vector<std::uint8_t> file(24 + 4);
  file[4] = 'H';
  file[5] = 'E';
  file[6] = 'L';
  file[7] = 'L';
  file[8] = 'O';
  file[21] = 0xf0;
  file[22] = 0x00;
  file[23] = 0x40; // start 0x4000
  file[24] = 0x10;
  file[25] = 0x20;
  file[26] = 0x30;
  file[27] = 0x40;

  REQUIRE(is_vz(file));
  const auto program = read_vz(file, "HELLO.VZ");
  CHECK(program.name == "HELLO");
  CHECK(program.basic);
  CHECK(program.start == 0x4000);
  CHECK(std::vector(program.data.begin(), program.data.end()) == std::vector<std::uint8_t>({0x10, 0x20, 0x30, 0x40}));
}

TEST_CASE("VZ machine-code and memory-boundary variants", "[vz]") {
  std::vector<std::uint8_t> file(24 + 2);
  file[4] = 'C';
  file[5] = 'O';
  file[6] = 'D';
  file[7] = 'E';
  file[21] = 0xf1;
  file[22] = 0xff;
  file[23] = 0xff;
  file[24] = 0xaa;
  file[25] = 0xbb;
  CHECK_FALSE(is_vz(file));
  CHECK_THROWS_AS(read_vz(file, "PAST.VZ"), std::runtime_error);

  file[22] = 0xff;
  file[23] = 0x10; // start 0x10ff
  REQUIRE(is_vz(file));
  const auto program = read_vz(file, "CODE.VZ");
  CHECK_FALSE(program.basic);
  CHECK(program.name == "CODE");
  CHECK(program.start == 0x10ff);
}

TEST_CASE("VZ rejects empty and wrong-type headers", "[vz]") {
  CHECK_FALSE(is_vz({}));
  CHECK_THROWS_AS(read_vz({}, "EMPTY.VZ"), std::runtime_error);

  std::vector<std::uint8_t> file(24, 0);
  file[21] = 0xf2;
  CHECK_FALSE(is_vz(file));
  CHECK_THROWS_AS(read_vz(file, "BAD.VZ"), std::runtime_error);

  file.resize(23);
  CHECK_FALSE(is_vz(file));
  CHECK_THROWS_AS(read_vz(file, "SHORT.VZ"), std::runtime_error);
}

} // namespace vitrine::devices
