// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/pc_tape/pc_tape.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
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

TEST_CASE("Every PC cassette period prefix is handled at every byte pair", "[tape][pc_tape][damage]") {
  for (const bool extra_half : {false, true}) {
    std::vector<TapeBlock> tape = tape_of("Game    ", 0x80, extra_half);
    REQUIRE(tape.size() == 1);
    const std::size_t period_count = tape.front().periods.size();
    for (std::size_t length = 0; length <= period_count; ++length) {
      auto cut = tape;
      cut.front().periods.resize(length);
      cut.front().levels.clear();
      CHECK_NOTHROW(decode_pc_tape(cut));
    }
  }
}

TEST_CASE("PC cassette empty zero and FF period streams have no file", "[tape][pc_tape][damage]") {
  CHECK_FALSE(decode_pc_tape({}).has_value());

  TapeBlock zero;
  zero.periods.assign(20'000, 0);
  CHECK_FALSE(decode_pc_tape({zero}).has_value());

  TapeBlock ff;
  ff.periods.assign(20'000, 1750);
  ff.initial_level = true;
  CHECK_FALSE(decode_pc_tape({ff}).has_value());
}

TEST_CASE("PC cassette wrong sync and header mark return no file", "[tape][pc_tape][damage]") {
  std::vector<TapeBlock> wrong_sync = tape_of("Game    ", 0x80, false);
  REQUIRE(wrong_sync.front().periods.size() > 4098 + 16);
  for (std::size_t at = 4098; at < 4114; ++at) {
    wrong_sync.front().periods[at] = 1750;
  }

  std::vector<TapeBlock> wrong_mark = tape_of("Game    ", 0x80, false);
  REQUIRE(wrong_mark.front().periods.size() > 4114 + 16);
  for (std::size_t at = 4114; at < 4130; ++at) {
    wrong_mark.front().periods[at] = 875;
  }

  CHECK_FALSE(decode_pc_tape(wrong_sync).has_value());
  CHECK_FALSE(decode_pc_tape(wrong_mark).has_value());
}

TEST_CASE("PC cassette negative zero and integer extreme periods are ignored safely", "[tape][pc_tape][damage]") {
  TapeBlock block;
  block.periods = {0, -1, std::numeric_limits<int>::min(), std::numeric_limits<int>::max(), 1750, 875};
  block.initial_level = false;
  CHECK_FALSE(decode_pc_tape({block}).has_value());
}
