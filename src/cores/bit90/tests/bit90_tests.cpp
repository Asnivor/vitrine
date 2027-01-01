// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Bit 90: both BASICs start and answer every key, a real machine's tape loads in real time and accelerated, a
// program is saved and comes back, a cartridge plays, the printer gets its bytes, the reset key keeps the program, and
// states replay.

#include "cores/shared/tests/test_machine.h"
#include "cores/shared/coleco_pad.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::ColecoPad;
using cores::ColecoSpinner;
using cores::testing::TestMachine;

const std::filesystem::path kDemo = cores::testing::kLocalData / "bit90/Demo.wav";
const std::filesystem::path kCartridges = cores::testing::kLocalData / "bit90/cartridges";
constexpr int kStart = 800; // the start-up picture's time, and more
constexpr std::uint16_t kNames = 0x1800;
constexpr std::size_t kColumns = 32;
constexpr std::size_t kRows = 24;

// Types on the machine's keys, shifted where the character is.
void type(TestMachine& machine, std::string_view text) {
  constexpr std::string_view kShifted = "!\"#$%&'()=~|{}+*_<>?";
  constexpr std::string_view kKeys = "123456789-^\\[];:@,./";
  for (const char character : text) {
    const auto shifted = kShifted.find(character);
    if (shifted != std::string_view::npos) {
      machine.press_shifted("Key Shift", std::string("Key ") + kKeys[shifted]);
    } else if (character == '\n') {
      machine.press({"Key Return"});
      machine.run(40);
    } else {
      machine.type(std::string(1, character));
    }
  }
}

std::string screen(TestMachine& machine) {
  std::string text;
  for (std::size_t at = 0; at < kRows * kColumns; ++at) {
    text += static_cast<char>(machine.peek(static_cast<std::uint16_t>(kNames + at), "VRAM"));
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

bool tape_runs(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

// Loads the tape that is in. How many frames it ran.
int load(TestMachine& machine) {
  type(machine, "LOAD\n");
  machine.type("Y");
  machine.press({"Play Tape"});
  int frames = 0;
  while (frames < 6000 && tape_runs(machine)) {
    machine.run(1);
    ++frames;
  }
  machine.run(60);
  return frames;
}

} // namespace

TEST_CASE("Bit 90 starts both BASICs and has every control (local)", "[bit90][local]") {
  TestMachine machine("bit90", "bit-90");
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(50.159).epsilon(0.0001));
  machine.run(kStart);
  CHECK(shows(machine, "BIT90 BASIC 3.1"));
  CHECK(shows(machine, "32760 BYTES FREE"));
  type(machine, "PRINT 6*7\n");
  CHECK(shows(machine, "42"));
  cores::testing::check_controls(machine);

  TestMachine old("bit90", "bit-90", {{"basic", std::string("3.0")}, {"ram_card", std::string("none")}});
  old.run(kStart);
  CHECK(shows(old, "BIT90 BASIC 3.0"));
  type(old, "PRINT FRE(0)\n");
  CHECK_FALSE(shows(old, "32"));
}

TEST_CASE("Bit 90: the steering wheel and roller make and show steps", "[bit90]") {
  constexpr int kFrame = 60000;
  ColecoSpinner wheel;
  wheel.turn(-3 * ColecoSpinner::kCounts);
  wheel.begin_frame(0, kFrame, 500);
  int wheel_steps = 0;
  bool wheel_before = false;
  std::uint8_t wheel_output = 0;
  for (int clock = 0; clock < kFrame; ++clock) {
    wheel.run(clock);
    const bool now = wheel.interrupt(clock);
    wheel_steps += now && !wheel_before ? 1 : 0;
    wheel_before = now;
    if (now) {
      wheel_output = wheel.on(ColecoPad::kIdle, clock);
    }
  }
  CHECK(wheel_steps == 3);
  CHECK(wheel_output == 0xCF);

  ColecoSpinner roller;
  roller.turn(-2 * ColecoSpinner::kCounts);
  roller.begin_frame(0, kFrame, 500);
  int roller_steps = 0;
  bool roller_before = false;
  for (int clock = 0; clock < kFrame; ++clock) {
    roller.run(clock);
    const bool now = roller.interrupt(clock);
    roller_steps += now && !roller_before ? 1 : 0;
    roller_before = now;
  }
  CHECK(roller_steps == 2);
  CHECK(roller.on(ColecoPad::kIdle, kFrame) == ColecoPad::kIdle);
}

TEST_CASE("Bit 90 offers the ColecoVision controller settings (local)", "[bit90][local]") {
  for (const char* controllers : {"hand", "super_action", "driving", "roller"}) {
    DYNAMIC_SECTION(controllers) {
      TestMachine machine("bit90", "bit-90", {{"controllers", std::string(controllers)}});
      CHECK(machine.session().controller().find_button("P1 Left").has_value());
      CHECK(machine.session().controller().find_button("P1 Turn Left").has_value());
      CHECK(machine.session().controller().find_axis("P1 Mouse X").has_value());
      CHECK(machine.session().controller().find_button("P1 Keypad 1").has_value());
    }
  }
}

TEST_CASE("Bit 90 keys give their characters and words (local)", "[bit90][local]") {
  TestMachine machine("bit90", "bit-90");
  machine.run(kStart);
  for (const std::string_view line :
       {"ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "0123456789-^\\", "[];:@,./!\"#$%&'()", "=~|{}+*_<>?"}) {
    INFO(line);
    type(machine, line);
    machine.run(5);
    CHECK(shows(machine, line));
    machine.press({"Key Rubout"});
    type(machine, "\n");
  }
  machine.press_shifted("Key Basic", "Key P");
  machine.run(5);
  CHECK(shows(machine, "PRINT"));
}

TEST_CASE("Bit 90 loads a real machine's tape in real time and accelerated (local)", "[bit90][local]") {
  std::vector<std::uint8_t> first;
  int real_time = 0;
  for (const bool accelerate : {false, true}) {
    TestMachine machine("bit90", "bit-90", {{"accelerate", accelerate}});
    machine.run(kStart);
    machine.insert_file("tape", kDemo);
    const int frames = load(machine);
    CHECK(shows(machine, "DEMO.B"));
    CHECK(shows(machine, "* END *"));
    const auto program = machine.memory(0x8004, 0x2F00);
    if (!accelerate) {
      first = program;
      real_time = frames;
      type(machine, "RUN\n");
      machine.run(300);
      CHECK(shows(machine, "SELECT NUMBER"));
    } else {
      CHECK(program == first);
      CHECK(frames * 3 < real_time);
    }
  }
}

TEST_CASE("Bit 90 saves a program that comes back (local)", "[bit90][local]") {
  TestMachine machine("bit90", "bit-90");
  machine.run(kStart);
  type(machine, "10 PRINT \"IT CAME BACK\"\nSAVE \"ONE\"\n");
  machine.insert("tape", machine.session().core().service<emu::TapeDeckStatus>()->blank_tape()->image, "blank.csw");
  machine.press({"Record Tape"});
  machine.type("Y");
  machine.run(600);
  machine.press({"Stop Tape"});
  machine.press({"Rewind Tape"});
  type(machine, "NEW\nHOME\n");
  CHECK_FALSE(shows(machine, "CAME"));
  load(machine);
  CHECK(shows(machine, "ONE.B"));
  type(machine, "RUN\n");
  CHECK(shows(machine, "IT CAME BACK"));
}

// Only version 3.0 drives the printer card by itself.
TEST_CASE("Bit 90 prints, and its reset key keeps the program (local)", "[bit90][local]") {
  TestMachine machine("bit90", "bit-90", {{"basic", std::string("3.0")}});
  machine.run(kStart);
  type(machine, "10 REM KEPT\n");
  machine.press({"Key Rst"});
  machine.run(kStart);
  type(machine, "LIST\n");
  CHECK(shows(machine, "REM KEPT"));

  std::string printed;
  type(machine, "20 FOR I=1 TO 42\n30 PRINT I\n40 NEXT I\nCOPY ON\nRUN");
  machine.press({"Key Return"});
  for (int frame = 0; frame < 300; ++frame) {
    const auto bytes = machine.session().core().service<emu::Printer>()->printed();
    printed.append(bytes.begin(), bytes.end());
    machine.run(1);
  }
  CHECK(printed.find("42") != std::string::npos);
}

TEST_CASE("Bit 90 plays a ColecoVision cartridge and replays (local)", "[bit90][local]") {
  TestMachine machine("bit90", "bit-90");
  machine.insert_file("cartridge", kCartridges / "frogger.col");
  machine.run(900);
  machine.press({"P1 Keypad 1"});
  machine.run(300);
  CHECK_FALSE(shows(machine, "BASIC"));
  cores::testing::check_replay(machine, 120, [](int frame) -> std::vector<std::string> {
    return frame % 20 < 4 ? std::vector<std::string>{"P1 Up"} : std::vector<std::string>{};
  });
}

TEST_CASE("Bit 90 replays a loading tape (local)", "[bit90][local]") {
  TestMachine machine("bit90", "bit-90");
  machine.run(kStart);
  machine.insert_file("tape", kDemo);
  type(machine, "LOAD\n");
  machine.type("Y");
  machine.press({"Play Tape"});
  machine.run(60);
  cores::testing::check_replay(machine, 60, [](int) { return std::vector<std::string>{}; });
}
