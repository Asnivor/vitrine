// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/a5105_tape/a5105_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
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
