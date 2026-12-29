// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/soc/lc8670/lc8670.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>

namespace {

struct Board {
  using Chip = vitrine::devices::Lc8670<Board>;

  Board(std::initializer_list<std::uint8_t> program) {
    std::ranges::copy(program, rom.begin());
    chip.power_on();
  }
  [[nodiscard]] std::uint8_t lc8670_keys() const { return keys; }
  void lc8670_keys_read() {}
  [[nodiscard]] static std::uint8_t lc8670_port7() { return 0xF2; }
  void lc8670_elapsed(int ticks) { time += ticks; }
  void lc8670_sound(bool level) {
    if (level != sound) {
      sound = level;
      ++edges;
    }
  }
  static void lc8670_instruction(std::uint16_t /*pc*/, bool /*entered*/) {}

  void run(int steps) {
    for (int step = 0; step < steps; ++step) {
      chip.step();
    }
  }
  void cycles(int count) {
    for (int cycle = 0; cycle < count; ++cycle) {
      chip.lc86k_cycle();
    }
  }

  std::vector<std::uint8_t> rom = std::vector<std::uint8_t>(Chip::kRomSize);
  std::vector<std::uint8_t> flash = std::vector<std::uint8_t>(Chip::kFlashSize);
  std::uint8_t keys = 0xFF;
  std::int64_t time = 0;
  bool sound = false;
  int edges = 0;
  Chip chip{*this, std::span<const std::uint8_t, Chip::kRomSize>(rom),
            std::span<std::uint8_t, Chip::kFlashSize>(flash)};
};

} // namespace

TEST_CASE("LC8670: a cycle's length by the clock", "[lc8670]") {
  Board board{};
  board.chip.lc86k_write(0x10E, 0x20); // the crystal, by twelve
  board.cycles(1);
  CHECK(board.time == 12 * 180);
  board.time = 0;
  board.chip.lc86k_write(0x10E, 0x90); // 6 MHz, by six: a million in a second
  board.cycles(1'000'000);
  CHECK(board.time == Board::Chip::kTicksPerSecond);
}

TEST_CASE("LC8670: the base timer asks twice in a second", "[lc8670]") {
  Board board{};
  board.chip.lc86k_write(0x10E, 0xA0); // the crystal, by six
  board.chip.lc86k_write(0x17F, 0x41);
  board.cycles(0x4000 / 6);
  CHECK((board.chip.lc86k_look(0x17F) & 2) == 0);
  board.cycles(1);
  CHECK((board.chip.lc86k_look(0x17F) & 2) != 0);
  CHECK((board.chip.lc86k_requests() & 8) != 0);
  CHECK(board.time < Board::Chip::kTicksPerSecond / 2 + 1080);
}

TEST_CASE("LC8670: timer 0, eight and sixteen bits", "[lc8670]") {
  Board board{};
  board.chip.lc86k_write(0x111, 0xFE); // every second cycle
  board.chip.lc86k_write(0x113, 0xF0);
  board.chip.lc86k_write(0x115, 0xFF);
  CHECK(board.chip.lc86k_look(0x112) == 0xF0); // it stands, and shows what it will start from
  board.chip.lc86k_write(0x110, 0x40);
  board.cycles(31);
  CHECK(board.chip.lc86k_look(0x112) == 0xFF);
  board.cycles(1);
  CHECK(board.chip.lc86k_look(0x112) == 0xF0);
  CHECK((board.chip.lc86k_look(0x110) & 0x0A) == 2);
  board.chip.lc86k_write(0x110, 0);
  board.chip.lc86k_write(0x110, 0xE0);
  board.cycles(32);
  CHECK((board.chip.lc86k_look(0x110) & 0x0A) == 0x0A);
}

TEST_CASE("LC8670: timer 1 makes the sound", "[lc8670]") {
  Board board{};
  board.chip.lc86k_write(0x11B, 0xF0); // sixteen cycles
  board.chip.lc86k_write(0x11A, 0xF8); // the half of it
  board.chip.lc86k_write(0x145, 0x80);
  board.chip.lc86k_write(0x146, 0x80);
  board.edges = 0;
  board.chip.lc86k_write(0x118, 0x40);
  board.cycles(160);
  CHECK(board.edges == 20);
  board.chip.lc86k_write(0x145, 0); // the pin is an input
  board.edges = 0;
  board.cycles(160);
  CHECK(board.edges == 0);
}

TEST_CASE("LC8670: the RAM behind a port goes on by itself", "[lc8670]") {
  Board board{};
  board.chip.lc86k_write(0x163, 0x10);
  board.chip.lc86k_write(0x164, 0xFF);
  board.chip.lc86k_write(0x166, 0x11);
  board.chip.lc86k_write(0x166, 0x22);
  CHECK(board.chip.work_ram()[0xFF] == 0x11);
  CHECK(board.chip.work_ram()[0x100] == 0x22);
  CHECK(board.chip.lc86k_look(0x165) == 0xFF); // bit 0 is there, the others are not
  board.chip.lc86k_write(0x165, 0);
  board.chip.lc86k_write(0x164, 0xFF);
  CHECK(board.chip.lc86k_read(0x166) == 0x11);
  CHECK(board.chip.lc86k_read(0x166) == 0x22);
}

TEST_CASE("LC8670: the flash memory takes a page after three keys", "[lc8670]") {
  Board board{};
  const auto unlock = [&board] {
    board.chip.lc86k_write(0x154, 2);
    board.chip.lc86k_flash_write(0x5555, 0xAA);
    board.chip.lc86k_flash_write(0x2AAA, 0x55);
    board.chip.lc86k_flash_write(0x5555, 0xA0);
    board.chip.lc86k_write(0x154, 1); // the upper half
  };
  board.chip.lc86k_flash_write(0x0100, 0x99);
  CHECK(board.flash[0x100] == 0);
  unlock();
  for (std::uint16_t at = 0; at < 200; ++at) {
    board.chip.lc86k_flash_write(static_cast<std::uint16_t>(0x100 + at), 0x77);
  }
  CHECK(std::ranges::count(board.flash, 0x77) == 128);
  CHECK(board.flash[0x10100] == 0x77);
  CHECK(board.flash[0x5555] == 0);
  unlock();
  board.chip.lc86k_write(0x10D, 1); // a game can't write at all
  board.chip.lc86k_flash_write(0x0100, 0x44);
  CHECK(board.flash[0x10100] == 0x77);
}

TEST_CASE("LC8670: a far jump goes along when ROM and flash change places", "[lc8670]") {
  Board board{0x23, 0x0D, 0x09, 0x21, 0x02, 0x00}; // mov #9, 10Dh; jmpf 0200h
  board.flash[0x200] = 0x23;                       // mov #8, 10Dh, and what comes next is the ROM's
  board.flash[0x201] = 0x0D;
  board.flash[0x202] = 0x08;
  board.rom[0x203] = 0x28; // jmp 0040h
  board.rom[0x204] = 0x40;
  board.run(1);
  CHECK_FALSE(board.chip.runs_flash());
  board.run(1);
  CHECK(board.chip.runs_flash());
  CHECK(board.chip.cpu().pc() == 0x200);
  board.run(1);
  CHECK_FALSE(board.chip.runs_flash());
  board.run(1);
  CHECK(board.chip.cpu().pc() == 0x40);
}

TEST_CASE("LC8670: a key ends the deepest sleep", "[lc8670]") {
  Board board{0xF9, 0x07}; // set1 pcon, 1
  board.chip.lc86k_write(0x14E, 5);
  board.run(10);
  CHECK(board.chip.cpu().held());
  board.keys = 0xBF;
  board.run(1);
  CHECK_FALSE(board.chip.cpu().held());
  CHECK((board.chip.lc86k_requests() & 0x200) != 0);
}

TEST_CASE("LC8670: the display's memory", "[lc8670]") {
  Board board{};
  board.chip.lc86k_write(0x180, 0x80); // the first dot
  board.chip.lc86k_write(0x18C, 0x55); // is nowhere
  board.chip.lc86k_write(0x190, 0x01); // the third line's eighth dot
  board.chip.lc86k_write(0x125, 1);
  board.chip.lc86k_write(0x1FB, 0x01); // the last dot
  board.chip.lc86k_write(0x125, 2);
  board.chip.lc86k_write(0x182, 0x10); // the game's sign
  CHECK(board.chip.icons() == 2);
  const auto picture = board.chip.picture();
  CHECK(picture[0] == 0x80);
  CHECK(picture[12] == 0x01);
  CHECK(picture.back() == 0x01);
  CHECK(std::ranges::count(picture, 0) == static_cast<std::ptrdiff_t>(picture.size()) - 3);
  CHECK_FALSE(board.chip.display_on());
  board.chip.lc86k_write(0x120, 8);
  board.chip.lc86k_write(0x127, 0x80);
  CHECK(board.chip.display_on());
}

TEST_CASE("LC8670: a state takes it all", "[lc8670]") {
  Board board{};
  board.chip.lc86k_write(0x17F, 0x41);
  board.chip.lc86k_write(0x118, 0xC0);
  board.cycles(100);
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  board.chip.sync_state(writer);
  board.cycles(777);
  const auto low = board.chip.lc86k_look(0x11B);
  const auto time = board.time;
  board.cycles(50);
  auto reader = vitrine::emu::StateArchive::reader(saved);
  board.chip.sync_state(reader);
  board.time = 0;
  board.cycles(777);
  CHECK(board.chip.lc86k_look(0x11B) == low);
  CHECK(time > board.time);
}
