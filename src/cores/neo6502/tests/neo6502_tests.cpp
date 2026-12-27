// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Neo6502 as a whole: BASIC, programs that start by themselves from a stick, what a program sees of the keyboard,
// the gamepad and the mouse, the sound, and states.

#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

constexpr int kSecond = 60;
constexpr std::uint32_t kNotes = 0xF000; // above BASIC's memory and below the calls'

// LDA #&5A: STA &F000: BRA itself, for &6000
const std::vector<std::uint8_t> kMark{3, 'N', 'E',  'O',  0,    0,    0x00, 0x60, 0,    0x00, 0x60,
                                      7, 0,   0x00, 0xA9, 0x5A, 0x8D, 0x00, 0xF0, 0x80, 0xFE};

std::vector<std::uint8_t> bytes(std::string_view text) { return {text.begin(), text.end()}; }

int ram(TestMachine& machine, std::uint32_t address) {
  auto* memory = machine.session().core().service<emu::MemoryDomains>()->find("RAM");
  REQUIRE(memory != nullptr);
  return memory->peek(address);
}

void type(TestMachine& machine, std::string_view text) {
  host::Typist typist(machine.session().core(), "neo6502");
  typist.type(text);
  while (typist.busy()) {
    auto input = machine.session().make_input();
    typist.fill(input);
    machine.session().run_frame(input);
  }
}

int loudest(TestMachine& machine, int frames) {
  int most = 0;
  for (int frame = 0; frame < frames; ++frame) {
    machine.run(1);
    for (const auto sample : machine.session().core().audio().samples) {
      most = std::max(most, std::abs(static_cast<int>(sample)));
    }
  }
  return most;
}

} // namespace

TEST_CASE("Neo6502: BASIC starts and takes what is typed", "[neo6502]") {
  TestMachine machine("neo6502", "");
  check_controls(machine);
  machine.run(3 * kSecond);
  CHECK(machine.lit_pixels() > 200);
  type(machine, "poke $F000,6*7\n");
  machine.run(10);
  CHECK(ram(machine, kNotes) == 42);
  // The marks above the digits, which a shift gives
  type(machine, "a$=\"@#(\":poke $F001,asc(a$)\n");
  machine.run(10);
  CHECK(ram(machine, kNotes + 1) == '@');
}

TEST_CASE("Neo6502: programs start from a stick by themselves", "[neo6502]") {
  SECTION("a BASIC program that has just been saved") {
    TestMachine machine("neo6502", "");
    const std::vector<emu::NamedFile> files{{"mark.neo", kMark}, {"autostart.bas", {}}};
    machine.insert("usb", *machine.session().core().service<emu::MediaBay>()->merge_files(0, files), "stick.img");
    machine.run(3 * kSecond);
    type(machine, "new\n10 poke $F000,42\n20 goto 20\nsave \"autostart.bas\"\n");
    machine.run(kSecond / 2);
    CHECK(ram(machine, kNotes) == 0);
    machine.press({"Reset"});
    CHECK(machine.run_until([&] { return ram(machine, kNotes) == 42; }, 6 * kSecond));
  }
  SECTION("machine code") {
    TestMachine machine("neo6502", "");
    machine.insert("usb", kMark, "mark.neo");
    CHECK(machine.run_until([&] { return ram(machine, kNotes) == 0x5A; }, 6 * kSecond));
  }
}

TEST_CASE("Neo6502: the keyboard, the gamepad and the mouse reach a program", "[neo6502]") {
  // Calls 7,1 (the gamepad with the keys that do the same) and 11,3 (the mouse) in machine code
  const std::vector<std::uint8_t> code{
      0xA9, 0x01, 0x8D, 0x01, 0xFF, 0xA9, 0x07, 0x8D, 0x00, 0xFF,             // LDA #1: STA &FF01: LDA #7: STA &FF00
      0xAD, 0x04, 0xFF, 0x8D, 0x00, 0xF0,                                     // LDA &FF04: STA &F000
      0xA9, 0x03, 0x8D, 0x01, 0xFF, 0xA9, 0x0B, 0x8D, 0x00, 0xFF,             // the mouse
      0xAD, 0x04, 0xFF, 0x8D, 0x01, 0xF0, 0xAD, 0x08, 0xFF, 0x8D, 0x02, 0xF0, // its x and buttons
      0xA9, 0x01, 0x8D, 0x03, 0xF0, 0x80, 0xD3};                              // a mark, and again
  std::vector<std::uint8_t> program{3, 'N', 'E', 'O', 0, 0, 0x00, 0x60, 0, 0x00, 0x60};
  program.push_back(static_cast<std::uint8_t>(code.size()));
  program.insert(program.end(), {0, 0});
  program.insert(program.end(), code.begin(), code.end());
  TestMachine machine("neo6502", "");
  machine.insert("usb", program, "input.neo");
  REQUIRE(machine.run_until([&] { return ram(machine, kNotes + 3) == 1; }, 6 * kSecond));
  machine.run(4);
  CHECK(ram(machine, kNotes) == 0);
  machine.press({"P1 Left"}, 10, 0);
  CHECK(ram(machine, kNotes) == 1);
  machine.press({"P1 Up", "P1 A"}, 10, 0);
  CHECK(ram(machine, kNotes) == (4 | 16));
  machine.press({"Key A"}, 10, 0);
  CHECK(ram(machine, kNotes) == 1);
  machine.press({"P1 Mouse Right"}, 10, 0);
  CHECK(ram(machine, kNotes + 2) == 2);
  machine.run(10);
  CHECK(ram(machine, kNotes) == 0);
  CHECK(ram(machine, kNotes + 2) == 0);
}

TEST_CASE("Neo6502: sound comes out", "[neo6502]") {
  TestMachine machine("neo6502", "");
  machine.run(3 * kSecond);
  type(machine, "sound 0,440,100\n");
  CHECK(loudest(machine, kSecond / 2) > 1000);
}

TEST_CASE("Neo6502: BASIC reads the stick's files and writes to them", "[neo6502]") {
  const auto data = bytes("abc");
  const std::vector<emu::NamedFile> files{{"data.bin", data}, {"autostart.bas", {}}};
  TestMachine machine("neo6502", "");
  const auto stick = machine.session().core().service<emu::MediaBay>()->merge_files(0, files);
  REQUIRE(stick);
  machine.insert("usb", *stick, "stick.img");
  machine.run(3 * kSecond);
  // The firmware leaves the empty start file open, until NEW
  type(machine, "new\nload \"data.bin\",$F000\nsave \"copy.bin\",$F000,3\nload \"copy.bin\",$F010\n");
  machine.run(kSecond / 2);
  CHECK(ram(machine, kNotes + 0x12) == 'c');
}

TEST_CASE("Neo6502: a state comes back exactly", "[neo6502]") {
  TestMachine machine("neo6502", "");
  machine.run(3 * kSecond);
  type(machine, "10 repeat\n20 ink rand(7)+1:print rand(1000);\n30 line rand(320),rand(240) to 160,120\n"
                "40 sound 0,rand(800)+100,5:poke $F000,42\n50 until false\nrun\n");
  machine.run(kSecond);
  REQUIRE(ram(machine, kNotes) == 42);
  cores::testing::check_replay(machine, 6 * kSecond, [](int frame) {
    return frame % 40 < 8 ? std::vector<std::string>{"Key A", "P1 Up"} : std::vector<std::string>{};
  });
}
