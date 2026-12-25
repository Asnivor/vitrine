// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SPC-1000: it boots and answers every key, tapes load in real time and accelerated, programs are saved and come
// back, the VDP unit, the joystick and the printer answer, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "asia/sl/spc1000_cass";
constexpr std::uint16_t kFree = 0xD000; // above BASIC's program, below its stack
constexpr std::uint16_t kBasicProgram = 0x7CDD;

// Types on the machine's keys, shifted where the character is.
void type(TestMachine& machine, std::string_view text) {
  constexpr std::array<std::pair<char, const char*>, 14> kShifted = {{{'!', "Key 1"},
                                                                      {'"', "Key 2"},
                                                                      {'#', "Key 3"},
                                                                      {'$', "Key 4"},
                                                                      {'%', "Key 5"},
                                                                      {'&', "Key 6"},
                                                                      {'\'', "Key 7"},
                                                                      {'(', "Key 8"},
                                                                      {')', "Key 9"},
                                                                      {'=', "Key -"},
                                                                      {'+', "Key ;"},
                                                                      {'*', "Key :"},
                                                                      {'<', "Key ,"},
                                                                      {'?', "Key /"}}};
  for (const char character : text) {
    const char* key = nullptr;
    for (const auto& [shifted, name] : kShifted) {
      if (shifted == character) {
        key = name;
      }
    }
    if (key != nullptr) {
      machine.press_shifted("Key Shift", key);
    } else if (character == '\n') {
      machine.press({"Key Return"});
    } else {
      machine.type(std::string(1, character));
    }
  }
}

void start_basic(TestMachine& machine) {
  machine.run(60);
  machine.press({"Key B"});
  machine.run(150);
}

bool tape_runs(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

// LOAD with Play down, to the end of the tape's program. How many frames the tape ran.
int load(TestMachine& machine) {
  type(machine, "LOAD\n");
  machine.press({"Play Tape"});
  int frames = 0;
  int still = 0;
  while (frames < 30000 && still < 120) {
    machine.run(1);
    ++frames;
    still = tape_runs(machine) ? 0 : still + 1;
  }
  return frames;
}

} // namespace

TEST_CASE("SPC-1000 boots, calculates and has every control (local)", "[spc1000][local]") {
  TestMachine machine("spc1000", "spc-1000");
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(59.9227).epsilon(0.0001));
  start_basic(machine);
  CHECK(machine.lit_pixels() > 500);
  type(machine, "POKE 53248,6*7\n");
  machine.run(20);
  CHECK(machine.peek(kFree) == 42);
  cores::testing::check_controls(machine);
}

TEST_CASE("SPC-1000 keys give their characters (local)", "[spc1000][local]") {
  TestMachine machine("spc1000", "spc-1000");
  start_basic(machine);
  type(machine, "10 A$=INKEY$:IF A$=\"\" THEN 10\n20 POKE 53248,ASC(A$):GOTO 10\nRUN\n");
  machine.run(20);
  const std::string_view plain = "abcdefghijklmnopqrstuvwxyz0123456789-^\\@[;:],./";
  for (const char character : plain) {
    INFO("key " << character);
    const char name = static_cast<char>(character >= 'a' && character <= 'z' ? character - 'a' + 'A' : character);
    machine.press({std::string("Key ") + name}, 6, 6);
    // the won sign, on the key with the backslash, has the code of a bar
    CHECK(machine.peek(kFree) == static_cast<std::uint8_t>(character == '\\' ? '|' : character));
  }
  const std::string_view keys = "1234567890-^\\@[;:],./";
  const std::string_view shifted = "!\"#$%&'() =~|`{+*}<>?";
  for (std::size_t index = 0; index < keys.size(); ++index) {
    if (keys[index] == '0' || keys[index] == '\\') {
      continue; // the zero has no second character and the bar is &7F
    }
    INFO("shifted " << keys[index]);
    machine.press_shifted("Key Shift", std::string("Key ") + keys[index], 6, 6);
    CHECK(machine.peek(kFree) == static_cast<std::uint8_t>(shifted[index]));
  }
  const std::array<std::pair<const char*, int>, 9> others = {{{"Key Home", 0x0B},
                                                              {"Key Del", 0x08},
                                                              {"Key Esc", 0x1B},
                                                              {"Key Up", 0x1E},
                                                              {"Key Down", 0x1F},
                                                              {"Key Left", 0x1D},
                                                              {"Key Right", 0x1C},
                                                              {"Key Space", 0x20},
                                                              {"Key Return", 0x0D}}};
  for (const auto& [name, code] : others) {
    INFO(name);
    machine.press({name}, 6, 6);
    CHECK(machine.peek(kFree) == code);
  }
  machine.press_shifted("Key Ctrl", "Key G", 6, 6);
  CHECK(machine.peek(kFree) == 7);
}

TEST_CASE("SPC-1000 tapes load the same in real time and accelerated (local)", "[spc1000][local]") {
  std::vector<std::uint8_t> first;
  int real_time = 0;
  for (const bool accelerate : {false, true}) {
    TestMachine machine("spc1000", "spc-1000", {{"accelerate", accelerate}});
    start_basic(machine);
    machine.insert_file("tape", kSoftware / "bazooka/bazooka.tap");
    const int frames = load(machine);
    const auto memory = machine.memory(kBasicProgram, 0x1000);
    if (!accelerate) {
      first = memory;
      real_time = frames;
      CHECK(first[0] != 0);
    } else {
      CHECK(memory == first);
      CHECK(frames * 3 < real_time);
    }
  }
}

TEST_CASE("SPC-1000 saves a program and loads it back (local)", "[spc1000][local]") {
  TestMachine machine("spc1000", "spc-1000");
  start_basic(machine);
  type(machine, "10 POKE 53248,77\nSAVE\"A\"\n");
  machine.press({"Record Tape"});
  int still = 0;
  for (int frame = 0; frame < 6000 && still < 120; ++frame) {
    machine.run(1);
    const auto* deck = machine.session().core().service<emu::TapeDeckStatus>();
    still = deck->tape_recording() ? 0 : still + 1;
  }
  machine.press({"Stop Tape"});
  machine.press({"Rewind Tape"});
  type(machine, "NEW\n");
  load(machine);
  type(machine, "RUN\n");
  machine.run(20);
  CHECK(machine.peek(kFree) == 77);
}

TEST_CASE("SPC-1000 VDP unit, joystick and printer (local)", "[spc1000][local]") {
  TestMachine machine("spc1000", "spc-1000");
  start_basic(machine);
  // the unit's register 1 through BASIC's OUT: the monitor changes over with its picture
  CHECK(machine.session().core().video().width == 720);
  type(machine, "OUT 51233,192\nOUT 51233,129\n");
  machine.run(4);
  CHECK(machine.session().core().video().width == 284);
  type(machine, "OUT 51233,128\nOUT 51233,129\n");
  machine.run(4);
  CHECK(machine.session().core().video().width == 720);

  std::string printed;
  auto idle = machine.session().make_input();
  type(machine, "PRINT#1,\"HI\"");
  auto enter = machine.session().make_input();
  enter.set_pressed(*machine.session().controller().find_button("Key Return"), true);
  for (int frame = 0; frame < 30; ++frame) {
    machine.session().run_frame(frame < 4 ? enter : idle);
    const auto bytes = machine.session().core().service<emu::Printer>()->printed();
    printed.append(bytes.begin(), bytes.end());
  }
  CHECK(printed == "hi\n");

  type(machine, "10 OUT 16384,14:POKE 53248,INP(16385):GOTO 10\nRUN\n");
  machine.run(10);
  const std::uint8_t rest = machine.peek(kFree);
  CHECK((rest & 0x3F) == 0x1F);
  const std::array<const char*, 5> contacts = {"P1 Fire", "P1 Right", "P1 Left", "P1 Up", "P1 Down"};
  for (std::size_t contact = 0; contact < contacts.size(); ++contact) {
    INFO(contacts[contact]);
    machine.press({contacts[contact]}, 10, 0);
    CHECK(machine.peek(kFree) == (rest & ~(1u << contact)));
    machine.run(10);
  }
}

TEST_CASE("SPC-1000 states replay (local)", "[spc1000][local]") {
  TestMachine machine("spc1000", "spc-1000");
  start_basic(machine);
  machine.insert_file("tape", kSoftware / "bazooka/bazooka.tap");
  type(machine, "LOAD\n");
  machine.press({"Play Tape"});
  cores::testing::check_replay(machine, 300, [](int frame) {
    return frame % 40 < 4 ? std::vector<std::string>{"Key A", "P1 Fire"} : std::vector<std::string>{};
  });
}
