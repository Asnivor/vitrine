// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Micro-Professor: keying in, running and stepping, the tape, BASIC, and the three add-on boards.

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
using cores::testing::digits_shown;
using cores::testing::press_keys;
using cores::testing::TestMachine;

// LD A,3; INC A; LD (1900),A; HALT
const std::vector<std::uint8_t> kProgram{0x3E, 0x03, 0x3C, 0x32, 0x00, 0x19, 0x76};
constexpr int kStarted = 100; // the greeting has moved in from the right

// The add-on boards beep at each key.
void press_slowly(TestMachine& machine, std::string_view keys) { press_keys(machine, keys, 6, 12); }

// The loudest sample of so many frames.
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

TEST_CASE("Micro-Professor keys, display and single steps", "[mpf1]") {
  for (const std::string model : {"mpf1", "mpf1b"}) {
    INFO(model);
    TestMachine machine("mpf1", model);
    cores::testing::check_board(machine);
    machine.run(kStarted);
    press_keys(machine, "ADDR 1 8 0 0 DATA 3 E + 0 3 + 3 C + 3 2 + 0 0 + 1 9 + 7 6");
    CHECK(machine.memory(0x1800, 7) == kProgram);
    press_keys(machine, "ADDR 1 8 0 0 STEP");
    machine.run(10);
    CHECK(digits_shown(machine) == "18023C");
    press_keys(machine, "STEP");
    machine.run(10);
    CHECK(digits_shown(machine) == "180332");
    CHECK(machine.peek(0x1900) == 0);
    press_keys(machine, "GO");
    CHECK(machine.peek(0x1900) == 4);
    press_keys(machine, "MONI"); // out of the HALT
    machine.run(10);
    CHECK(digits_shown(machine) == "180700");
  }
}

TEST_CASE("Micro-Professor programs from files start with PC and GO", "[mpf1]") {
  TestMachine machine("mpf1", "mpf1b");
  machine.insert("program", kProgram, "sum.bin");
  machine.run(kStarted);
  press_keys(machine, "PC GO");
  CHECK(machine.peek(0x1900) == 4);
}

TEST_CASE("Micro-Professor tapes", "[mpf1]") {
  TestMachine writer("mpf1", "mpf1b");
  writer.insert("program", kProgram, "sum.bin");
  writer.run(kStarted);
  const auto keys = [](TestMachine& machine, std::string_view first, std::string_view rest) {
    machine.press({std::string("Key ") + std::string(first)}, 5, 5);
    press_keys(machine, rest);
  };
  keys(writer, "TAPE WR", "1 2 3 4 + 1 8 0 0 + 1 8 0 6");
  const auto blank = writer.session().core().service<emu::TapeDeckStatus>()->blank_tape();
  REQUIRE(blank.has_value());
  writer.insert("tape", blank->image, "blank.csw");
  writer.press({"Record Tape"});
  press_keys(writer, "GO");
  writer.run(700); // eight seconds of tone, the bytes at 165 baud, more tone
  CHECK(digits_shown(writer) == "180676"); // it shows the last byte once it has written them all
  writer.press({"Stop Tape"});
  const auto tape = writer.session().core().service<emu::MediaBay>()->written(writer.slot("tape"), 0);
  REQUIRE(tape.has_value());

  TestMachine reader("mpf1", "mpf1b");
  reader.insert("tape", tape->image, "sum.csw");
  reader.run(kStarted);
  keys(reader, "TAPE RD", "1 2 3 4 GO");
  reader.press({"Play Tape"});
  CHECK(reader.run_until([&] { return reader.memory(0x1800, 7) == kProgram; }, 900));
}

TEST_CASE("Micro-Professor BASIC", "[mpf1]") {
  TestMachine monitor_b("mpf1", "mpf1b");
  monitor_b.run(kStarted);
  press_slowly(monitor_b, "ADDR 0 8 0 0 GO");
  monitor_b.run(30);
  CHECK(digits_shown(monitor_b) == "bA51C ");
  TestMachine socket("mpf1", "mpf1", {{"socket", std::string("basic")}});
  socket.run(kStarted);
  press_slowly(socket, "ADDR 2 0 0 0 GO");
  socket.run(30);
  CHECK(digits_shown(socket) == "bA51C ");
}

TEST_CASE("Micro-Professor's printer lists a program", "[mpf1]") {
  TestMachine machine("mpf1", "mpf1b", {{"printer", true}});
  machine.run(kStarted);
  press_slowly(machine, "ADDR 6 0 0 0 GO");
  machine.run(20);
  press_slowly(machine, "0 0 0 0 + 0 0 0 4 + 0 0 0 0 GO");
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
  CHECK(dots > 300); // three lines of characters
}

TEST_CASE("Micro-Professor's speech board speaks", "[mpf1]") {
  TestMachine machine("mpf1", "mpf1b", {{"speech", true}});
  machine.run(kStarted);
  press_slowly(machine, "ADDR 5 1 D C GO"); // its own test, all its words one after the other
  CHECK(loudest(machine, 120) > 3000);
}

TEST_CASE("Micro-Professor's sound board plays from the keys", "[mpf1]") {
  TestMachine machine("mpf1", "mpf1b", {{"sound_board", true}});
  machine.run(kStarted);
  press_slowly(machine, "ADDR C 2 0 0 GO"); // the piano
  machine.run(60);
  CHECK(loudest(machine, 30) < 200);
  press_keys(machine, "5", 10, 0);
  CHECK(loudest(machine, 30) > 1000);
}

TEST_CASE("Micro-Professor replays exactly", "[mpf1]") {
  TestMachine machine("mpf1", "mpf1b", {{"printer", true}, {"speech", true}, {"sound_board", true}});
  cores::testing::check_replay(machine, 200, [](int frame) -> std::vector<std::string> {
    static const std::vector<std::string> kKeys{"Key ADDR", "Key 6", "Key 5", "Key 0", "Key 0", "Key GO"};
    const int since = frame - 60;
    const auto key = static_cast<std::size_t>(since < 0 ? 100 : since / 14);
    return since % 14 < 6 && key < kKeys.size() ? std::vector<std::string>{kKeys[key]} : std::vector<std::string>{};
  });
}
