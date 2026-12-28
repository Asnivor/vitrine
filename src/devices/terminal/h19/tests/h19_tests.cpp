// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The board with a small program of our own in place of Heath's: it shows the last key and the last character received
// in the display's first two places, and sends the key.

#include "devices/terminal/h19/h19.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr std::uint8_t kProgram[] = {
    0xF3,                   // DI
    0x31, 0xFF, 0x40,       // LD SP,40FF
    0x21, 0x3D, 0x00,       // LD HL,the 6845's registers
    0x06, 0x10,             // LD B,16
    0x0E, 0x00,             // LD C,0
    0x79, 0xD3, 0x60,       // next: LD A,C : OUT (60),A
    0x7E, 0xD3, 0x61,       // LD A,(HL) : OUT (61),A
    0x23, 0x0C, 0x10, 0xF6, // INC HL : INC C : DJNZ next
    0x3E, 0x80, 0xD3, 0x43, // the serial chip: 9600 baud, 8 bits
    0x3E, 0x14, 0xD3, 0x40, //
    0xAF, 0xD3, 0x41,       //
    0x3E, 0x03, 0xD3, 0x43, //
    0xDB, 0xA0, 0x07,       // main: IN A,(A0) : RLCA
    0x38, 0x07,             // JR C,line
    0xDB, 0x80,             // IN A,(80)
    0x32, 0x00, 0xC0,       // LD (C000),A
    0xD3, 0x40,             // OUT (40),A
    0xDB, 0x45, 0xE6, 0x01, // line: IN A,(45) : AND 1
    0x28, 0xEE,             // JR Z,main
    0xDB, 0x40,             // IN A,(40)
    0x32, 0x01, 0xC0,       // LD (C001),A
    0x18, 0xE7,             // JR main
    96,   80,   84,   8,    25, 4, 25, 25, 0, 9, 0x20, 0, 0, 0, 0, 0,
};
constexpr std::int64_t kFrame = H19Terminal::kFrameClocks60;

struct Desk {
  std::unique_ptr<H19Terminal> terminal = std::make_unique<H19Terminal>();
  std::int64_t clock = 0;

  Desk() {
    std::vector<std::uint8_t> program(H19Terminal::kProgramSize, 0);
    std::copy(std::begin(kProgram), std::end(kProgram), program.begin());
    std::vector<std::uint8_t> font(H19Terminal::kFontSize, 0);
    for (std::size_t line = 0; line < 10; ++line) {
      font['a' * 16 + line] = 0xF0;
      font['b' * 16 + line] = static_cast<std::uint8_t>(line);
    }
    std::vector<std::uint8_t> keys(H19Terminal::kKeyRomSize, 0);
    keys[H19Terminal::kKeyA] = 'a';
    keys[H19Terminal::kKeyA | 0x80] = 0x01;
    keys[H19Terminal::kKeyA | 0x100] = 'A';
    terminal->set_roms(program, font, keys);
    terminal->power_on();
    run(3 * kFrame);
  }
  void run(std::int64_t clocks) {
    clock += clocks;
    terminal->run_to(clock);
  }
  int press(H19Terminal::Key key) {
    terminal->press(key);
    run(kFrame);
    terminal->release();
    std::uint8_t value = 0;
    return terminal->take_sent(value) ? value : -1;
  }
};

} // namespace

TEST_CASE("H19: a key becomes the keyboard ROM's character and goes out on the line", "[h19]") {
  Desk desk;
  CHECK(desk.press(H19Terminal::kKeyA) == 'a');
  H19Terminal::Lines lines;
  lines.shift = true;
  desk.terminal->set_lines(lines);
  CHECK(desk.press(H19Terminal::kKeyA) == 'A');
  lines.shift = false;
  lines.control = true;
  desk.terminal->set_lines(lines);
  CHECK(desk.press(H19Terminal::kKeyA) == 0x01);
}

TEST_CASE("H19: a key repeats only with REPEAT", "[h19]") {
  Desk desk;
  const auto sent = [&] {
    int count = 0;
    desk.terminal->press(H19Terminal::kKeyA);
    for (int step = 0; step < 300; ++step) {
      desk.run(kFrame / 10);
      std::uint8_t value = 0;
      count += desk.terminal->take_sent(value) ? 1 : 0;
    }
    desk.terminal->release();
    return count;
  };
  CHECK(sent() == 1);
  H19Terminal::Lines lines;
  lines.repeat = true;
  desk.terminal->set_lines(lines);
  CHECK(sent() > 10);
}

TEST_CASE("H19: characters received are drawn, reversed with their high bit", "[h19]") {
  Desk desk;
  const auto dots = [&](int column, int line) {
    int value = 0;
    for (int dot = 0; dot < 8; ++dot) {
      value =
          value * 2 + desk.terminal->picture()[static_cast<std::size_t>(line * H19Terminal::kWidth + column * 8 + dot)];
    }
    return value;
  };
  desk.press(H19Terminal::kKeyA);
  desk.terminal->receive('b');
  desk.run(3 * kFrame);
  CHECK(desk.terminal->memory()[0] == 'a');
  CHECK(desk.terminal->memory()[1] == 'b');
  CHECK(dots(0, 0) == 0xF0);
  CHECK(dots(0, 9) == 0xF0);
  CHECK(dots(1, 7) == 7);
  desk.terminal->receive(static_cast<std::uint8_t>('b' | 0x80));
  desk.run(3 * kFrame);
  CHECK(dots(1, 7) == (7 ^ 0xFF));
}

TEST_CASE("H19: receive queues the character without losing the display high bit", "[h19]") {
  Desk desk;
  desk.terminal->receive(static_cast<std::uint8_t>('b'));
  desk.run(3 * kFrame);
  CHECK(desk.terminal->memory()[1] == 'b');
  desk.terminal->receive(static_cast<std::uint8_t>('b' | 0x80));
  desk.run(3 * kFrame);
  CHECK(desk.terminal->memory()[1] == static_cast<std::uint8_t>('b' | 0x80));
}

TEST_CASE("H19: display memory survives terminal reset", "[h19]") {
  Desk desk;
  desk.terminal->memory()[0] = 0x5A;
  desk.terminal->memory()[63] = 0xA5;
  desk.terminal->reset();
  CHECK(desk.terminal->memory()[0] == 0x5A);
  CHECK(desk.terminal->memory()[63] == 0xA5);
}

TEST_CASE("H19: a state round trip continues repeated keys alike", "[h19]") {
  Desk a;
  Desk b;
  H19Terminal::Lines lines;
  lines.repeat = true;
  a.terminal->set_lines(lines);
  b.terminal->set_lines(lines);
  a.terminal->press(H19Terminal::kKeyA);

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  a.terminal->sync_state(writer);
  auto reader = vitrine::emu::StateArchive::reader(state);
  b.terminal->sync_state(reader);
  reader.finish();

  const auto sent = [&](Desk& desk) {
    int count = 0;
    for (int step = 0; step < 300; ++step) {
      desk.run(kFrame / 10);
      std::uint8_t value = 0;
      count += desk.terminal->take_sent(value) ? 1 : 0;
    }
    return count;
  };
  CHECK(sent(a) == sent(b));
}
