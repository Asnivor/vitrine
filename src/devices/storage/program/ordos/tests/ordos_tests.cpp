// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/ordos/ordos.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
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

TEST_CASE("ORDOS: every prefix through the header and payload is bounded", "[ordos][damage]") {
  std::vector<std::uint8_t> whole(16 + 4);
  whole[0] = 'T';
  whole[1] = 'E';
  whole[2] = 'S';
  whole[3] = 'T';
  whole[8] = 0x00;
  whole[9] = 0x20;
  whole[10] = 0x04;
  whole[11] = 0x00;
  whole[16] = 0x10;
  whole[17] = 0x20;
  whole[18] = 0x30;
  whole[19] = 0x40;
  for (std::size_t length = 0; length <= whole.size(); ++length) {
    std::vector<std::uint8_t> cut(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(length));
    try {
      const auto program = read_ordos_program(cut);
      CHECK(program.load <= 0xFFFF);
      CHECK(program.data.size() <= cut.size());
    } catch (const std::runtime_error&) {
    }
  }
}

TEST_CASE("ORDOS: maximum and zero length fields are refused or bounded", "[ordos][damage]") {
  std::vector<std::uint8_t> file(16 + 1);
  file[10] = 0x01;
  file[11] = 0x00;
  file[16] = 0xAA;
  const auto one = read_ordos_program(file);
  CHECK(one.data.size() == 1);
  CHECK(one.data[0] == 0xAA);

  file[10] = 0xFF;
  file[11] = 0xFF;
  CHECK_THROWS_AS(read_ordos_program(file), std::runtime_error);

  file.resize(16);
  file[10] = 0;
  file[11] = 0;
  CHECK_THROWS_AS(read_ordos_program(file), std::runtime_error);
}

TEST_CASE("ORDOS: minimum and maximum load addresses are usable", "[ordos][damage]") {
  std::vector<std::uint8_t> file(16 + 1);
  file[8] = 0;
  file[9] = 0;
  file[10] = 1;
  file[11] = 0;
  file[16] = 0x55;
  const auto minimum = read_ordos_program(file);
  CHECK(minimum.load == 0x0000);
  CHECK(minimum.data == std::vector<std::uint8_t>{0x55});

  file[8] = 0xFF;
  file[9] = 0xFF;
  const auto maximum = read_ordos_program(file);
  CHECK(maximum.load == 0xFFFF);
  CHECK(maximum.data == std::vector<std::uint8_t>{0x55});
}

TEST_CASE("ORDOS: cut text signatures and tape headers are refused safely", "[ordos][damage]") {
  constexpr std::array<std::uint8_t, 16> kSignature = {'O', 'r', 'i', 'o', 'n', '-', '1',  '2',
                                                       '8', ' ', 'f', 'i', 'l', 'e', '\r', '\n'};
  for (std::size_t length = 0; length <= kSignature.size(); ++length) {
    std::vector<std::uint8_t> cut(kSignature.begin(), kSignature.begin() + static_cast<std::ptrdiff_t>(length));
    try {
      const auto program = read_ordos_program(cut);
      CHECK(program.data.size() <= cut.size());
    } catch (const std::runtime_error&) {
    }
  }

  std::vector<std::uint8_t> tape(77 + 16 + 2);
  tape[10] = 0;
  tape[11] = 0;
  tape[77 + 8] = 0x00;
  tape[77 + 9] = 0x30;
  tape[77 + 10] = 0x02;
  tape[77 + 11] = 0x00;
  tape[77 + 16] = 0x66;
  tape[77 + 17] = 0x77;
  const auto program = read_ordos_program(tape);
  CHECK(program.load == 0x3000);
  CHECK(program.data == std::vector<std::uint8_t>{0x66, 0x77});
}

TEST_CASE("ORDOS: empty and uniform files are refused", "[ordos][damage]") {
  CHECK_THROWS_AS(read_ordos_program(std::vector<std::uint8_t>{}), std::runtime_error);
  CHECK_THROWS_AS(read_ordos_program(std::vector<std::uint8_t>(300, 0x00)), std::runtime_error);
  CHECK_THROWS_AS(read_ordos_program(std::vector<std::uint8_t>(300, 0xFF)), std::runtime_error);
}

} // namespace vitrine::devices
