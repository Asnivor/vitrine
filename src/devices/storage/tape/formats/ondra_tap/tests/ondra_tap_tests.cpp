// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/ondra_tap/ondra_tap.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <exception>
#include <span>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

// A piece of `size` bytes at &4600, and the start there.
std::vector<std::uint8_t> program(std::size_t size) {
  std::vector<std::uint8_t> file = {1, 0x00, 0x46, static_cast<std::uint8_t>(size),
                                    static_cast<std::uint8_t>(size >> 8)};
  for (std::size_t index = 0; index < size; ++index) {
    file.push_back(static_cast<std::uint8_t>(index * 7));
  }
  file.insert(file.end(), {2, 0x00, 0x46});
  return file;
}

} // namespace

TEST_CASE("Ondra programs become a tape's blocks and are read back", "[ondra_tap]") {
  const auto file = program(1500);
  const auto read = read_ondra_program(file);
  REQUIRE(read.has_value());
  REQUIRE(read->pieces.size() == 1);
  CHECK(read->pieces[0].address == 0x4600);
  CHECK(read->pieces[0].bytes.size() == 1500);
  CHECK(read->entry == 0x4600);

  const auto tap = ondra_tap_of_program(file, "my game (1990).bin");
  CHECK(tap.size() == file.size() + 2 * (25 + 2));
  CHECK(std::string(tap.begin() + 17, tap.begin() + 20) == "  1");
  const auto files = read_ondra_tap_files(tap);
  REQUIRE(files.has_value());
  REQUIRE(files->size() == 1);
  CHECK(files->front().name == "MYGAME19.K");
  CHECK(files->front().complete);
  CHECK(files->front().bytes == file);
}

TEST_CASE("Ondra files are known by their first bytes", "[ondra_tap]") {
  constexpr std::size_t kStart = 100;
  const auto file = program(1500);
  const auto start = std::span(file).first(kStart);
  CHECK(begins_as_ondra_program(file, file.size()));
  CHECK(begins_as_ondra_program(start, file.size()));
  CHECK_FALSE(begins_as_ondra_program(start, file.size() + 1));
  const auto tap = ondra_tap_of_program(file, "game.bin");
  CHECK(begins_as_ondra_tap(std::span(tap).first(kStart)));
  CHECK_FALSE(begins_as_ondra_tap(start));
}

TEST_CASE("Ondra tapes become a signal", "[ondra_tap]") {
  const auto file = program(100);
  const auto tape = read_ondra_tap(file, "a.bin");
  REQUIRE(tape.size() == 1);
  // the gap, two leaders of 1608 bits, 26 bytes of header, 1 + 108 + 2 of data, two trailers: nine bits to a byte
  constexpr std::size_t kBits = 800 + 2 * 1608 + 9 * (26 + 111) + 2 * 16;
  CHECK(tape[0].periods.size() == 2 * kBits);
}

TEST_CASE("Ondra tapes with a mistake are refused", "[ondra_tap]") {
  auto tap = ondra_tap_of_program(program(100), "a.bin");
  tap[40] ^= 1;
  CHECK_FALSE(read_ondra_tap_files(tap).has_value());
  CHECK_THROWS_AS(read_ondra_tap(tap, "a.tap"), TapeFormatError);
  CHECK_FALSE(read_ondra_program(std::vector<std::uint8_t>{2, 0, 0}).has_value());
  CHECK_FALSE(read_ondra_program(std::vector<std::uint8_t>{1, 0, 0, 9, 0, 1}).has_value());
  CHECK_THROWS_AS(read_ondra_tap({}, "a.tap"), TapeFormatError);
}

namespace vitrine::devices {

TEST_CASE("Ondra tapes reject empty and uniform damaged input", "[ondra_tap][damage]") {
  CHECK_FALSE(read_ondra_tap_files({}).has_value());
  CHECK_FALSE(read_ondra_program({}).has_value());
  CHECK_THROWS_AS(read_ondra_tap({}, "bad.bin"), TapeFormatError);
  CHECK_FALSE(read_ondra_tap_files(std::vector<std::uint8_t>(300, 0)).has_value());
  CHECK_FALSE(read_ondra_tap_files(std::vector<std::uint8_t>(300, 0xFF)).has_value());
}

TEST_CASE("Ondra tape tolerates cuts after every leading byte", "[ondra_tap][damage]") {
  const auto tap = ondra_tap_of_program(program(150), "cut.bin");
  for (std::size_t length = 0; length <= 300 && length <= tap.size(); ++length) {
    try {
      const auto blocks = read_ondra_tap(std::span<const std::uint8_t>(tap).first(length), "cut.bin");
      CHECK(blocks.empty() == false);
    } catch (const TapeFormatError&) {
    } catch (const std::exception&) {
      FAIL_CHECK("Ondra cut data threw an exception outside TapeFormatError");
    } catch (...) {
      FAIL_CHECK("Ondra cut data threw a non-standard exception");
    }
  }
}

TEST_CASE("Ondra tapes reject cuts in the header and block data", "[ondra_tap][damage]") {
  const auto tap = ondra_tap_of_program(program(150), "cut.bin");
  for (std::size_t length = 1; length < 25; ++length) {
    CHECK_FALSE(read_ondra_tap_files(std::span<const std::uint8_t>(tap).first(length)).has_value());
  }
  for (std::size_t length = 26; length < 40; ++length) {
    CHECK_THROWS_AS(read_ondra_tap(std::span<const std::uint8_t>(tap).first(length), "cut.bin"), TapeFormatError);
  }
  CHECK_FALSE(begins_as_ondra_tap(std::span<const std::uint8_t>(tap).first(24)));
}

TEST_CASE("Ondra TAP block lengths at zero and 65535 are refused", "[ondra_tap][damage]") {
  auto tap = ondra_tap_of_program(program(100), "size.bin");
  tap[21] = 0;
  tap[22] = 0;
  CHECK_FALSE(read_ondra_tap_files(tap).has_value());
  CHECK_THROWS_AS(read_ondra_tap(tap, "size.tap"), TapeFormatError);

  tap = ondra_tap_of_program(program(100), "size.bin");
  tap[21] = 0xFF;
  tap[22] = 0xFF;
  CHECK_FALSE(read_ondra_tap_files(tap).has_value());
  CHECK_THROWS_AS(read_ondra_tap(tap, "size.tap"), TapeFormatError);
}

} // namespace vitrine::devices
