// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/soc/aswan/aswan.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

using namespace vitrine;
using devices::AswanEeprom;
using devices::AswanKind;
using devices::AswanSound;
using devices::AswanVideo;

namespace {

using Memory = std::vector<std::uint8_t>;

void run_lines(AswanVideo& video, int lines) {
  for (int clock = 0; clock < lines * AswanVideo::kLineClocks; ++clock) {
    video.clock();
  }
}

// The chip with a program at its start in place of a cartridge.
struct Board {
  std::vector<std::uint8_t> rom = std::vector<std::uint8_t>(0x10000, 0x90);
  devices::Aswan<Board> chip;
  int samples = 0;
  bool line = false;
  std::array<std::uint8_t, 2048> eeprom{};

  explicit Board(AswanKind kind, std::initializer_list<int> program) : chip(*this, kind) {
    std::size_t at = 0xFFF0;
    for (const int byte : program) {
      rom[at++ & 0xFFFF] = static_cast<std::uint8_t>(byte);
    }
    chip.set_eeprom(eeprom);
    chip.power_on(true);
  }
  std::uint8_t aswan_read(std::uint32_t address, bool) { return rom[address & 0xFFFF]; }
  void aswan_write(std::uint32_t, std::uint8_t) {}
  std::uint8_t aswan_in(unsigned) { return 0; }
  void aswan_out(unsigned, std::uint8_t) {}
  bool aswan_interrupt() const { return line; }
  void aswan_clock() {}
  void aswan_sound(AswanSound::Level) { ++samples; }
  void aswan_polled() {}
};

} // namespace

TEST_CASE("ASWAN: a tile and a sprite over it", "[aswan]") {
  Memory ram(0x10000);
  AswanVideo video(AswanKind::Aswan, ram);
  video.power_on();
  ram[0x2010] = 0x80; // tile 1: its first dot of the first colour
  ram[0x2020] = 0xFF; // tile 2: all of the second
  ram[0x2021] = 0x00;
  ram[0x1000] = 1; // the first of the map
  ram[0x0E00] = 2; // a sprite at 4, 0
  ram[0x0E03] = 4;
  constexpr std::array<std::array<int, 2>, 13> kPorts = {{{0x00, 0x05}, // the back layer and sprites
                                                          {0x04, 0x07}, // at 0E00
                                                          {0x06, 0x01}, // one of them
                                                          {0x07, 0x02}, // the map at 1000
                                                          {0x14, 0x01}, // the panel is on
                                                          {0x1C, 0x40}, // shades 0 and 4
                                                          {0x1D, 0xF8}, // 8 and 15
                                                          {0x20, 0x30}, // palette 0: white, and black for the first
                                                          {0x30, 0x20}, // palette 8: the third shade
                                                          {0x16, 0x9E},
                                                          {0x01, 0x00},
                                                          {0x10, 0x00},
                                                          {0x11, 0x00}}};
  for (const auto& [port, value] : kPorts) {
    video.write(static_cast<unsigned>(port), static_cast<std::uint8_t>(value));
  }
  run_lines(video, 2 * AswanVideo::kLines + 146); // the sprites are of the picture before
  CHECK(video.take_shown());
  const auto picture = video.picture();
  CHECK(picture[0] == 0x000);
  CHECK(picture[1] == 0xFFF);
  CHECK(picture[4] == 0x777);
  CHECK(picture[11] == 0x777);
  CHECK(picture[12] == 0xFFF);
  CHECK(picture[8 * AswanVideo::kWidth + 4] == 0xFFF);
}

TEST_CASE("ASWAN: a picture ends after as many lines as the program says", "[aswan]") {
  Memory ram(0x10000);
  AswanVideo video(AswanKind::Sphinx, ram);
  video.power_on();
  int lines = 0;
  const auto count = [&] {
    lines = 0;
    do {
      run_lines(video, 1);
      ++lines;
    } while (video.line() != 0);
    return lines;
  };
  CHECK(count() == 159);
  video.write(0x16, 99);
  CHECK(count() == 100);
  CHECK(video.take_shown());
}

TEST_CASE("ASWAN: a wave, and the port that shows it", "[aswan]") {
  Memory ram(0x10000);
  ram[0x40] = 0xF1; // the first steps: 1 and 15
  AswanSound sound(AswanKind::Aswan, ram);
  sound.power_on();
  sound.write(0x8F, 1);
  sound.write(0x80, 0xFF); // the quickest: a step a clock
  sound.write(0x81, 0x07);
  sound.write(0x88, 0x21); // twice as loud on the left
  sound.write(0x91, 0x08);
  sound.write(0x90, 0x01);
  int levels = 0;
  bool heard = false;
  for (int clock = 0; clock < 40 * AswanSound::kSampleClocks; ++clock) {
    if (sound.clock()) {
      ++levels;
      heard = heard || sound.level().left != 0;
      CHECK(sound.level().left == 2 * sound.level().right);
    }
  }
  CHECK(levels == 40);
  sound.write(0x80, 0x00); // and one that moves on slowly
  sound.write(0x81, 0x00);
  int left = 0;
  for (int clock = 0; clock < 40 * 2048; ++clock) {
    sound.clock();
    left = left > sound.read(0x98) ? left : sound.read(0x98);
  }
  CHECK(left == 30);
  static_cast<void>(heard);
}

TEST_CASE("ASWAN: the EEPROM wants to be opened, and locks its end", "[aswan]") {
  std::array<std::uint8_t, 128> bytes{};
  AswanEeprom eeprom(true);
  eeprom.set_data(bytes);
  eeprom.power_on();
  std::int64_t now = 0;
  const auto tell = [&](unsigned command, std::uint8_t kind) {
    eeprom.write(2, static_cast<std::uint8_t>(command & 0xFF), now);
    eeprom.write(3, static_cast<std::uint8_t>(command >> 8), now);
    eeprom.write(4, kind, now);
    now += 100;
    return eeprom.read(4, now);
  };
  eeprom.write(0, 0x34, now);
  eeprom.write(1, 0x12, now);
  tell(0x0145, 0x20);
  CHECK(bytes[10] == 0);
  tell(0x0130, 0x40);
  CHECK((tell(0x0145, 0x20) & 2) != 0);
  CHECK(bytes[10] == 0x34);
  CHECK(bytes[11] == 0x12);
  CHECK((tell(0x0185, 0x10) & 1) != 0);
  CHECK(eeprom.read(1, now) == 0x12);
  eeprom.write(4, 0x80, now);
  tell(0x0170, 0x20); // the thirty-first word and on are for reading now
  CHECK(bytes[0x60] == 0);
  tell(0x01C5, 0x40);
  CHECK(bytes[10] == 0xFF);
}

TEST_CASE("ASWAN: the general DMA takes five clocks and two for a word", "[aswan]") {
  Board board(AswanKind::Sphinx, {0xE6, 0x48}); // OUT 48h, AL
  for (std::size_t index = 0; index < 16; ++index) {
    board.rom[0x1000 + index] = static_cast<std::uint8_t>(index + 1);
  }
  auto& chip = board.chip;
  chip.v30mz_out(0x60, 0x80, false);
  for (const auto& [port, value] :
       {std::array{0x41, 0x10}, std::array{0x42, 0x0F}, std::array{0x45, 0x50}, std::array{0x46, 0x10}}) {
    chip.v30mz_out(static_cast<std::uint16_t>(port), static_cast<std::uint8_t>(value), false);
  }
  const auto before = chip.clocks();
  chip.v30mz_out(0x48, 0x80, false);
  CHECK(chip.clocks() - before == 5 + 2 * 8);
  CHECK(chip.look(0x5000) == 1);
  CHECK(chip.look(0x500F) == 16);
  CHECK(chip.v30mz_in(0x46, false) == 0);
  CHECK(chip.v30mz_in(0x44, false) == 0x10);
}

TEST_CASE("ASWAN: what asks for as long as it has a reason comes back after it is acknowledged", "[aswan]") {
  Board board(AswanKind::Aswan, {0x90});
  auto& chip = board.chip;
  chip.v30mz_out(0xB0, 0x40, false);
  chip.v30mz_out(0xB2, 0x04, false);
  CHECK_FALSE(chip.v30mz_interrupt());
  board.line = true;
  CHECK(chip.v30mz_interrupt());
  CHECK(chip.v30mz_vector() == 0x42);
  chip.v30mz_out(0xB6, 0x04, false);
  CHECK(chip.v30mz_interrupt());
  board.line = false;
  chip.v30mz_out(0xB6, 0x04, false);
  CHECK_FALSE(chip.v30mz_interrupt());
}

TEST_CASE("ASWAN: ports that the first chip doesn't have", "[aswan]") {
  Board first(AswanKind::Aswan, {0x90});
  CHECK(first.chip.v30mz_in(0x60, false) == 0x90);
  CHECK(first.chip.v30mz_in(0x1100, false) == 0x90);
  CHECK((first.chip.v30mz_in(0xA0, false) & 2) == 0);
  first.chip.v30mz_out(0x60, 0x80, false);
  CHECK(first.chip.look(0x4000) == 0x90);
  Board later(AswanKind::Sphinx2, {0x90});
  CHECK(later.chip.v30mz_in(0x62, false) == 0x80);
  CHECK((later.chip.v30mz_in(0xA0, false) & 2) != 0);
  later.chip.v30mz_write(0x4000, 5);
  later.chip.v30mz_out(0x60, 0x80, false);
  later.chip.v30mz_write(0x4000, 5);
  CHECK(later.chip.look(0x4000) == 5);
}
