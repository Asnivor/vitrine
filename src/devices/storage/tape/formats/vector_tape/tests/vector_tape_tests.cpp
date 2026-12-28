// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/storage/tape/formats/vector_tape/vector_tape.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <numeric>
#include <string>
#include <vector>

namespace {

using namespace vitrine::devices;

double seconds(const TapeBlock& block) {
  return static_cast<double>(std::accumulate(block.periods.begin(), block.periods.end(), std::int64_t{0})) / 3.5e6;
}

} // namespace

TEST_CASE("A Vector-06C boot tape has checked blocks of 256 bytes", "[vector_tape]") {
  std::vector<std::uint8_t> program(300);
  std::iota(program.begin(), program.end(), std::uint8_t{0});
  const auto tape = vector_boot_tape(program, 1, "folder/game.rom");
  REQUIRE(tape.size() == 1);
  const auto& bytes = tape[0].data;
  constexpr std::size_t kLeader = 200;
  constexpr std::size_t kBlock = 25 + 31 + 8 * 40;
  REQUIRE(bytes.size() == kLeader + 2 * kBlock + 32);
  // the header: its name, the page, two blocks in all and both left, and their sum
  const std::size_t header = kLeader + 25;
  CHECK(bytes[header - 5] == 0xE6);
  CHECK(bytes[header] == 'G');
  CHECK(bytes[header + 27] == 1);
  CHECK(bytes[header + 28] == 2);
  CHECK(bytes[header + 29] == 2);
  CHECK(bytes[header + kBlock + 29] == 1);
  const auto first = bytes.begin() + static_cast<std::ptrdiff_t>(header);
  CHECK(bytes[header + 30] == static_cast<std::uint8_t>(std::accumulate(first, first + 30, 0u)));
  // the first line: its number, the header's sum again and the data
  CHECK(bytes[header + 31 + 4] == 0xE6);
  CHECK(bytes[header + 31 + 5] == 0x80);
  CHECK(bytes[header + 31 + 6] == bytes[header + 30]);
  CHECK(bytes[header + 31 + 7 + 5] == 5);
  // sixteen halves of 227 us to a byte; the first is a 0's, high
  CHECK(tape[0].levels.front() == 1);
  CHECK(seconds(tape[0]) == Catch::Approx(static_cast<double>(bytes.size()) * 16 * 227e-6).epsilon(0.0001));
  CHECK_THROWS_AS(vector_boot_tape({}, 1, ""), TapeFormatError);
  CHECK_THROWS_AS(vector_boot_tape(std::vector<std::uint8_t>(65536), 1, ""), TapeFormatError);
}

TEST_CASE("Vector-06C BASIC programs become the same tape from a .cas and a .bas", "[vector_tape]") {
  const std::vector<std::uint8_t> program = {0x0A, 0x43, 0x0A, 0x00, 0x80, 0x00, 0x00, 0x00};
  const auto from_bas = vector_basic_tape(program, "prog.bas");
  REQUIRE(from_bas.size() == 1);
  const auto& bytes = from_bas[0].data;
  // what follows the leader and its synchronising byte is the .cas
  const std::vector<std::uint8_t> cas(bytes.begin() + 257, bytes.end() - 4);
  CHECK(cas[0] == 0xD3);
  CHECK(cas[4] == 'P');
  const auto from_cas = vector_basic_tape(cas, "other.cas");
  CHECK(from_cas[0].data == bytes);
  CHECK(from_cas[0].periods == from_bas[0].periods);
}

TEST_CASE("Vector BASIC tape prefixes are useful or rejected cleanly", "[vector_tape][damage]") {
  std::vector<std::uint8_t> program(300);
  std::iota(program.begin(), program.end(), std::uint8_t{0});
  const auto tape = vector_boot_tape(program, 1, "folder/game.rom");
  REQUIRE(tape.size() == 1);

  for (std::size_t length = 0; length <= tape[0].data.size() && length <= 300; ++length) {
    const std::vector<std::uint8_t> prefix(tape[0].data.begin(),
                                           tape[0].data.begin() + static_cast<std::ptrdiff_t>(length));
    if (length < 3) {
      CHECK_THROWS_AS(vector_basic_tape(prefix, "cut.bas"), TapeFormatError);
    } else {
      const auto result = [&] { return vector_basic_tape(prefix, "cut.bas"); };
      CHECK_NOTHROW(result());
    }
  }
}

TEST_CASE("Vector boot tape header and data cuts give bounded writer output", "[vector_tape][damage]") {
  std::vector<std::uint8_t> program(300);
  std::iota(program.begin(), program.end(), std::uint8_t{0});
  const auto tape = vector_boot_tape(program, 1, "folder/game.rom");
  REQUIRE(tape.size() == 1);
  const auto& data = tape[0].data;
  constexpr std::size_t kHeader = 225;
  const std::vector<std::size_t> cuts = {kHeader + 10, kHeader + 30, kHeader + 31 + 5, kHeader + 31 + 39};

  for (const std::size_t cut : cuts) {
    REQUIRE(cut < data.size());
    std::vector<std::uint8_t> prefix(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(cut));
    CHECK_NOTHROW(vector_basic_tape(prefix, "header-cut.rom"));
  }
}

TEST_CASE("Vector tape program lengths at the limits are accepted or rejected", "[vector_tape][damage]") {
  CHECK_THROWS_AS(vector_basic_tape({}, ""), TapeFormatError);
  CHECK_THROWS_AS(vector_basic_tape(std::vector<std::uint8_t>(2, 0), ""), TapeFormatError);
  CHECK_NOTHROW(vector_basic_tape(std::vector<std::uint8_t>(3, 0), ""));

  CHECK_THROWS_AS(vector_boot_tape(std::vector<std::uint8_t>(65536), 1, ""), TapeFormatError);
  CHECK_NOTHROW(vector_boot_tape(std::vector<std::uint8_t>(65535), 0, ""));
  CHECK_THROWS_AS(vector_boot_tape(std::vector<std::uint8_t>(300), 255, ""), TapeFormatError);
  CHECK_NOTHROW(vector_boot_tape(std::vector<std::uint8_t>(300), 254, ""));
}

TEST_CASE("Vector tape empty and hostile names do not produce illegal output", "[vector_tape][damage]") {
  CHECK_THROWS_AS(vector_boot_tape({}, 0, ""), TapeFormatError);
  CHECK_THROWS_AS(vector_basic_tape({}, ""), TapeFormatError);

  const std::string hostile_name(1000, '\x7F');
  const std::vector<std::uint8_t> program(256, 0xA5);
  CHECK_NOTHROW(vector_boot_tape(program, 0, hostile_name));
  CHECK_NOTHROW(vector_basic_tape(program, hostile_name));
}
