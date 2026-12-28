// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/ordos/ordos.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {

TEST_CASE("ORDOS program header and payload", "[ordos]") {
  std::vector<std::uint8_t> file(16 + 4);
  file[0] = 'T';
  file[1] = 'E';
  file[2] = 'S';
  file[3] = 'T';
  file[8] = 0x00;
  file[9] = 0x20; // load address 0x2000
  file[10] = 0x04;
  file[11] = 0x00; // four bytes
  file[12] = 0xaa;
  file[13] = 0xbb;
  file[14] = 0xcc;
  file[15] = 0xdd;
  file[16] = 0x10;
  file[17] = 0x20;
  file[18] = 0x30;
  file[19] = 0x40;

  const auto program = read_ordos_program(file);
  CHECK(program.load == 0x2000);
  CHECK(program.name == "TEST");
  CHECK(program.data == std::vector<std::uint8_t>({0x10, 0x20, 0x30, 0x40}));
}

TEST_CASE("ORDOS text signature is stripped", "[ordos]") {
  constexpr std::array<std::uint8_t, 16> kSignature = {'O', 'r', 'i', 'o', 'n', '-', '1',  '2',
                                                       '8', ' ', 'f', 'i', 'l', 'e', '\r', '\n'};
  std::vector<std::uint8_t> file(kSignature.begin(), kSignature.end());
  file.resize(16 + 16 + 2);
  file[16 + 0] = 'A';
  file[16 + 8] = 0x00;
  file[16 + 9] = 0x30;
  file[16 + 10] = 0x02;
  file[16 + 11] = 0x00;
  file[16 + 16] = 0x55;
  file[16 + 17] = 0x66;
  const auto program = read_ordos_program(file);
  CHECK(program.load == 0x3000);
  CHECK(program.name == "A");
  CHECK(program.data == std::vector<std::uint8_t>({0x55, 0x66}));
}

TEST_CASE("ORDOS rejects empty, truncated and zero-length files", "[ordos]") {
  CHECK_THROWS_AS(read_ordos_program({}), std::runtime_error);
  CHECK_THROWS_AS(read_ordos_program(std::vector<std::uint8_t>(15, 0)), std::runtime_error);

  std::vector<std::uint8_t> file(16 + 2);
  file[10] = 0x03;
  file[11] = 0x00;
  CHECK_THROWS_AS(read_ordos_program(file), std::runtime_error);

  file[10] = 0;
  file[11] = 0;
  CHECK_THROWS_AS(read_ordos_program(file), std::runtime_error);
}

} // namespace vitrine::devices
