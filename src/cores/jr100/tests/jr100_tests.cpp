// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The National JR-100: its ROMs boot and answer the keyboard, tapes load in real time and accelerated and read back,
// a game starts, and states replay.

#include "cores/shared/tests/test_machine.h"
#include "devices/storage/tape/formats/jr100_prg/jr100_prg.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::kLocalData;
using cores::testing::TestMachine;

constexpr int kStartFrames = 120;
constexpr std::uint16_t kScreen = 0xC100;
constexpr int kColumns = 32;

const std::filesystem::path kPrograms =
    kLocalData / "japan68/work/tosec/Matsushita JR-100 - Games - [PRG] (TOSEC-v2022-06-08)";

// What a line of the screen says; the JR-100's codes are ASCII's less 20h.
std::string line_of(TestMachine& machine, int line) {
  std::string text;
  for (const std::uint8_t code : machine.memory(static_cast<std::uint16_t>(kScreen + line * kColumns), kColumns)) {
    text += static_cast<char>((code & 0x7F) + 0x20);
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) {
  for (int line = 0; line < 24; ++line) {
    if (line_of(machine, line).find(text) != std::string::npos) {
      return true;
    }
  }
  return false;
}

void type(TestMachine& machine, std::string_view text) {
  static const std::map<char, std::string> kShifted = {{'"', "2"}, {'$', "4"}, {'(', "8"}, {')', "9"},
                                                       {'*', ":"}, {'=', "-"}, {'+', ";"}};
  for (const char character : text) {
    const auto shifted = kShifted.find(character);
    if (shifted != kShifted.end()) {
      machine.press_shifted("Key Shift", "Key " + shifted->second, 5, 5);
    } else {
      machine.type(std::string(1, character), 5, 5);
    }
  }
}

// A machine code program of `size` bytes at 1000h that begins with an RTS.
devices::Jr100Program test_program(std::size_t size) {
  devices::Jr100Program program;
  program.name = "TEST";
  program.address = 0x1000;
  program.machine_code = true;
  program.data.push_back(0x39);
  while (program.data.size() < size) {
    program.data.push_back(static_cast<std::uint8_t>(program.data.size() * 13));
  }
  return program;
}

std::vector<std::uint8_t> prg_file(const devices::Jr100Program& program) {
  std::vector<std::uint8_t> file = {'P', 'R', 'O', 'G'};
  const auto add = [&file](std::size_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
      file.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFF));
    }
  };
  add(1);
  add(program.name.size());
  file.insert(file.end(), program.name.begin(), program.name.end());
  add(program.address);
  add(program.data.size());
  add(program.machine_code ? 1 : 0);
  file.insert(file.end(), program.data.begin(), program.data.end());
  return file;
}

} // namespace

TEST_CASE("JR-100 boots and calculates (local)", "[jr100][local]") {
  const std::map<std::string, std::string> greetings = {{"jr100", "BASIC 1.0"}, {"jr100u", "BASIC 1.1"}};
  for (const auto& [model, greeting] : greetings) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("jr100", model);
      machine.run(kStartFrames);
      CHECK(shows(machine, greeting));
      CHECK(shows(machine, "15800"));
      CHECK(shows(machine, "READY"));
      type(machine, "PRINT 6*7\n");
      machine.run(20);
      CHECK(shows(machine, "42"));
      CHECK(machine.lit_pixels() > 500);
      CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(59.92).margin(0.01));
      cores::testing::check_controls(machine);
    }
  }
}

TEST_CASE("JR-100 with 32K (local)", "[jr100][local]") {
  TestMachine machine("jr100", "jr100", {{"ram", std::string("32")}});
  machine.run(kStartFrames + 60);
  CHECK(shows(machine, "READY"));
  CHECK_FALSE(shows(machine, "15800"));
}

TEST_CASE("JR-100 loads machine code from a tape (local)", "[jr100][local]") {
  const auto program = test_program(300);
  for (const bool accelerate : {true, false}) {
    DYNAMIC_SECTION((accelerate ? "accelerated" : "in real time")) {
      TestMachine machine("jr100", "jr100", {{"accelerate", accelerate}});
      machine.insert("tape", prg_file(program), "test.prg");
      machine.run(kStartFrames);
      type(machine, "MLOAD\n");
      machine.press({"Play Tape"});
      const auto loaded = [&] { return machine.memory(0x1000, program.data.size()) == program.data; };
      CHECK(machine.run_until(loaded, accelerate ? 300 : 1500));
      machine.run(60);
      type(machine, "A=USR($1000)\nPRINT 6*7\n");
      machine.run(20);
      CHECK(shows(machine, "42"));
    }
  }
}

TEST_CASE("JR-100 reads back the tape it writes (local)", "[jr100][local]") {
  TestMachine machine("jr100", "jr100");
  machine.run(kStartFrames);
  type(machine, "10 PRINT 6*7\n");
  machine.press({"Record Tape"});
  type(machine, "SAVE\"A\"\n");
  machine.run(900);
  machine.press({"Stop Tape"});
  const auto program = machine.memory(0x246, 16);
  type(machine, "NEW\n");
  machine.press({"Rewind Tape"});
  type(machine, "LOAD\n");
  machine.press({"Play Tape"});
  CHECK(machine.run_until([&] { return machine.memory(0x246, 16) == program; }, 900));
  machine.run(60);
  type(machine, "RUN\n");
  machine.run(20);
  CHECK(shows(machine, "42"));
}

TEST_CASE("JR-100 plays a game from a tape (local)", "[jr100][local]") {
  TestMachine machine("jr100", "jr100");
  machine.insert_file("tape", kPrograms / "Ascend (2022-04-02)(Inufuto)(JP)/Ascend (2022-04-02)(Inufuto)(JP).prg");
  machine.run(kStartFrames);
  type(machine, "MLOAD\n");
  machine.press({"Play Tape"});
  machine.run(600);
  type(machine, "A=USR($300)\n");
  machine.run(120);
  CHECK_FALSE(shows(machine, "READY"));
  CHECK(machine.lit_pixels() > 500);
}

TEST_CASE("JR-100 replays from a state (local)", "[jr100][local]") {
  TestMachine machine("jr100", "jr100");
  machine.run(kStartFrames);
  cores::testing::check_replay(machine, 120, [](int frame) -> std::vector<std::string> {
    return (frame / 5) % 2 == 0 ? std::vector<std::string>{} : std::vector<std::string>{"Key A"};
  });
}
