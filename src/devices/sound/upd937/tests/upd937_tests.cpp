// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/upd937/upd937.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <vector>

using vitrine::devices::Upd937;

namespace {

constexpr int kClock = 16'000'000;
constexpr std::uint16_t kOn = 0x10, kMidi = 0x20;

// One instrument, whose sample goes up and down at once and ends when its key is let go
std::vector<std::uint8_t> make_rom() {
  std::vector<std::uint8_t> rom(Upd937::kRomSize);
  const auto put = [&rom](std::size_t place, std::initializer_list<int> bytes) {
    for (const int byte : bytes) {
      rom[place++] = static_cast<std::uint8_t>(byte);
    }
  };
  put(0, {0x00, 0x04, 0x80, 0x04, 0x00, 0x05, 0x80, 0x05}); // the tables, in steps of 32
  for (std::size_t index = 0; index < 256; ++index) {
    put(0x1400 + index * 2, {0, static_cast<int>(index)});
  }
  for (std::size_t place = 0x1600; place < 0x2200; place += 2) {
    put(place, {0x00, 0x04}); // a value for 32 samples
  }
  put(0xA000, {0x7F, 0xFF, 0x80, 0xFF});        // the volume: up at once, stays
  put(0xA020, {0xFF, 0x00});                    // and down
  put(0xB000, {60, 0, 0, 1, 1, 0, 1, 0, 0, 1}); // the sample: its key, start, end and loop
  put(0x20000, {0x00, 0xE0, 0x00, 0x20});       // high, low
  return rom;
}

struct Chip {
  Chip() { chip.reset(0); }
  // The loudest sample of so many hundredths of a second
  int loudest(int hundredths) {
    now += std::int64_t{kClock} / 100 * hundredths;
    int most = 0;
    chip.run_to(now, [&most](std::int64_t /*time*/, int left, int right) {
      most = std::max({most, std::abs(left), std::abs(right)});
    });
    return most;
  }
  void hear(std::initializer_list<int> bytes) {
    for (const int byte : bytes) {
      chip.receive(static_cast<std::uint8_t>(byte));
    }
  }
  std::vector<std::uint8_t> rom = make_rom();
  Upd937 chip{rom, kClock};
  std::int64_t now = 0;
};

} // namespace

TEST_CASE("uPD937: silent until its panel has been used, then a key sounds until it is let go", "[upd937]") {
  Chip board;
  board.hear({0x90, 60, 100});
  CHECK(board.loudest(10) == 0);
  board.chip.set_panel(kOn, board.now); // too short to be seen
  CHECK(board.loudest(1) == 0);
  board.chip.set_panel(0, board.now);
  CHECK(board.loudest(10) == 0);
  board.hear({0x90, 60, 100});
  CHECK(board.loudest(10) == 0);

  for (const std::uint16_t key : {kOn, kMidi}) {
    board.chip.set_panel(key, board.now);
    CHECK(board.loudest(10) == 0);
    board.chip.set_panel(0, board.now);
    CHECK(board.loudest(10) == 0);
  }
  board.hear({0x90, 60, 100});
  CHECK(board.loudest(10) > 1000);
  board.hear({62, 100, 62, 0}); // more notes of the same kind, the second one's end
  CHECK(board.loudest(10) > 1000);
  board.hear({0x80, 60, 0});
  board.loudest(10);
  CHECK(board.loudest(10) < 4);
}
