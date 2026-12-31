// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Micro-Professor Plus: its commands, single steps, the tape, BASIC, Forth, the assembler, the printer and speech.

#include "cores/boards/tests/board_tests.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

// LD A,3; INC A; LD (F100),A; HALT
const std::vector<std::uint8_t> kProgram{0x3E, 0x03, 0x3C, 0x32, 0x00, 0xF1, 0x76};
constexpr int kStarted = 300;        // the greeting has moved in from the right
constexpr int kStartedPrinter = 600; // and has been printed

// A line as it is typed: * for SHIFT and 0, \n for ENTER.
void type(TestMachine& machine, std::string_view text) {
  constexpr int kHold = 6;
  constexpr int kGap = 10;
  for (const char c : text) {
    if (c == '\n') {
      machine.press({"Key Enter"}, kHold, kGap);
    } else if (c == ' ') {
      machine.press({"Key Space"}, kHold, kGap);
    } else if (c == '*') {
      machine.press({"Key Shift", "Key 0"}, kHold, kGap);
    } else {
      machine.press({std::string("Key ") + c}, kHold, kGap);
    }
  }
}
void control(TestMachine& machine, char letter) { machine.press({"Key Control", std::string("Key ") + letter}, 6, 10); }

// What the twenty places show; ~ for no character's shape. The cursor is a [.
std::string shown(TestMachine& machine) {
  std::string text;
  auto* display = machine.session().core().service<emu::MemoryDomains>()->find("Display");
  REQUIRE(display != nullptr);
  for (std::uint64_t place = 0; place < display->size(); ++place) {
    text.push_back(static_cast<char>(display->peek(place)));
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return shown(machine).find(text) != std::string::npos; }

} // namespace

TEST_CASE("Micro-Professor Plus memory, running and single steps", "[mpf1p]") {
  TestMachine machine("mpf1p", "");
  cores::testing::check_board(machine);
  machine.run(kStarted);
  CHECK(shown(machine) == "*****MPF-I-PLUS*****");
  type(machine, "MF000:3E 03 3C 32 00 F1 76\n");
  CHECK(machine.memory(0xF000, 7) == kProgram);
  type(machine, "MF000\n");
  machine.run(20);
  CHECK(shown(machine) == "<M>=F000 3E 03 3C 32");
  type(machine, "SF000\n");
  machine.run(20);
  CHECK(shows(machine, "F002"));
  CHECK(machine.peek(0xF100) == 0);
  type(machine, "GF000\n");
  machine.run(20);
  CHECK(machine.peek(0xF100) == 4);
  machine.press({"Key Reset"}); // out of the HALT
  machine.run(60);
  CHECK(shown(machine) == "*****MPF-I-PLUS*****");
}

TEST_CASE("Micro-Professor Plus programs from files", "[mpf1p]") {
  TestMachine machine("mpf1p", "");
  machine.insert("program", kProgram, "sum.bin");
  machine.run(kStarted);
  type(machine, "GF000\n");
  CHECK(machine.peek(0xF100) == 4);
}

TEST_CASE("Micro-Professor Plus's battery keeps the memory", "[mpf1p]") {
  for (const bool fitted : {true, false}) {
    TestMachine machine("mpf1p", "", {{"battery", fitted}});
    auto* battery = machine.session().core().service<emu::SaveRam>();
    REQUIRE((battery != nullptr) == fitted);
    machine.run(kStarted);
    type(machine, "MF000:3E 03 3C 32 00 F1 76\n"); // (a file would go in again with the power)
    REQUIRE(machine.memory(0xF000, 7) == kProgram);
    machine.press({"Power"});
    machine.run(kStarted);
    CHECK(shown(machine) == "*****MPF-I-PLUS*****");
    CHECK((machine.memory(0xF000, 7) == kProgram) == fitted);
    if (fitted) { // and into another session
      TestMachine later("mpf1p", "", {{"battery", true}});
      later.session().core().service<emu::SaveRam>()->load_save_ram(battery->save_ram());
      later.run(kStarted);
      CHECK(later.memory(0xF000, 7) == kProgram);
    }
  }
}

TEST_CASE("Micro-Professor Plus tapes", "[mpf1p]") {
  TestMachine writer("mpf1p", "");
  writer.insert("program", kProgram, "sum.bin");
  writer.run(kStarted);
  type(writer, "WF000 F006 PACE"); // a name has four letters
  const auto blank = writer.session().core().service<emu::TapeDeckStatus>()->blank_tape();
  REQUIRE(blank.has_value());
  writer.insert("tape", blank->image, "blank.csw");
  writer.press({"Record Tape"});
  type(writer, "\n");
  writer.run(60);
  CHECK(writer.run_until([&] { return shows(writer, "<W>="); }, 1500));
  writer.press({"Stop Tape"});
  const auto tape = writer.session().core().service<emu::MediaBay>()->written(writer.slot("tape"), 0);
  REQUIRE(tape.has_value());

  TestMachine reader("mpf1p", "");
  reader.insert("tape", tape->image, "sum.csw");
  reader.run(kStarted);
  type(reader, "LPACE\n");
  reader.press({"Play Tape"});
  CHECK(reader.run_until([&] { return reader.memory(0xF000, 7) == kProgram; }, 1500));
}

TEST_CASE("Micro-Professor Plus BASIC and Forth", "[mpf1p]") {
  TestMachine basic("mpf1p", "", {{"socket", std::string("basic")}});
  basic.run(kStarted);
  control(basic, 'B');
  basic.run(60);
  CHECK(shows(basic, "BASIC-IP"));
  type(basic, "\n");
  basic.run(100);
  type(basic, "PRINT 7*2\n");
  basic.run(10);
  CHECK(basic.run_until([&] { return shows(basic, "14"); }, 120));

  TestMachine forth("mpf1p", "", {{"socket", std::string("forth")}});
  forth.run(kStarted);
  control(forth, 'B');
  forth.run(60);
  type(forth, "\n");
  forth.run(60);
  CHECK(shows(forth, "OK"));
  type(forth, "7 2 * .\n");
  forth.run(60);
  CHECK(shows(forth, "14 OK"));
}

TEST_CASE("Micro-Professor Plus's line assembler", "[mpf1p]") {
  TestMachine machine("mpf1p", "");
  machine.run(kStarted);
  control(machine, 'L');
  machine.run(60);
  CHECK(shows(machine, "ORG"));
  type(machine, "\n");
  machine.run(60);
  CHECK(shows(machine, "OBJ"));
  type(machine, "\n");
  CHECK(machine.run_until([&] { return shows(machine, "F000 ["); }, 200));
  type(machine, " LD A,3\n");
  machine.run(60);
  CHECK(machine.memory(0xF000, 2) == std::vector<std::uint8_t>{0x3E, 0x03});
}

TEST_CASE("Micro-Professor Plus's printer lists memory", "[mpf1p]") {
  TestMachine machine("mpf1p", "", {{"printer", true}});
  machine.run(kStartedPrinter);
  type(machine, "M0.10\n");
  auto* printer = machine.session().core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  int dots = 0;
  std::size_t bytes = 0;
  for (int frame = 0; frame < 700; ++frame) {
    machine.run(1);
    for (const std::uint8_t row : printer->printed_dots()) {
      dots += std::popcount(row);
      ++bytes;
    }
  }
  CHECK(bytes % 18 == 0);
  CHECK(dots > 600); // seven lines, two of them empty
}

TEST_CASE("Micro-Professor Plus's speech board tells the time", "[mpf1p]") {
  TestMachine machine("mpf1p", "", {{"speech", true}});
  machine.run(kStarted);
  type(machine, "MF802:58\n"); // it speaks on the minute
  machine.run(30);
  type(machine, "G5000\n");
  machine.run(30);
  int loudest = 0;
  for (int frame = 0; frame < 400; ++frame) {
    machine.run(1);
    for (const auto sample : machine.session().core().audio().samples) {
      loudest = std::max(loudest, std::abs(static_cast<int>(sample)));
    }
  }
  CHECK(loudest > 3000);
  CHECK(machine.run_until([&] { return shows(machine, "AM"); }, 200));
}

TEST_CASE("Micro-Professor Plus replays exactly", "[mpf1p]") {
  TestMachine machine("mpf1p", "", {{"printer", true}, {"speech", true}});
  cores::testing::check_replay(machine, 700, [](int frame) -> std::vector<std::string> {
    static const std::vector<std::string> kKeys{"Key M", "Key 0", "Key .", "Key 8", "Key Enter"};
    const int since = frame - 500;
    const auto key = static_cast<std::size_t>(since < 0 ? 100 : since / 16);
    return since % 16 < 6 && key < kKeys.size() ? std::vector<std::string>{kKeys[key]} : std::vector<std::string>{};
  });
}
