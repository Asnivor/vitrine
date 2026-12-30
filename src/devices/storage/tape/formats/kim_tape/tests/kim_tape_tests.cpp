// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/kim_tape/kim_tape.h"

#include <catch2/catch_test_macros.hpp>

#include <numeric>

using namespace vitrine::devices;

TEST_CASE("KIM-1 tape file: its header and its signal", "[kim_tape]") {
  const std::vector<std::uint8_t> file = {'K', 'I', 'M', '1', 0x00, 0x02, 0x03, 0x00, 0xA1, 0x11, 0x22, 0x33};
  REQUIRE(is_kim_tape(file));
  const KimTape tape = read_kim_file(file);
  CHECK(tape.address == 0x0200);
  CHECK(tape.id == 0xA1);
  CHECK(tape.data == std::vector<std::uint8_t>{0x11, 0x22, 0x33});

  const auto blocks = read_kim_tape(file);
  REQUIRE(blocks.size() == 1);
  // 100 synchronisation characters, *, two digits each for the number, the address, the bytes and the sum, / and two
  // ends
  constexpr int kCharacters = 100 + 1 + 2 + 4 + 6 + 1 + 4 + 2;
  const auto length = std::accumulate(blocks[0].periods.begin(), blocks[0].periods.end(), std::int64_t{0});
  CHECK(length == std::int64_t{kCharacters} * 8 * 3 * 2484 * 7 / 2);
  // The first bit of 16h is a 0: eighteen short halves twice, then twelve long ones.
  CHECK(blocks[0].periods[0] == 483);
  CHECK(blocks[0].periods[35] == 483);
  CHECK(blocks[0].periods[36] == 724);

  CHECK_THROWS_AS(read_kim_file(std::vector<std::uint8_t>{'K', 'I', 'M'}), TapeFormatError);
}

TEST_CASE("KIM-1 tape rejects every cut before the header is complete", "[kim_tape][damage]") {
  std::vector<std::uint8_t> file(300, 0);
  file[0] = 'K';
  file[1] = 'I';
  file[2] = 'M';
  file[3] = '1';
  file[4] = 0x34;
  file[5] = 0x12;
  file[6] = 0x2C;
  file[7] = 0x01;
  file[8] = 0xA1;
  for (std::size_t i = 9; i < file.size(); ++i) {
    file[i] = static_cast<std::uint8_t>(i & 0xFF);
  }

  for (std::size_t length = 0; length <= file.size(); ++length) {
    std::vector<std::uint8_t> prefix(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(length));
    if (length <= 9) {
      CHECK_FALSE(is_kim_tape(prefix));
      CHECK_THROWS_AS(read_kim_file(prefix), TapeFormatError);
    } else {
      CHECK(is_kim_tape(prefix));
      CHECK_NOTHROW(read_kim_file(prefix));
    }
  }

  const auto tape = read_kim_file(file);
  CHECK(tape.address == 0x1234);
  CHECK(tape.id == 0xA1);
  CHECK(tape.data.size() == 291);
}

TEST_CASE("KIM-1 tape rejects empty, FF and zero-only files", "[kim_tape][damage]") {
  CHECK_FALSE(is_kim_tape({}));
  CHECK_THROWS_AS(read_kim_file({}), TapeFormatError);

  const std::vector<std::uint8_t> ff(300, 0xFF);
  CHECK_FALSE(is_kim_tape(ff));
  CHECK_THROWS_AS(read_kim_file(ff), TapeFormatError);

  const std::vector<std::uint8_t> zeroes(300, 0);
  CHECK_FALSE(is_kim_tape(zeroes));
  CHECK_THROWS_AS(read_kim_file(zeroes), TapeFormatError);
}

TEST_CASE("KIM-1 tape address and length fields stop at 16-bit limits", "[kim_tape][damage]") {
  std::vector<std::uint8_t> file = {'K', 'I', 'M', '1', 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x11, 0x22, 0x33};
  const auto maximum = read_kim_file(file);
  CHECK(maximum.address == 0xFFFF);
  CHECK(maximum.id == 0xFF);
  CHECK(maximum.data == std::vector<std::uint8_t>{0x11, 0x22, 0x33});

  file[6] = 0;
  file[7] = 0;
  file.resize(12);
  const auto zero_length = read_kim_file(file);
  CHECK(zero_length.address == 0xFFFF);
  CHECK(zero_length.id == 0xFF);
  CHECK(zero_length.data.empty());
}

TEST_CASE("KIM-1 tape cuts in the middle of address and length fields", "[kim_tape][damage]") {
  const std::vector<std::uint8_t> file = {'K', 'I', 'M', '1', 0x34, 0x12, 0x03, 0x00, 0xA1, 0x10};
  for (std::size_t length = 4; length < file.size(); ++length) {
    std::vector<std::uint8_t> prefix(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(length));
    if (length <= 9) {
      CHECK_THROWS_AS(read_kim_file(prefix), TapeFormatError);
    }
  }
  CHECK(read_kim_file(file).address == 0x1234);
  CHECK(read_kim_file(file).data == std::vector<std::uint8_t>{0x10});
}

TEST_CASE("KIM-1 tape emits one bounded block for hostile maximum fields", "[kim_tape][damage]") {
  KimTape tape;
  tape.address = 0xFFFF;
  tape.id = 0xFF;
  tape.data.assign(300, 0xEE);
  const auto block = kim_tape_block(tape);
  CHECK(block.data.size() == 300);
  CHECK(block.periods.size() == block.levels.size());
  CHECK_FALSE(block.periods.empty());
}
