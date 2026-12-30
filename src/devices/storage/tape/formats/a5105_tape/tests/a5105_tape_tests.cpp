// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/a5105_tape/a5105_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

// 10 PRINT, 20 END, as SAVE writes them, with a disk's padding.
std::vector<std::uint8_t> program() {
  std::vector<std::uint8_t> file = {0xFF, 0x07, 0x80, 0x0A, 0x00, 0x91, 0x00, 0x0D, 0x80, 0x14, 0x00, 0x81, 0x00, 0x00, 0x00};
  file.resize(128, 0x1A);
  return file;
}

} // namespace

TEST_CASE("A 5105 program file ends where its lines do", "[a5105_tape]") {
  auto file = program();
  CHECK(a5105_program_length(file) == 14);
  file[1] = 0x08; // the first line's end isn't there
  CHECK_FALSE(a5105_program_length(file));
  CHECK_FALSE(a5105_program_length(std::vector<std::uint8_t>(64, 0xFF)));
  CHECK_FALSE(a5105_program_length({}));
}

TEST_CASE("A 5105 program file becomes CSAVE's recording", "[a5105_tape]") {
  const auto blocks = read_a5105_tape(program(), "games/hanoi.bas");
  REQUIRE(blocks.size() == 2);
  REQUIRE(blocks[0].data.size() >= 16);
  CHECK(blocks[0].data[0] == 0xD3);
  CHECK(blocks[0].data[9] == 0xD3);
  CHECK(std::string(blocks[0].data.begin() + 10, blocks[0].data.begin() + 16) == "HANOI ");
  CHECK(blocks[1].data.size() == 14 + 7);
  CHECK(blocks[1].data[0] == 0x07);
  CHECK_THROWS_AS(read_a5105_tape(std::vector<std::uint8_t>(100, 1), "x.bas"), TapeFormatError);
}

TEST_CASE("A 5105 program file cut at every prefix", "[a5105_tape][damage]") {
  const auto file = program();
  for (std::size_t length = 0; length <= file.size(); ++length) {
    const auto cut = std::span<const std::uint8_t>(file.data(), length);
    const auto decoded = a5105_program_length(cut);
    if (length < 15) {
      CHECK_FALSE(decoded);
    } else {
      REQUIRE(decoded);
      CHECK(*decoded == 14);
    }
  }
}

TEST_CASE("A 5105 program line addresses and bytes are hostile", "[a5105_tape][damage]") {
  CHECK_FALSE(a5105_program_length(std::vector<std::uint8_t>{0xFF, 0xFF, 0xFF, 0x00}));
  CHECK_FALSE(a5105_program_length(std::vector<std::uint8_t>{0xFF, 0x00, 0x00}));
  CHECK_FALSE(a5105_program_length(std::vector<std::uint8_t>{0xFF, 0x01, 0x80, 0x00}));

  std::vector<std::uint8_t> largest = {0xFF, 0xFF, 0xFF};
  CHECK_THROWS_AS(read_a5105_tape(largest, "largest.bas"), TapeFormatError);
  largest.push_back(0xFF);
  CHECK_THROWS_AS(read_a5105_tape(largest, "largest.bas"), TapeFormatError);
}

TEST_CASE("A 5105 CAS cut through its headers and blocks", "[a5105_tape][damage]") {
  constexpr std::uint8_t kMarker[] = {0x1F, 0xA6, 0xDE, 0xBA, 0xCC, 0x13, 0x7D, 0x74};
  std::vector<std::uint8_t> cas(kMarker, kMarker + 8);
  cas.insert(cas.end(), 16, 0xD3);
  cas.insert(cas.end(), kMarker, kMarker + 8);
  cas.insert(cas.end(), 32, 0x00);

  for (std::size_t length = 0; length <= cas.size(); ++length) {
    try {
      const auto blocks = read_a5105_tape(std::span<const std::uint8_t>(cas.data(), length), "cut.cas");
      CHECK(blocks.size() <= cas.size());
    } catch (const TapeFormatError&) {
      // A cut header or block is refused by the CAS reader.
    } catch (...) {
      FAIL("A cut A 5105 CAS threw an exception outside TapeFormatError");
    }
  }
}

TEST_CASE("A 5105 recording tolerates extreme names and uniform bytes", "[a5105_tape][damage]") {
  const auto file = program();
  const std::string name(static_cast<std::size_t>(std::numeric_limits<std::uint16_t>::max()), 'A');
  const auto blocks = read_a5105_tape(file, name);
  REQUIRE_FALSE(blocks.empty());
  CHECK(blocks[0].data.size() <= 65535);

  CHECK_FALSE(a5105_program_length(std::vector<std::uint8_t>(256, 0x00)));
  CHECK_FALSE(a5105_program_length(std::vector<std::uint8_t>(256, 0xFF)));
  CHECK_THROWS_AS(read_a5105_tape(std::vector<std::uint8_t>(256, 0x00), "zero.bas"), TapeFormatError);
  CHECK_THROWS_AS(read_a5105_tape(std::vector<std::uint8_t>(256, 0xFF), "ff.bas"), TapeFormatError);
  CHECK_FALSE(a5105_program_length({}));
  CHECK_THROWS_AS(read_a5105_tape({}, "empty.bas"), TapeFormatError);
}
