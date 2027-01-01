// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/saturn_vdp1/vdp1.h"

#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <vector>

using vitrine::devices::SaturnVdp1;

namespace {

void put(SaturnVdp1& chip, std::uint32_t at, std::initializer_list<std::uint16_t> words) {
  for (const std::uint16_t word : words) {
    chip.write_memory(at, word, 0xFFFF);
    at += 2;
  }
}

} // namespace

TEST_CASE("Saturn's VDP1: draws a polygon from its list", "[saturn_vdp1]") {
  const auto chip = std::make_unique<SaturnVdp1>();
  chip->power_on();
  put(*chip, 0x00, {9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 319, 223});               // the screen's size
  put(*chip, 0x20, {10, 0, 0, 0, 0, 0, 100, 50});                           // the middle
  put(*chip, 0x40, {4, 0, 0xC0, 0x801F, 0, 0, 0, 0, 20, 0, 20, 10, 0, 10}); // a rectangle of red
  put(*chip, 0x60, {0x8000});
  chip->write(4, 1);
  CHECK(chip->drawing());
  for (int round = 0; round < 1000 && chip->drawing(); ++round) {
    chip->run(100);
  }
  CHECK(chip->take_end());
  CHECK_FALSE(chip->take_end());
  const auto dot = [&](std::uint32_t x, std::uint32_t y) { return chip->read_frame(y * 1024 + x * 2); };
  CHECK(dot(100, 50) == 0x801F);
  CHECK(dot(110, 55) == 0x801F);
  CHECK(dot(120, 60) == 0x801F);
  CHECK(dot(99, 50) == 0);
  CHECK(dot(121, 55) == 0);
  CHECK(dot(110, 61) == 0);
}

TEST_CASE("Saturn's VDP1: lines that lie in the picture as a whole are drawn like all others", "[saturn_vdp1]") {
  // Drawn outside a window far from the shape, every dot is looked at by itself; without the window none is.
  constexpr std::uint16_t kOutsideWindow = 0x0600, kShaded = 4;
  const auto draw = [](std::uint16_t frame, std::uint16_t change, std::uint16_t command, std::uint16_t mode) {
    const auto chip = std::make_unique<SaturnVdp1>();
    chip->power_on();
    chip->write(0, frame);
    chip->write(2, change);
    put(*chip, 0x00, {9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 319, 223});
    put(*chip, 0x20, {8, 0, 0, 0, 0, 0, 300, 200, 0, 0, 310, 210});
    put(*chip, 0x40, {10, 0, 0, 0, 0, 0, 100, 50});
    put(*chip, 0x60, {command, 0, mode, 0x8210, 0x100, 0x0820, 0, 0, 90, 13, 71, 80, 10, 61, 0x80});
    put(*chip, 0x80, {0x8000});
    put(*chip, 0x400, {0x8010, 0xC210, 0x801F, 0xFC00});
    for (unsigned at = 0; at < 0x800; at += 2) {
      chip->write_memory(0x800 + at, static_cast<std::uint16_t>(at * 0x1357 | 0x1111), 0xFFFF);
    }
    chip->write(4, 1);
    int rounds = 0;
    for (; rounds < 10000 && chip->drawing(); ++rounds) {
      chip->run(10);
    }
    std::vector<std::uint16_t> dots{static_cast<std::uint16_t>(rounds)};
    for (std::uint32_t at = 0; at < 0x40000; at += 2) {
      dots.push_back(chip->read_frame(at));
    }
    return dots;
  };
  for (const std::uint16_t frame : {0, 1, 3}) {
    for (const std::uint16_t change : {0, 8, 12}) {
      for (const std::uint16_t command : {2, 4, 5}) { // a sprite, a polygon, an outline
        for (const std::uint16_t mode : {0x00C0, 0x00C0 | kShaded}) {
          CAPTURE(frame, change, command, mode);
          const auto quick = draw(frame, change, command, mode);
          const bool same = quick == draw(frame, change, command, static_cast<std::uint16_t>(mode | kOutsideWindow));
          CHECK(same);
          CHECK(std::ranges::count_if(quick, [](std::uint16_t dot) { return dot != 0; }) > 100);
        }
      }
    }
  }
}

TEST_CASE("Saturn's VDP1: how long a list takes", "[saturn_vdp1]") {
  const auto clocks = [](std::uint16_t mode, std::uint16_t left, int held = 0) {
    const auto chip = std::make_unique<SaturnVdp1>();
    chip->power_on();
    put(*chip, 0x00, {9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 319, 223});
    put(*chip, 0x20, {10, 0, 0, 0, 0, 0, left, 50});
    put(*chip, 0x40, {4, 0, mode, 0x801F, 0, 0, 0, 0, 20, 0, 20, 10, 0, 10});
    put(*chip, 0x60, {0x8000});
    chip->write(4, 1);
    int taken = 0;
    for (; chip->drawing(); ++taken) {
      chip->run(1);
      if (taken == 100) {
        chip->hold(held);
      }
    }
    chip->hold(held); // which is nothing to it now
    return taken;
  };
  // The last command begins once all before it are done: three of them, and 11 lines of 21 dots.
  constexpr int kBefore = 3 * 16 + 1, kLines = 11 * 12, kDots = 11 * 21;
  CHECK(clocks(0xC0, 100) == kBefore + kLines + kDots + kDots * 48 / 256);
  CHECK(clocks(0xC1, 100) == kBefore + kLines + kDots * 6 + kDots * 6 * 48 / 256); // reads what is there
  CHECK(clocks(0xC0, 400) == kBefore + kLines + 11);                               // off the screen
  CHECK(clocks(0xC0, 100, 25) == clocks(0xC0, 100) + 25);                          // a processor had the memory
}

TEST_CASE("Saturn's VDP1: clears as much as the blank lines have time for", "[saturn_vdp1]") {
  const auto chip = std::make_unique<SaturnVdp1>();
  chip->power_on();
  constexpr SaturnVdp1::Screen kScreen{.wide = false, .double_density = false, .lines = 224};
  constexpr int kBlank = 38 * 1708; // an American television's, between pictures of 224 lines
  for (std::uint32_t at = 0; at < 0x40000; at += 2) {
    chip->write_frame(at, 0x1111, 0xFFFF);
  }
  chip->write(0x0A, 40 << 9 | 223); // all of 320 by 224 dots
  chip->write(0, 8);                // in the blank lines
  chip->write(2, 3);                // the buffers change places
  chip->end_blank(kScreen, kBlank);
  chip->write(2, 2);
  chip->begin_blank();
  chip->end_blank(kScreen, kBlank);
  const auto dot = [&](std::size_t x, std::size_t y) { return chip->shown()[y * 1024 + x * 2]; };
  constexpr std::size_t kLines = kBlank / 328;
  CHECK(kLines == 197);
  CHECK(dot(0, 0) == 0);
  CHECK(dot(319, 189) == 0); // "Mr. Bones" covers what comes after this
  CHECK(dot(319, kLines - 1) == 0);
  CHECK(dot(319, kLines) == 0x11);
  CHECK(dot(0, 223) == 0x11);
}

// Made-up lists of every command, with writes to all its memories while it draws. Without its dots, the time of each
// line is worked out in another way, so the clocks are compared as well as the dots.
TEST_CASE("Saturn's VDP1: the same with the dots drawn by another thread", "[saturn_vdp1]") {
  const auto here = std::make_unique<SaturnVdp1>(), there = std::make_unique<SaturnVdp1>();
  there->draw_aside(true, true);
  const auto both = [&](auto&& deed) {
    deed(*here);
    deed(*there);
  };
  const auto state_of = [](SaturnVdp1& chip) {
    std::vector<std::byte> state;
    auto archive = vitrine::emu::StateArchive::writer(state);
    chip.sync_state(archive);
    return state;
  };
  both([](SaturnVdp1& chip) { chip.power_on(); });
  std::uint32_t random = 7;
  const auto next = [&random](std::uint32_t below) {
    random = random * 1664525U + 1013904223U;
    return (random >> 8) % below;
  };
  const auto word = [&next] { return static_cast<std::uint16_t>(next(0x10000)); };
  // Textures: many dots of all bits set, which end a line
  for (std::uint32_t at = 0x10000; at < 0x20000; at += 2) {
    const auto value = static_cast<std::uint16_t>(next(4) == 0 ? 0xFFFF : next(9) == 0 ? 0x7FFF : word());
    both([&](SaturnVdp1& chip) { chip.write_memory(at, value, 0xFFFF); });
  }
  constexpr int kLists = 1500, kCommands = 12;
  for (int list = 0; list < kLists; ++list) {
    INFO("list " << list);
    const auto coordinate = [&]() -> std::uint16_t {
      const auto far = next(12);
      const int value = far == 0 ? static_cast<int>(next(4000)) - 2000 : static_cast<int>(next(420)) - 50;
      return static_cast<std::uint16_t>(value);
    };
    for (std::uint32_t command = 0; command < kCommands; ++command) {
      constexpr std::array<std::uint16_t, 16> kKinds = {0, 1, 2, 2, 2, 2, 4, 4, 4, 5, 6, 8, 9, 10, 1, 0};
      const std::uint16_t kind = command == 0 ? 9 : kKinds[next(16)];
      std::array<std::uint16_t, 16> words{};
      words[0] = static_cast<std::uint16_t>(kind | next(4) << 4 | next(16) << 8);
      words[2] = word();
      if (next(2) == 0) { // most programs' modes: all dots replace, no window
        words[2] &= 0x18FC;
      }
      words[3] = word();
      words[4] = static_cast<std::uint16_t>((0x10000 + next(0xE000)) / 8);
      words[5] = static_cast<std::uint16_t>(next(8) << 8 | next(40));
      for (std::size_t at = 6; at < 14; ++at) {
        words[at] = coordinate();
      }
      if (kind == 9) { // the screen
        words[10] = static_cast<std::uint16_t>(200 + next(200));
        words[11] = static_cast<std::uint16_t>(150 + next(100));
      } else if (kind == 10) {
        words[6] = static_cast<std::uint16_t>(next(60));
        words[7] = static_cast<std::uint16_t>(next(60));
      }
      words[14] = static_cast<std::uint16_t>((0x10000 + next(0xE000)) / 8);
      for (std::uint32_t at = 0; at < words.size(); ++at) {
        both([&](SaturnVdp1& chip) { chip.write_memory(command * 0x20 + at * 2, words[at], 0xFFFF); });
      }
    }
    both([](SaturnVdp1& chip) { chip.write_memory(kCommands * 0x20, 0x8000, 0xFFFF); });
    const auto mode = static_cast<std::uint16_t>(next(3) == 0 ? next(16) : 0);
    const auto change = static_cast<std::uint16_t>(next(3) == 0 ? next(32) : 0);
    both([&](SaturnVdp1& chip) {
      chip.write(0, mode);
      chip.write(2, change);
      chip.write(4, 1);
    });
    while (here->drawing()) {
      const int clocks = static_cast<int>(next(3000)) + 1;
      both([&](SaturnVdp1& chip) { chip.run(clocks); });
      REQUIRE(there->drawing() == here->drawing());
      REQUIRE(there->read(0x14) == here->read(0x14));
      if (next(8) == 0) {
        const std::uint32_t at = next(0x20000) * 2, place = 0x10000 + next(0x8000) * 2;
        const std::uint16_t value = word();
        both([&](SaturnVdp1& chip) {
          chip.write_frame(at, value, 0xFF00);
          chip.write_memory(place, value, 0xFFFF);
          chip.hold(20);
        });
      }
      if (next(40) == 0) {
        const std::uint32_t at = next(0x20000) * 2;
        REQUIRE(there->read_frame(at) == here->read_frame(at));
      }
    }
    REQUIRE(there->take_end() == here->take_end());
    if (next(3) == 0) {
      const SaturnVdp1::Screen screen{.wide = next(2) == 0, .double_density = next(4) == 0, .lines = 224};
      both([&](SaturnVdp1& chip) {
        chip.begin_blank();
        chip.end_picture(screen);
        chip.end_blank(screen, 60000);
      });
      REQUIRE(std::ranges::equal(there->shown(), here->shown()));
    }
    if (list % 50 == 49) {
      REQUIRE((state_of(*there) == state_of(*here)));
    }
  }
  CHECK((state_of(*there) == state_of(*here)));
  CHECK(std::ranges::any_of(here->shown(), [](std::uint8_t dot) { return dot != 0; }));
}
