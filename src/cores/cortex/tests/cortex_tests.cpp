// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Powertran Cortex: BASIC runs a program, CDOS and MDEX load from their disks, and states replay.

#include "cores/cortex/tape_modem.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kDisks = cores::testing::kLocalData / "oddities/software/cortex";

// The video RAM as text: the character codes are ASCII.
std::string video_text(TestMachine& machine) {
  constexpr int kNames = 0x400;
  constexpr int kEnd = 0x7C0;
  std::string text;
  for (int address = kNames; address < kEnd; ++address) {
    const int code = machine.peek(static_cast<std::uint16_t>(address), "Video RAM") & 0x7F;
    text += code >= 0x20 ? static_cast<char>(code) : ' ';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) {
  return video_text(machine).find(text) != std::string::npos;
}

} // namespace

TEST_CASE("Cortex: the modem tells its own tones apart", "[cortex]") {
  constexpr int kClockHz = 3'000'000;
  constexpr int kStep = 25;
  cores::cortex::TapeModem out(kClockHz);
  cores::cortex::TapeModem in(kClockHz);
  std::int64_t now = 0;
  for (const bool mark : {true, false, true, true, false, false, true}) {
    bool heard = !mark;
    for (int half_wave = 0; half_wave < 16; ++half_wave) {
      out.oscillate(mark);
      for (int step = 0; step < kClockHz / 4800 / kStep; ++step) {
        now += kStep;
        heard = in.playback(out.record(), now);
      }
    }
    CHECK(heard == mark);
  }
}

TEST_CASE("Cortex: BASIC runs a program (local)", "[cortex]") {
  TestMachine machine("cortex", "cortex");
  machine.run(150);
  INFO(video_text(machine));
  CHECK(shows(machine, "BASIC"));
  machine.type("10 PRINT 45-3\n");
  machine.type("RUN\n");
  machine.run(50);
  INFO(video_text(machine));
  CHECK(shows(machine, "42"));
}

TEST_CASE("Cortex: Forth starts (local)", "[cortex]") {
  TestMachine machine("cortex", "cortex", {{"rom", std::string("forth")}});
  machine.run(200);
  INFO(video_text(machine));
  CHECK(machine.lit_pixels() > 100);
}

TEST_CASE("Cortex: CDOS loads from a disk (local)", "[cortex]") {
  TestMachine machine("cortex", "cortex");
  machine.insert_file("disk0", kDisks / "CDOS 1.20 Master Release.dsk");
  machine.run(150);
  machine.type("BOOT\n");
  machine.run(500);
  INFO(video_text(machine));
  CHECK(shows(machine, "CORTEX DISK OPERATING SYSTEM 1.20"));
}

TEST_CASE("Cortex: a program goes to tape and comes back (local)", "[cortex]") {
  TestMachine machine("cortex", "cortex");
  const auto type_name = [&](const char* command) {
    machine.type(command);
    machine.press_shifted("Key Shift", "Key 2");
    machine.type("T");
    machine.press_shifted("Key Shift", "Key 2");
    machine.type("\n");
    machine.run(100);
  };
  machine.run(150);
  machine.type("10 PRINT 45-3\n");
  machine.press({"Record Tape"});
  type_name("SAVE ");
  machine.type("N"); // run by itself?
  machine.run(100);
  machine.type("Y"); // cassette ready?
  machine.run(900);
  machine.press({"Stop Tape"});
  machine.type("NEW\n");
  machine.run(50);
  machine.press({"Rewind Tape"});
  type_name("LOAD ");
  machine.type("Y");
  machine.press({"Play Tape"});
  machine.run(900);
  machine.type("RUN\n");
  machine.run(50);
  INFO(screen_text(machine));
  CHECK(shows(machine, "42"));
}

TEST_CASE("Cortex: states replay (local)", "[cortex]") {
  TestMachine machine("cortex", "cortex");
  machine.insert_file("disk0", kDisks / "CDOS 1.20 Master Release.dsk");
  machine.run(150);
  machine.type("BOOT\n");
  cores::testing::check_replay(machine, 200, [](int frame) {
    return frame % 20 < 5 ? std::vector<std::string>{"Key D"} : std::vector<std::string>{};
  });
}

TEST_CASE("Cortex: every control exists once (local)", "[cortex]") {
  TestMachine machine("cortex", "cortex");
  cores::testing::check_controls(machine);
}
