// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/iq151_tape/iq151_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

using namespace vitrine::devices;

namespace {

std::vector<std::uint8_t> bytes_of(std::string_view text) { return {text.begin(), text.end()}; }

} // namespace

TEST_CASE("IQ 151 texts become a recording", "[iq151_tape]") {
  const auto tape = read_iq151_text(bytes_of("A\r\n"), "a.txt");
  REQUIRE(tape.size() == 1);
  // the leader, two characters of nine bits, a line's pause and the end's: each bit is a whole wave
  constexpr std::size_t kBits = 2000 + 2 * 9 + 660 + 660;
  CHECK(tape[0].periods.size() == 2 * kBits);
  // a BASIC program is ended as MSAVE ends one, unless it is already
  const auto program = read_iq151_text(bytes_of("1 END\r\n"), "b.bas");
  CHECK(program[0].periods.size() == 2 * (2000 + 6 * 9 + 660 + 2 * 9 + 660));
  const auto ended = read_iq151_text(bytes_of("1 END\r\n\x1B\r\n"), "b.bas");
  CHECK(ended[0].periods.size() == 2 * (2000 + 6 * 9 + 660 + 2 * 9 + 660 + 660));
  CHECK_THROWS_AS(read_iq151_text(std::vector<std::uint8_t>{0x80, 0x41}, "b"), TapeFormatError);
  CHECK_THROWS_AS(read_iq151_text({}, "c"), TapeFormatError);
}

TEST_CASE("IQ 151 machine code is read out of its text", "[iq151_tape]") {
  const auto code = read_iq151_code(bytes_of(":02100000AABB89\r:01100400CC1F\r\r:00100001EF\r~\r"));
  REQUIRE(code.has_value());
  CHECK(code->start == 0x1000);
  CHECK(code->entry == 0x1000);
  CHECK(code->bytes == std::vector<std::uint8_t>{0xAA, 0xBB, 0, 0, 0xCC});
  CHECK_FALSE(read_iq151_code(bytes_of(":02100000AABB00\r:00100001EF\r")).has_value()); // a wrong sum
  CHECK_FALSE(read_iq151_code(bytes_of("10 PRINT 1\r")).has_value());
}

TEST_CASE("IQ 151 text periods encode a character at the inverse bit clock", "[iq151_tape]") {
  const auto tape = read_iq151_text(bytes_of("A"), "a.txt");
  REQUIRE(tape.size() == 1);
  REQUIRE(tape[0].periods.size() > 4000);
  CHECK(tape[0].periods[0] == 1750);
  CHECK(tape[0].levels[0] == 1);
  CHECK(tape[0].levels[1] == 0);

  // After 2000 idle bits, character A starts with a start bit. For 0x41, the first data bit is high.
  CHECK(tape[0].levels[4000] == 0);
  CHECK(tape[0].levels[4001] == 1);
  CHECK(tape[0].levels[4002] == 1);
  CHECK(tape[0].levels[4003] == 0);
}

TEST_CASE("IQ 151 CRLF makes one line return and one half-second pause", "[iq151_tape]") {
  const auto tape = read_iq151_text(bytes_of("A\r\nB"), "lines.txt");
  REQUIRE(tape.size() == 1);
  // Leader 2000 bits, A and its CR 18, the first line pause 660, B and its CR 18, the second line pause 660,
  // and the final idle 660.
  constexpr std::size_t kBits = 2000 + 18 + 660 + 18 + 660 + 660;
  CHECK(tape[0].periods.size() == 2 * kBits);
  CHECK(tape[0].pause_ms == 1000);
}

TEST_CASE("IQ 151 BASIC text appends the MSAVE end marker once", "[iq151_tape]") {
  const auto program = read_iq151_text(bytes_of("1 END\r\n"), "b.bas");
  const auto escaped = read_iq151_text(bytes_of("1 END\r\n\x1B\r\n"), "b.bas");
  REQUIRE(program.size() == 1);
  REQUIRE(escaped.size() == 1);

  // 1 END and CR make 6 characters; ESC CR make 2 more. The first case pauses after CR, ESC, and at the end.
  constexpr std::size_t kBits = 2000 + 6 * 9 + 660 + 2 * 9 + 660;
  CHECK(program[0].periods.size() == 2 * kBits);

  // An existing escape already marks the end, so the CRLF form has one extra line and its pauses.
  constexpr std::size_t kEscapedBits = 2000 + 6 * 9 + 660 + 2 * 9 + 660 + 660;
  CHECK(escaped[0].periods.size() == 2 * kEscapedBits);
}

TEST_CASE("IQ 151 Intel hex rejects a short record and ignores records after EOF", "[iq151_tape]") {
  CHECK_FALSE(read_iq151_code(bytes_of(":02100000AABB\r:00100001EF\r")).has_value());
  const auto code = read_iq151_code(bytes_of(":02100000AABB89\r:00100001EF\r:02110000CCDD79\r"));
  REQUIRE(code.has_value());
  CHECK(code->entry == 0x1000);
  CHECK(code->bytes == std::vector<std::uint8_t>{0xaa, 0xbb});
}
