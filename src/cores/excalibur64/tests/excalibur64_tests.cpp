// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Excalibur 64: BASIC starts and answers every key, a program is saved to tape and comes back in real time and
// accelerated, CP/M starts and runs a game from the second drive, a file is written, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kLocal = cores::testing::kLocalData / "asia";
const std::filesystem::path kSystemDisk = kLocal / "sl/excalibur64/boot/excalibur_cpm_system.dsk";
const std::filesystem::path kGameDisk =
    kLocal / "t/Cross Chase (2020-04-02)(Caruso, Fabrizio)/Cross Chase (2020-04-02)(Caruso, Fabrizio).img";

void type(TestMachine& machine, std::string_view text) {
  constexpr std::string_view kShifted = "!@#$%^&*()_+{}:\"<>?";
  constexpr std::string_view kKeys = "1234567890-=[];',./";
  for (const char character : text) {
    const auto shifted = kShifted.find(character);
    if (shifted != std::string_view::npos) {
      machine.press_shifted("Key Shift", std::string("Key ") + kKeys[shifted]);
    } else if (character >= 'A' && character <= 'Z') {
      machine.press_shifted("Key Shift", std::string("Key ") + character);
    } else if (character >= 'a' && character <= 'z') {
      machine.press({std::string("Key ") + static_cast<char>(character - 'a' + 'A')});
    } else if (character == '\n') {
      machine.press({"Key Return"});
    } else {
      machine.type(std::string(1, character));
    }
  }
}

// All of the screen's memory as text: 2048 characters.
std::string screen(TestMachine& machine) {
  std::string text;
  for (std::uint16_t at = 0; at < 0x800; ++at) {
    const char character = static_cast<char>(machine.peek(at, "Video RAM") & 0x7F);
    text += character < ' ' ? ' ' : character;
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }
bool wait_for(TestMachine& machine, std::string_view text, int frames) {
  return machine.run_until([&] { return shows(machine, text); }, frames);
}

// Past the question for a disk and the one for the memory's size.
void start_basic(TestMachine& machine) {
  REQUIRE(wait_for(machine, "INSERT DISK", 500));
  machine.press({"Key Return"});
  REQUIRE(wait_for(machine, "Memory Size?", 300));
  machine.press({"Key Return"});
  REQUIRE(wait_for(machine, "READY", 100));
  machine.run(10);
}

// What Return, after `line`, sends to the printer.
std::string printed_by(TestMachine& machine, std::string_view line) {
  type(machine, line);
  std::string printed;
  const auto idle = machine.session().make_input();
  auto enter = machine.session().make_input();
  enter.set_pressed(*machine.session().controller().find_button("Key Return"), true);
  for (int frame = 0; frame < 60; ++frame) {
    machine.session().run_frame(frame < 4 ? enter : idle);
    const auto bytes = machine.session().core().service<emu::Printer>()->printed();
    printed.append(bytes.begin(), bytes.end());
  }
  return printed;
}

} // namespace

TEST_CASE("Excalibur 64 starts BASIC (local)", "[excalibur64][local]") {
  TestMachine machine("excalibur64", "excalibur-64");
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(50.08).epsilon(0.0001));
  start_basic(machine);
  type(machine, "PRINT 6*7\n");
  machine.run(10);
  INFO(screen(machine));
  CHECK(shows(machine, " 42"));
  CHECK(machine.lit_pixels() > 500);
  cores::testing::check_controls(machine);
}

TEST_CASE("Excalibur 64 keys give their characters (local)", "[excalibur64][local]") {
  TestMachine machine("excalibur64", "excalibur-64");
  start_basic(machine);
  constexpr std::array<std::string_view, 3> kLines = {"1234567890-=[];',./", "!@#$%^&*()_+{}:\"<>?",
                                                      "QWERTYUIOPASDFGHJKLZXCVBNM"};
  for (const std::string_view line : kLines) {
    type(machine, line);
    machine.run(5);
    INFO(screen(machine));
    CHECK(shows(machine, line));
    machine.press({"Key Return"});
    machine.run(20);
  }
  machine.press({"Key Caps Lock"});
  type(machine, "caps");
  machine.press({"Key Caps Lock"});
  type(machine, "small");
  CHECK(shows(machine, "CAPSsmall"));
}

TEST_CASE("Excalibur 64 speaker (local)", "[excalibur64][local]") {
  TestMachine machine("excalibur64", "excalibur-64");
  start_basic(machine);
  type(machine, "OUT 35,54:OUT 32,232:OUT 32,3\n"); // counter 0 as a square wave of 1 kHz
  machine.run(10);
  machine.session().run_frame(machine.session().make_input());
  int highest = -32768;
  int lowest = 32767;
  for (const int sample : machine.session().core().audio().samples) {
    highest = std::max(highest, sample);
    lowest = std::min(lowest, sample);
  }
  CHECK(highest - lowest > 1000);
}

TEST_CASE("Excalibur 64 printer (local)", "[excalibur64][local]") {
  TestMachine machine("excalibur64", "excalibur-64");
  start_basic(machine);
  CHECK(printed_by(machine, "LPRINT \"HI\"") == "HI\r\n");
}

TEST_CASE("Excalibur 64 saves a program and loads it back (local)", "[excalibur64][local]") {
  int real_time = 0;
  for (const bool accelerate : {false, true}) {
    TestMachine machine("excalibur64", "excalibur-64", {{"accelerate", accelerate}});
    start_basic(machine);
    type(machine, "10 PRINT 1234*2\n");
    machine.press({"Record Tape"});
    type(machine, "CSAVE\"A\"\n");
    machine.run(900);
    machine.press({"Stop Tape"});
    machine.press({"Rewind Tape"});
    type(machine, "NEW\nCLS\nCLOAD\n");
    machine.press({"Play Tape"});
    int frames = 0;
    // the prompt above the command, and the one after the program
    const auto loaded = [&] {
      const std::string text = screen(machine);
      return text.find("READY") != text.rfind("READY");
    };
    while (frames < 2000 && !loaded()) {
      machine.run(1);
      ++frames;
    }
    machine.press({"Stop Tape"});
    type(machine, "RUN\n");
    machine.run(20);
    INFO(screen(machine));
    CHECK(shows(machine, " 2468"));
    if (accelerate) {
      CHECK(frames * 2 < real_time);
    } else {
      real_time = frames;
    }
  }
}

TEST_CASE("Excalibur 64 starts CP/M and a game (local)", "[excalibur64][local]") {
  TestMachine machine("excalibur64", "excalibur-64");
  machine.insert_file("disk1", kSystemDisk);
  machine.insert_file("disk2", kGameDisk);
  REQUIRE(wait_for(machine, "A>", 1000));
  CHECK(shows(machine, "CP/M Version  2.2"));
  type(machine, "DIR\n");
  machine.run(200);
  CHECK(shows(machine, "MOVCPM"));
  type(machine, "B:\n");
  REQUIRE(wait_for(machine, "B>", 300));
  type(machine, "BUILD/FU\n");
  const bool started = wait_for(machine, "C H A S E", 1500);
  INFO(screen(machine));
  CHECK(started);
}

TEST_CASE("Excalibur 64 writes a disk (local)", "[excalibur64][local]") {
  TestMachine machine("excalibur64", "excalibur-64");
  machine.insert_file("disk1", kSystemDisk);
  REQUIRE(wait_for(machine, "A>", 1000));
  type(machine, "PIP Q.COM=STAT.COM\n");
  machine.run(1500);
  type(machine, "DIR Q.COM\n");
  machine.run(200);
  INFO(screen(machine));
  CHECK(shows(machine, "A: Q        COM"));
  const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("disk1"), 0);
  REQUIRE(written.has_value());
  TestMachine second("excalibur64", "excalibur-64");
  second.insert("disk1", written->image, "written." + written->extension);
  REQUIRE(wait_for(second, "A>", 1000));
  type(second, "DIR Q.COM\n");
  second.run(200);
  CHECK(shows(second, "A: Q        COM"));
}

TEST_CASE("Excalibur 64 states replay (local)", "[excalibur64][local]") {
  TestMachine basic("excalibur64", "excalibur-64");
  cores::testing::check_replay(basic, 400, [](int frame) {
    return frame % 100 < 4 ? std::vector<std::string>{"Key Return"} : std::vector<std::string>{};
  });
  TestMachine disk("excalibur64", "excalibur-64");
  disk.insert_file("disk1", kSystemDisk);
  cores::testing::check_replay(disk, 300, [](int) { return std::vector<std::string>{}; });
}
