// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/saturn/sound_aside.h"

#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using vitrine::cores::saturn::SoundAside;
using vitrine::cores::saturn::SoundBoard;

std::vector<std::byte> state_of(SoundBoard& board) {
  std::vector<std::byte> state;
  auto archive = vitrine::emu::StateArchive::writer(state);
  board.sync_state(archive);
  return state;
}

// A 68000's program that counts at 2000h, and something for the voices to play
void fill(SoundBoard& board) {
  constexpr std::array<std::uint16_t, 4> kVectors = {0x0000, 0x1000, 0x0000, 0x0400};
  constexpr std::array<std::uint16_t, 5> kProgram = {0x5279, 0x0000, 0x2000, 0x60F8, 0x4E71}; // ADDQ.W #1,2000h; BRA
  for (std::uint32_t at = 0; at < kVectors.size(); ++at) {
    board.write_memory(at * 2, kVectors[at], 0xFFFF);
  }
  for (std::uint32_t at = 0; at < kProgram.size(); ++at) {
    board.write_memory(0x400 + at * 2, kProgram[at], 0xFFFF);
  }
  for (std::uint32_t at = 0x4000; at < 0x8000; at += 2) {
    board.write_memory(at, static_cast<std::uint16_t>(at * 40503U >> 3), 0xFFFF);
  }
}

} // namespace

TEST_CASE("Saturn: the sound board does the same on a thread of its own", "[saturn]") {
  SoundBoard here, there;
  for (SoundBoard* board : {&here, &there}) {
    board->power_on();
    fill(*board);
    board->chip().write(0x400, 0x000F, 0xFFFF); // as loud as it goes
    board->set_running(true);
    for (int slot = 0; slot < 100; ++slot) {
      board->step();
    }
    REQUIRE(board->chip().memory()[0x2001] != 0); // its program runs, until the DSP's made-up one may write over it
  }
  SoundAside aside(there);
  std::vector<SoundAside::Levels> expected, heard;
  std::uint32_t random = 1;
  const auto next = [&random](std::uint32_t most) { return (random = random * 1664525U + 1013904223U) >> 8 & (most - 1); };
  for (int round = 0; round < 20000; ++round) {
    for (std::uint32_t slots = next(64); slots > 0; --slots) {
      const bool sample = here.step();
      REQUIRE(aside.step() == sample);
      if (sample) {
        expected.push_back({here.chip().left(), here.chip().right()});
        const auto left = static_cast<std::int16_t>(next(0x10000)), right = static_cast<std::int16_t>(next(0x10000));
        here.chip().set_music(left, right);
        aside.set_music(left, right);
      }
    }
    const auto value = static_cast<std::uint16_t>(next(0x10000));
    if (const std::uint32_t what = next(8); what < 4) { // the voices' registers and those of the DSP
      const std::uint32_t at = (what == 0 ? 0x700 + next(0x800) % 0x500 : next(0x400)) & ~1U;
      here.chip().write(at, value, 0xFFFF);
      aside.write_chip(at, value, 0xFFFF);
    } else if (what < 6) {
      const std::uint32_t at = 0x4000 + (next(0x4000) & ~1U);
      here.write_memory(at, value, 0xFF00);
      aside.write_memory(at, value, 0xFF00);
    }
    if (next(32) == 0) {
      aside.settle([&heard](const SoundAside::Levels& levels) { heard.push_back(levels); });
      REQUIRE(there.chip().slot() == here.chip().slot());
      REQUIRE((heard == expected));
    }
  }
  aside.settle([&heard](const SoundAside::Levels& levels) { heard.push_back(levels); });
  CHECK((heard == expected));
  CHECK(std::ranges::any_of(heard, [](const SoundAside::Levels& levels) { return levels[0] != 0 && levels[1] != 0; }));
  CHECK((state_of(here) == state_of(there)));
}
