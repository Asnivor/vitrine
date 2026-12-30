// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Super Cassette Vision's picture by itself, and the console with its cartridges (local). Its own test ROMs are in
// tests/roms/scv.

#include "cores/scv/picture.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

using namespace vitrine;
using cores::scv::Picture;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/scv/unpacked";

constexpr std::uint32_t kBlue = 0xFF0000FF; // the background here: colour 2
constexpr std::uint32_t kWhite = 0xFFFFFFFF;
constexpr std::uint32_t kYellow = 0xFFFFFF00;

// One sprite over nothing, of patterns that are all ones, but for the first, which has only its upper left quarter.
struct Screen {
  Picture picture;
  Screen(std::size_t index, std::initializer_list<int> sprite, int mode = 0x10) {
    const auto memory = picture.memory();
    std::fill_n(memory.begin() + 32, 0x1000 - 32, std::uint8_t{0xFF});
    for (std::size_t row = 0; row < 4; ++row) {
      memory[row * 4] = memory[row * 4 + 1] = 0xFF;
    }
    std::size_t at = 0x1200 + 4 * index;
    for (const int byte : sprite) {
      memory[at++] = static_cast<std::uint8_t>(byte);
    }
    memory[0x1400] = static_cast<std::uint8_t>(mode);
    memory[0x1401] = 0x02;
    for (int line = 0; line < 262; ++line) {
      picture.begin_line(line);
    }
  }
  // How many dots have a colour, and the first of them.
  [[nodiscard]] int count(std::uint32_t colour) const {
    return static_cast<int>(
        std::count(picture.pixels(), picture.pixels() + Picture::kWidth * Picture::kHeight, colour));
  }
  [[nodiscard]] std::uint32_t at(int x, int y) const {
    return picture.pixels()[(y - Picture::kFirstLine) * Picture::kWidth + x - 24];
  }
};

} // namespace

TEST_CASE("Super Cassette Vision: a sprite of one pattern, or two or four of them", "[scv]") {
  const Screen quarter(0, {100, 0x0F, 60, 0});
  CHECK(quarter.count(kWhite) == 8 * 8);
  CHECK(quarter.at(56, 102) == kWhite); // four dots to the left and two lines down
  CHECK(quarter.at(55, 102) == kBlue);
  CHECK(quarter.at(56, 101) == kBlue);
  CHECK(Screen(0, {100, 0x0F, 60, 2}).count(kWhite) == 16 * 16);
  CHECK(Screen(0, {101, 0x0F, 60, 2}).count(kWhite) == 16 * 32);
  CHECK(Screen(0, {101, 0x0F, 61, 2}).count(kWhite) == 32 * 32);
  CHECK(Screen(0, {100, 0x2F, 60, 2}).count(kWhite) == 16 * 12); // without its first four lines
  CHECK(Screen(0, {0, 0x0F, 60, 2}).count(kWhite) == 0);
  CHECK(Screen(0, {100, 0x0F, 60, 2}, 0).count(kWhite) == 0);
}

TEST_CASE("Super Cassette Vision: a half and quarters of a pattern", "[scv]") {
  const Screen right(0, {100, 0x0F, 61, 0x82});
  CHECK(right.count(kWhite) == 8 * 16);
  CHECK(right.at(56, 102) == kWhite); // it moves to where the whole would begin
  const Screen lower(0, {101, 0x0F, 60, 0xC2});
  CHECK(lower.count(kWhite) == 8 * 8);
  CHECK(lower.at(56, 102) == kWhite);
  CHECK(Screen(0, {101, 0x0F, 61, 0xC2}).count(kWhite) == 8 * 8);
}

TEST_CASE("Super Cassette Vision: a second pattern in the colour that goes with the first", "[scv]") {
  const Screen two(32, {100, 0x02, 61, 8}, 0x30); // pattern 0 over pattern 8
  CHECK(two.count(kYellow) == 8 * 8);
  CHECK(Screen(32, {100, 0x02, 61, 8}).count(kYellow) == 0);
}

TEST_CASE("Super Cassette Vision: the cartridges start and take their controls", "[scv]") {
  for (const char* name : {"astrwrs", "bdash", "doraemon", "dslayer", "kungfurd", "mappy", "polepos2", "y2mnstld"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("scv", "scv");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".bin"));
      machine.run(300);
      int lit = machine.lit_pixels();
      int changed = 0;
      for (const char* control : {"Key EN", "Key 1", "P1 B1", "Key EN", "P1 B2", "P1 Right"}) {
        const auto before = machine.picture();
        machine.press({control}, 10, 60);
        changed = std::max(changed, machine.rows_changed(before));
        lit = std::max(lit, machine.lit_pixels());
      }
      CHECK(lit > 1000);
      CHECK(changed > 40);
    }
  }
}

TEST_CASE("Super Cassette Vision: the same after going back to a state", "[scv][determinism]") {
  TestMachine machine("scv", "scv");
  machine.insert_file("cartridge", kCartridges / "dslayer.bin");
  cores::testing::check_replay(machine, 900, [](int frame) {
    return frame % 60 < 8 ? std::vector<std::string>{"Key EN"} : std::vector<std::string>{"P1 Left", "P1 B1"};
  });
}
