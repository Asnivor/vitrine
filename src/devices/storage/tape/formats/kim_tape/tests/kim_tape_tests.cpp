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
