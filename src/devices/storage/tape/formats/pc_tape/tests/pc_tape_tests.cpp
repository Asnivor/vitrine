// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/pc_tape/pc_tape.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string_view>
#include <vector>

using namespace vitrine::devices;

namespace {

std::vector<TapeBlock> tape_of(std::string_view name, std::uint8_t kind, bool extra_half) {
  TapeBlock block;
  if (extra_half) {
    block.periods.push_back(5000);
  }
  const auto put = [&](int value, int bits) {
    for (int bit = bits - 1; bit >= 0; --bit) {
      const int half = (value >> bit & 1) != 0 ? 1750 : 875;
      block.periods.push_back(half);
      block.periods.push_back(half);
    }
  };
  for (int byte = 0; byte < 256; ++byte) {
    put(0xFF, 8);
  }
  put(0, 1);
  put(0x16, 8);
  put(0xA5, 8);
  for (const char letter : name) {
    put(letter, 8);
  }
  put(kind, 8);
  put(0, 32);
  return {block};
}

} // namespace

TEST_CASE("PC cassette: a file's name and kind are read from its header", "[tape][pc_tape]") {
  for (const bool extra_half : {false, true}) {
    const auto game = decode_pc_tape(tape_of("Game    ", 0x01, extra_half));
    REQUIRE(game.has_value());
    CHECK(game->name == "Game");
    CHECK_FALSE(game->is_basic());
    const auto program = decode_pc_tape(tape_of("PROGRAM1", 0x80, extra_half));
    REQUIRE(program.has_value());
    CHECK(program->name == "PROGRAM1");
    CHECK(program->is_basic());
  }
}

TEST_CASE("PC cassette: another signal has no file", "[tape][pc_tape]") {
  CHECK_FALSE(decode_pc_tape({}).has_value());
  TapeBlock block;
  block.periods.assign(20000, 1750);
  CHECK_FALSE(decode_pc_tape({block}).has_value());
}
