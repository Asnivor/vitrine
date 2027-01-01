// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The LSI Octopus with its local ROM and system disks: a system on each processor, and states. Its hardware is tested
// by tests/roms/octopus, which needs neither.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kDisks = cores::testing::kLocalData / "octopus";
constexpr int kStartFrames = 900; // the ROM's own test and the system's start
constexpr int kPromptFrames = 150;

// Whether the display's memory has this text somewhere.
bool shows(TestMachine& machine, std::string_view text) {
  constexpr std::size_t kCells = 0x1000;
  std::size_t found = 0;
  for (std::size_t cell = 0; cell < kCells && found < text.size(); ++cell) {
    const char character = static_cast<char>(machine.peek(static_cast<std::uint16_t>(cell), "Video RAM"));
    found = character == text[found] ? found + 1 : character == text[0] ? 1 : 0;
  }
  return found == text.size();
}

} // namespace

TEST_CASE("Octopus: MS-DOS starts, answers the keyboard, and every key is bound", "[octopus][local]") {
  TestMachine machine("octopus", "octopus");
  machine.insert_file("drive_a", kDisks / "octmsdos.imd");
  CHECK(machine.run_until([&] { return shows(machine, "Command v. 2.11"); }, kStartFrames));
  machine.run(kPromptFrames);
  machine.type("VER");
  machine.press({"Key Enter"});
  CHECK(machine.run_until([&] { return shows(machine, "MS-DOS Version  2.11"); }, 200));
  cores::testing::check_controls(machine);
}

TEST_CASE("Octopus: MS-DOS prints on both ports", "[octopus][local]") {
  TestMachine machine("octopus", "octopus");
  machine.insert_file("drive_a", kDisks / "octmsdos.imd");
  CHECK(machine.run_until([&] { return shows(machine, "Command v. 2.11"); }, kStartFrames));
  machine.run(kPromptFrames);
  const auto* printer = machine.session().core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  for (const char* device : {"PRN", "AUX"}) { // the parallel port and the first serial one
    CAPTURE(device);
    machine.type("ECHO HELLO");
    machine.press_shifted("Key Shift", "Key .");
    machine.type(device);
    std::string text;
    for (int frame = 0; frame < 400; ++frame) {
      frame < 4 ? machine.press({"Key Enter"}, 1, 0) : machine.run(1);
      const auto printed = printer->printed();
      text.append(printed.begin(), printed.end());
    }
    CHECK(text == "hello\r\n");
  }
}

TEST_CASE("Octopus: a Z80 program runs under CP/M and gives the bus back", "[octopus][local]") {
  TestMachine machine("octopus", "octopus");
  machine.insert_file("drive_a", kDisks / "octdiag.imd");
  CHECK(machine.run_until([&] { return shows(machine, "CP/M 86-80 Plus"); }, kStartFrames));
  machine.run(kPromptFrames);
  machine.type("TESTUNE");
  machine.press({"Key Enter"});
  machine.run(400);
  CHECK_FALSE(shows(machine, " STOP"));
  machine.press({"Key Space"}); // which ends its rising notes
  CHECK(machine.run_until([&] { return shows(machine, " STOP"); }, 600));
}

TEST_CASE("Octopus: states replay while a system loads", "[octopus][local]") {
  TestMachine machine("octopus", "octopus");
  machine.insert_file("drive_a", kDisks / "octmsdos.imd");
  machine.run(250);
  cores::testing::check_replay(machine, 200, [](int) { return std::vector<std::string>{}; });
}
