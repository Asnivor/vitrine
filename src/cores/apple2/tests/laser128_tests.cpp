// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/apple2/laser128.h"
#include "cores/apple2/ports.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::apple2::LaserBoard;
using cores::testing::TestMachine;

namespace {

// The 40-column text page, a line for each row, without the inverse and flashing marks.
std::string screen(TestMachine& machine) {
  std::string text;
  for (int row = 0; row < 24; ++row) {
    const auto start = static_cast<std::uint16_t>(0x400 + (row & 7) * 0x80 + (row >> 3) * 40);
    for (const auto code : machine.memory(start, 40)) {
      const char c = static_cast<char>(code & 0x7F);
      text += c < ' ' ? static_cast<char>(c + 0x40) : c;
    }
    text += '\n';
  }
  return text;
}

bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

// To BASIC, with capitals.
void start_basic(TestMachine& machine) {
  machine.run(150);
  machine.press({"Reset"});
  machine.run(60);
  REQUIRE(shows(machine, "]"));
  machine.press({"Key Caps Lock"});
}

void type(TestMachine& machine, std::string_view text) {
  for (const char c : text) {
    switch (c) {
    case '\n':
      machine.press({"Key Return"});
      break;
    case '#':
      machine.press_shifted("Key Shift", "Key 3");
      break;
    case '"':
      machine.press_shifted("Key Shift", "Key Quote");
      break;
    case '*':
      machine.press({"Key Pad *"});
      break;
    default:
      machine.type(std::string_view(&c, 1));
      break;
    }
  }
}

// What the printer gets from the moment Return goes down.
std::string printed_after_return(TestMachine& machine, int frames) {
  std::string paper;
  for (int frame = 0; frame < frames; ++frame) {
    if (frame < 4) {
      machine.press({"Key Return"}, 1, 0);
    } else {
      machine.run(1);
    }
    for (const auto byte : machine.session().core().service<emu::Printer>()->printed()) {
      paper += static_cast<char>(byte);
    }
  }
  return paper;
}

} // namespace

TEST_CASE("The mouse of a IIc or a Laser 128 steps its lines", "[apple2][laser128]") {
  cores::apple2::Mouse mouse;
  mouse.enabled = true;
  mouse.move(2, -1);
  mouse.tick();
  CHECK(mouse.x.step);
  CHECK(mouse.x.direction);
  CHECK(mouse.y.direction); // up
  CHECK(mouse.irq);         // the rising edge, as chosen
  mouse.clear();
  mouse.tick();
  CHECK_FALSE(mouse.x.step);
  CHECK_FALSE(mouse.irq); // the falling one
  CHECK(mouse.y.step);    // no more steps to make there
  mouse.tick();
  CHECK_FALSE(mouse.x.step);
}

TEST_CASE("The memory expansion moves on by itself", "[apple2][laser128]") {
  constexpr std::size_t kSize = 256 * 1024;
  cores::apple2::MemoryExpansion memory(kSize);
  memory.write(0, 0xFF);
  memory.write(1, 0x12);
  memory.write(2, 0x01);
  memory.write(3, 0x5A);
  memory.write(3, 0xA5);
  CHECK(memory.ram()[0x112FF] == 0x5A);
  CHECK(memory.ram()[0x11300] == 0xA5);
  CHECK(memory.read(0) == 0x01);
  CHECK(memory.read(1) == 0x13);
  CHECK(memory.read(2) == 0xF1); // twenty bits: the rest are high
  memory.write(2, 0x04);
  CHECK(memory.read(3) == 0xFF); // beyond what is fitted
}

TEST_CASE("A serial printer drops the eighth bit until it is asked for it", "[apple2][laser128]") {
  cores::apple2::SerialPrinter printer;
  CHECK(printer.receive(0xC1) == 'A');
  for (const int code : {0x9B, 0xDA, 0x80, 0xA0}) {
    printer.receive(static_cast<std::uint8_t>(code));
  }
  CHECK(printer.receive(0xC1) == 0xC1);
  for (const int code : {0x1B, 0x44, 0x00, 0x20}) {
    printer.receive(static_cast<std::uint8_t>(code));
  }
  CHECK(printer.receive(0xC1) == 'A');
}

TEST_CASE("The Laser 128's ports share C800 to CFFF", "[apple2][laser128]") {
  std::vector<std::uint8_t> rom(0x8000);
  rom[0x4100] = 0x11; // slot 1's page for a parallel printer
  rom[0x5100] = 0x12; // and for a serial one
  rom[0x4500] = 0x15;
  rom[0x4700] = 0x17;
  rom[0x4800] = 0x81;
  rom[0x5800] = 0x82;
  rom[0x6800] = 0x86; // slot 6's on the first hardware
  rom[0x7800] = 0x87; // and on the later
  constexpr std::uint8_t kFloating = 0x55;

  LaserBoard first(LaserBoard::Kind::First, rom, false);
  LaserBoard later(LaserBoard::Kind::Later, rom, true);
  LaserBoard ex2(LaserBoard::Kind::Ex2, rom, true);
  CHECK(first.peek(0xC100, kFloating) == 0x12);
  CHECK(later.peek(0xC100, kFloating) == 0x11);
  CHECK(first.peek(0xC500, kFloating) == kFloating);
  CHECK(later.peek(0xC500, kFloating) == 0x15);
  CHECK(later.peek(0xC700, kFloating) == kFloating);
  CHECK(ex2.peek(0xC700, kFloating) == 0x17);

  CHECK(later.peek(0xC800, kFloating) == kFloating);
  later.touch(0xC100, 0);
  later.touch(0xC200, 0); // the first keeps it
  CHECK(later.peek(0xC800, kFloating) == 0x81);
  later.touch(0xCFFF, 0);
  later.touch(0xC600, 0);
  CHECK(later.peek(0xC800, kFloating) == 0x87);
  first.touch(0xC600, 0);
  CHECK(first.peek(0xC800, kFloating) == 0x86);
}

TEST_CASE("The Laser 128EX runs at three speeds, and slowly at its slow ports", "[apple2][laser128]") {
  const std::vector<std::uint8_t> rom(0x8000);
  LaserBoard plain(LaserBoard::Kind::Later, rom, true);
  plain.set_speed(0xC0);
  CHECK(plain.clocks_per_cycle(0) == 0);

  LaserBoard ex(LaserBoard::Kind::Ex, rom, true);
  CHECK(ex.clocks_per_cycle(0) == 0);
  ex.set_speed(0x80);
  CHECK(ex.clocks_per_cycle(0) == 6);
  ex.set_speed(0xC0);
  CHECK(ex.clocks_per_cycle(0) == 4);
  ex.slow_down(5, 0);
  CHECK(ex.clocks_per_cycle(0) == 4);
  ex.slow_down(6, 0);
  CHECK(ex.clocks_per_cycle(0) == 0);
  CHECK(ex.clocks_per_cycle(14'318'182 / 19) == 4); // 52 ms later
  ex.drive(true);
  CHECK(ex.clocks_per_cycle(14'318'182) == 0);
}

TEST_CASE("The Laser 128EX/2's clock takes a register and then its value", "[apple2][laser128]") {
  const std::vector<std::uint8_t> rom(0x8000);
  LaserBoard board(LaserBoard::Kind::Ex2, rom, true);
  const auto read = [&](std::uint8_t reg) {
    static_cast<void>(board.read_clock());
    board.write_clock(reg);
    return board.read_clock();
  };
  CHECK(read(6) == 1); // the 11th
  CHECK(read(7) == 1);
  CHECK(read(10) == 9); // 89
  CHECK(read(11) == 8);
  static_cast<void>(board.read_clock());
  board.write_clock(2);
  board.write_clock(5);
  CHECK(read(2) == 5);
}

TEST_CASE("Each Laser 128 starts with VTech's own ROM (local)", "[apple2][laser128]") {
  struct Case {
    const char* model;
    const char* rom;
    const char* text;
  };
  for (const auto& [model, rom, text] : {Case{"Laser128", "860801", "LASER 128"},
                                         {"Laser128", "3.3", "ROM Version 3.3"},
                                         {"Laser128", "Automatic", "ROM Version 4.3"},
                                         {"Laser128EX", "4.5", "Version 4.5"},
                                         {"Laser128EX", "Automatic", "Version 6.0"},
                                         {"Laser128EX2", "Automatic", "Version 6.1"}}) {
    INFO(model << " " << rom);
    TestMachine machine("apple2", model, {{"laser_rom", std::string(rom)}});
    const std::string wanted = text;
    CHECK(machine.run_until([&] { return shows(machine, wanted); }, 200));
  }
}

TEST_CASE("The Laser 128's own keyboard, BASIC and printers (local)", "[apple2][laser128]") {
  for (const bool parallel : {true, false}) {
    INFO((parallel ? "parallel" : "serial"));
    TestMachine machine("apple2", "Laser128", {{"printer", std::string(parallel ? "Parallel" : "Serial")}});
    start_basic(machine);
    type(machine, "PRINT 6*7\n");
    machine.run(20);
    CHECK(shows(machine, "]PRINT 6*7"));
    CHECK(shows(machine, "\n42 "));
    type(machine, "PR#1\n");
    machine.run(20);
    type(machine, "PRINT \"ON PAPER\"");
    const auto paper = printed_after_return(machine, 200);
    INFO(paper);
    CHECK(paper.find("ON PAPER\r") != std::string::npos);
  }
}

TEST_CASE("The Laser 128EX's 3 key makes it faster (local)", "[apple2][laser128]") {
  const auto frames_to_count = [](bool fast) {
    TestMachine machine("apple2", "Laser128EX");
    if (fast) {
      machine.press({"Key 3"}, 150, 0);
    } else {
      machine.run(150); // later on, a reset only looks for a disk again
    }
    machine.press({"Reset"});
    machine.run(60);
    machine.press({"Key Caps Lock"});
    if (fast) { // the keys of the start, before the prompt's line
      type(machine, "\n");
    }
    type(machine, "FOR I");
    machine.press({"Key Equals"});
    type(machine, "1 TO 2000");
    machine.press_shifted("Key Shift", "Key Semicolon");
    type(machine, "NEXT");
    machine.press_shifted("Key Shift", "Key Semicolon");
    type(machine, "PRINT \"DONE\"\n");
    int frames = 0;
    while (!shows(machine, "\nDONE") && frames < 600) {
      machine.run(1);
      ++frames;
    }
    INFO(screen(machine));
    CHECK(shows(machine, "\nDONE"));
    return frames;
  };
  const int slow = frames_to_count(false);
  const int fast = frames_to_count(true);
  INFO(slow << " and " << fast);
  CHECK(slow > 100);
  CHECK(slow < 600);
  CHECK(fast * 5 < slow * 2);
}

TEST_CASE("The Laser 128EX/2's control panel shows its clock (local)", "[apple2][laser128]") {
  TestMachine machine("apple2", "Laser128EX2");
  machine.press({"Key P"}, 300, 4);
  REQUIRE(machine.run_until([&] { return shows(machine, "Date and Time"); }, 200));
  machine.run(60);
  machine.press({"Key 6"});
  machine.run(60);
  INFO(screen(machine));
  CHECK(machine.run_until([&] { return shows(machine, "1/11/89"); }, 200));
}

TEST_CASE("The Laser 128 and the IIc play back from a state (local)", "[apple2][laser128]") {
  for (const char* model : {"Laser128EX2", "IIc"}) {
    INFO(model);
    const std::string rom = "4"; // the IIc's with the memory expansion
    TestMachine machine("apple2", model, {{"expansion", std::string("256")}, {"iic_rom", rom}});
    machine.run(60);
    cores::testing::check_replay(machine, 240, [](int frame) {
      return frame % 40 < 4 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
    });
  }
}
