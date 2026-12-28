// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/soc/sm8521/sm8521.h"
#include "devices/soc/sm8521/sm8521_sound.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

using vitrine::devices::Sm8521Sound;

constexpr int kClock = 11'059'200;

struct Board {
  using Chip = vitrine::devices::Sm8521<Board>;

  Board() {
    rom.fill(0xFF); // nop, and a jump back at the end
    rom[0x7F0] = 0x98;
    rom[0x7F1] = 0x10;
    rom[0x7F2] = 0x20;
    for (std::size_t vector = 0; vector < 16; ++vector) { // each to an iret at 1800h and on
      rom[vector * 2] = 0x18;
      rom[vector * 2 + 1] = static_cast<std::uint8_t>(vector);
      rom[0x800 + vector] = 0xF9;
    }
    for (std::size_t index = 0; index < outside.size(); ++index) {
      outside[index] = static_cast<std::uint8_t>(index ^ index >> 8);
    }
    chip.power_on();
  }
  std::uint8_t sm8521_rom(std::uint32_t address) {
    asked = address;
    return outside[address % outside.size()];
  }
  std::uint8_t sm8521_pins(unsigned port) { return pins[port]; }
  void sm8521_port(unsigned /*port*/) {}
  void sm8521_elapsed(int by) { clocks += by; }
  void sm8521_level(int now, int /*ago*/) { level = now; }
  void sm8521_picture() { ++pictures; }
  void sm8521_instruction(std::uint16_t /*pc*/, bool entered) { interrupts += entered ? 1 : 0; }

  void write(std::uint8_t index, std::uint8_t value) { chip.sm8500_write_file(index, value); }
  std::uint8_t read(std::uint8_t index) { return chip.sm8500_read_file(index); }
  void run(std::int64_t by) {
    for (const std::int64_t end = clocks + by; clocks < end;) {
      chip.step();
    }
  }

  std::array<std::uint8_t, 0x1000> rom{};
  std::array<std::uint8_t, 0x2000> extended{};
  std::array<std::uint8_t, 0x4000> outside{};
  std::array<std::uint8_t, 4> pins{0xFF, 0xFF, 0xFF, 0xFF};
  std::uint32_t asked = 0;
  std::int64_t clocks = 0;
  int level = 0;
  int pictures = 0;
  int interrupts = 0;
  Chip chip{*this, rom, extended, kClock};
};

} // namespace

TEST_CASE("SM8521: the clock changes with STOP", "[sm8521]") {
  Board board;
  board.chip.step();
  const std::int64_t slow = board.clocks;
  board.write(0x1A, 0xA3);
  board.chip.sm8500_stop();
  board.clocks = 0;
  board.chip.step();
  CHECK(slow == board.clocks * 16);
}

TEST_CASE("SM8521: a timer's interrupts, and the mask", "[sm8521]") {
  Board board;
  board.write(0x51, 10);
  board.write(0x50, 0x81);
  board.run(10 * 1024 + 200);
  CHECK((board.read(0x12) & 0x40) != 0);
  CHECK(board.interrupts == 0);
  board.write(0x10, 0x40);
  board.chip.cpu().set_ps1(0x01);
  board.run(2000);
  CHECK(board.interrupts == 1);
  CHECK((board.read(0x12) & 0x40) == 0);
  // The second one is of the sixth level.
  board.write(0x50, 0);
  board.write(0x53, 1);
  board.write(0x52, 0x80);
  board.write(0x11, 0x40);
  board.chip.cpu().set_ps0(4);
  board.run(1000);
  CHECK(board.interrupts == 1);
  board.chip.cpu().set_ps0(3);
  board.run(2000);
  CHECK(board.interrupts > 1);
}

TEST_CASE("SM8521: the clock's seconds and the watchdog", "[sm8521]") {
  Board board;
  board.write(0x54, 0x80);
  board.run(kClock + 200);
  CHECK((board.read(0x54) & 0x3F) == 1);
  CHECK((board.read(0x13) & 0x10) != 0);
  board.write(0x54, 0);
  CHECK((board.read(0x54) & 0x3F) == 0);
  board.write(0x3B, 0x55);
  board.write(0x5F, 0x80);
  board.run(255 * 8192);
  CHECK(board.read(0x3B) == 0x55);
  board.run(2 * 8192);
  CHECK(board.read(0x3B) == 0); // reset
  CHECK(board.read(0x5F) == 0x38);
}

TEST_CASE("SM8521: ports with some of their pins driven", "[sm8521]") {
  Board board;
  board.pins[1] = 0xA5;
  board.write(0x15, 0x0F);
  CHECK(board.read(0x15) == 0xA5);
  board.write(0x21, 0x0A); // the lower four out
  CHECK(board.read(0x15) == 0xAF);
  CHECK(board.chip.driven(1) == 0xFF);
  board.write(0x15, 0x00);
  CHECK(board.chip.driven(1) == 0xF0);
  board.pins[0] = 0xFE;
  board.chip.look_at_pins();
  CHECK((board.read(0x13) & 0x04) != 0);
}

TEST_CASE("SM8521: windows on the ROM outside", "[sm8521]") {
  Board board;
  CHECK(board.chip.look(0x1000) == 0x18); // its own
  board.write(0x25, 0xFF);
  (void)board.chip.look(0x3FFF);
  CHECK(board.asked == 0x1FFFFF);
  board.write(0x24, 0x02);
  (void)board.chip.look(0x1000);
  CHECK(board.asked == 0x5000);
  board.chip.sm8500_write(0xA000, 0x12);
  CHECK(board.chip.look(0xA000) == 0);
  CHECK(board.chip.video_ram()[0] == 0x12);
  board.chip.sm8500_write(0xE001, 0x34);
  CHECK(board.extended[1] == 0x34);
}

TEST_CASE("SM8521: the display's lines, greys and pages", "[sm8521]") {
  constexpr int kPicture = 207 * 40 * 2 * 8;
  Board board;
  board.write(0x32, 0x27);
  board.write(0x31, 0x07);
  board.write(0x30, 0xB0);
  board.chip.video_ram()[0] = 0x1B; // the four values
  board.chip.video_ram()[0x2000 + 40] = 0xC0;
  board.run(kPicture * 2);
  CHECK(board.pictures == 2);
  CHECK((board.read(0x12) & 0x01) != 0);
  const auto picture = board.chip.picture();
  CHECK(picture[0] == 4);
  CHECK(picture[1] == 2);
  CHECK(picture[2] == 1);
  CHECK(picture[3] == 0);
  board.write(0x30, 0xF0);
  board.run(kPicture);
  CHECK(picture[0] == 4);
  CHECK(picture[3] == 4);
  CHECK(picture[Board::Chip::kColumns] == 0);
}

TEST_CASE("SM8521: rectangles", "[sm8521]") {
  Board board;
  board.rom[0x20] = 0xF1; // halt
  board.outside[0] = 0x1B;
  board.write(0x3B, 0xE4);
  board.write(0x37, 3);
  board.write(0x39, 2); // two dots on
  board.write(0x10, 0x80);
  board.chip.video_ram()[0] = 0x55;
  SECTION("where there is something") {
    board.write(0x34, 0x82);
    board.run(4000);
    CHECK(board.chip.video_ram()[0] == 0x55); // the nought is left out
    CHECK(board.chip.video_ram()[1] == 0xB0);
  }
  SECTION("all of it") {
    board.write(0x34, 0x83);
    board.run(4000);
    CHECK(board.chip.video_ram()[0] == 0x51);
    CHECK(board.chip.video_ram()[1] == 0xB0);
  }
  SECTION("in other colours, from the right to the left") {
    board.write(0x35, 3);
    board.write(0x3B, 0x1B);
    board.write(0x34, 0x8B);
    board.run(4000);
    CHECK(board.chip.video_ram()[0] == 0x51);
    CHECK(board.chip.video_ram()[1] == 0xB0);
  }
  CHECK((board.read(0x34) & 0x80) == 0);
}

TEST_CASE("SM8521 sound: a wave, the noise and the converter itself", "[sm8521]") {
  Sm8521Sound sound;
  sound.write(0x60, 0x71); // the lower half first
  sound.write(0x46, 0x01);
  sound.write(0x47, 0x00);
  sound.write(0x42, 16);
  sound.write(0x40, 0x81);
  CHECK(sound.level() == 128 + 8);
  CHECK(sound.until_change() == 256);
  sound.advance(256);
  CHECK(sound.level() == 128 + 56);
  sound.advance(256);
  CHECK(sound.level() == 128);
  sound.write(0x60, 0); // not while it plays
  CHECK(sound.read(0x60) == 0);
  sound.write(0x40, 0x88);
  CHECK(sound.read(0x60) == 0x71);
  sound.write(0x4E, 0x20);
  CHECK(sound.level() == 0x20);

  sound.write(0x4A, 31);
  sound.write(0x4D, 1);
  sound.write(0x40, 0x84);
  int high = 0;
  for (int step = 0; step < 32767; ++step) {
    high += sound.level() > 128 ? 1 : 0;
    sound.advance(1);
  }
  CHECK(high == 16384);

  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  sound.sync_state(writer);
  Sm8521Sound other;
  auto reader = vitrine::emu::StateArchive::reader(saved);
  other.sync_state(reader);
  for (int step = 0; step < 50; ++step) {
    CHECK(other.level() == sound.level());
    other.advance(3);
    sound.advance(3);
  }
}
