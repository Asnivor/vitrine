// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Hitachi Basic Master Jr: its ROMs boot and answer the keyboard, tapes load in real time and accelerated and read
// back, a game starts, and states replay.

#include "cores/basicmaster/tape_input.h"
#include "cores/shared/tests/test_machine.h"
#include "devices/storage/tape/formats/bmjr_tape/bmjr_tape.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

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

constexpr const char* kModel = "mb6885";
constexpr int kStartFrames = 250;
constexpr std::uint16_t kScreen = 0x0100;
constexpr int kColumns = 32;

const std::filesystem::path kPrograms =
    kLocalData / "japan68/work/tosec/Hitachi Basic Master Jr. - Games - [BIN] (TOSEC-v2022-06-08)";

bool shows(TestMachine& machine, std::string_view text) {
  for (int line = 0; line < 24; ++line) {
    const auto codes = machine.memory(static_cast<std::uint16_t>(kScreen + line * kColumns), kColumns);
    if (std::string(codes.begin(), codes.end()).find(text) != std::string::npos) {
      return true;
    }
  }
  return false;
}

void type(TestMachine& machine, std::string_view text) {
  static const std::map<char, std::string> kShifted = {{'"', "2"}, {'$', "4"}, {'*', ":"}, {'=', "-"}, {'+', ";"}};
  for (const char character : text) {
    const auto shifted = kShifted.find(character);
    if (shifted != kShifted.end()) {
      machine.press_shifted("Key Shift", "Key " + shifted->second, 5, 5);
    } else {
      machine.type(std::string(1, character), 5, 5);
    }
  }
}

// Into the monitor and as far as its L command's wait for the tape.
void start_loading(TestMachine& machine, const std::string& name) {
  machine.run(kStartFrames);
  type(machine, "MON\n");
  machine.run(30);
  type(machine, "\nL");
  machine.run(20);
  type(machine, name + "\n");
  machine.press({"Play Tape"});
}

// A machine code program of `size` bytes at 2000h: LDAA #5Ah / STAA 0030h / BRA to itself.
devices::SRecordProgram test_program(std::size_t size) {
  devices::SRecordProgram program;
  program.address = 0x2000;
  program.start = 0x2000;
  program.data = {0x86, 0x5A, 0xB7, 0x00, 0x30, 0x20, 0xFE};
  while (program.data.size() < size) {
    program.data.push_back(static_cast<std::uint8_t>(program.data.size() * 13));
  }
  return program;
}

} // namespace

TEST_CASE("Basic Master Jr boots and calculates (local)", "[basicmaster][local]") {
  TestMachine machine("basicmaster", kModel);
  machine.run(kStartFrames);
  CHECK(shows(machine, "BASIC MASTER"));
  CHECK(shows(machine, "LEVEL-2 V1.1"));
  type(machine, "PRINT 6*7\n");
  machine.run(20);
  CHECK(shows(machine, "42"));
  CHECK(machine.lit_pixels() > 300);
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(60.0));
  cores::testing::check_controls(machine);
}

TEST_CASE("Basic Master Jr with 16K (local)", "[basicmaster][local]") {
  TestMachine machine("basicmaster", kModel, {{"ram", std::string("16")}});
  machine.run(kStartFrames);
  CHECK(machine.peek(0x4000) == 0xFF);
  type(machine, "PRINT 6*7\n");
  machine.run(20);
  CHECK(shows(machine, "42"));
}

TEST_CASE("Basic Master Jr loads and starts machine code (local)", "[basicmaster][local]") {
  const auto program = test_program(300);
  for (const bool accelerate : {true, false}) {
    DYNAMIC_SECTION((accelerate ? "accelerated" : "in real time")) {
      TestMachine machine("basicmaster", kModel, {{"accelerate", accelerate}});
      machine.insert("tape", devices::bmjr_tape_of(program, "TEST"), "test.bin");
      start_loading(machine, "TEST");
      const auto loaded = [&] { return machine.memory(0x2000, program.data.size()) == program.data; };
      CHECK(machine.run_until(loaded, accelerate ? 300 : 2400));
      machine.run(accelerate ? 60 : 500);
      type(machine, "G2000 ");
      machine.run(30);
      CHECK(machine.peek(0x0030) == 0x5A);
    }
  }
}

TEST_CASE("Basic Master Jr reads back the tape it writes (local)", "[basicmaster][local]") {
  TestMachine machine("basicmaster", kModel);
  machine.run(kStartFrames);
  type(machine, "10 PRINT 6*7\n");
  machine.press({"Record Tape"});
  type(machine, "SAVE\"A\"\n");
  machine.run(1200);
  machine.press({"Stop Tape"});
  type(machine, "NEW\n");
  machine.press({"Rewind Tape"});
  type(machine, "LOAD\"A\"\n");
  machine.press({"Play Tape"});
  machine.run(900);
  type(machine, "RUN\n");
  machine.run(20);
  CHECK(shows(machine, "42"));
}

TEST_CASE("Basic Master Jr plays a game in colour (local)", "[basicmaster][local]") {
  TestMachine machine("basicmaster", kModel);
  machine.insert_file("tape", kPrograms / "Ascend (2022-04-02)(Inufuto)(JP)/Ascend (2022-04-02)(Inufuto)(JP).bin");
  start_loading(machine, "ASCEND");
  machine.run(1500);
  type(machine, "G2200 ");
  machine.run(180);
  CHECK_FALSE(shows(machine, "INPUT COMMAND"));
  const auto video = machine.session().core().video();
  int coloured = 0;
  for (int index = 0; index < video.pitch * video.height; ++index) {
    const std::uint32_t pixel = video.pixels[index];
    coloured += (pixel & 0xFF) != ((pixel >> 8) & 0xFF) || (pixel & 0xFF) != ((pixel >> 16) & 0xFF) ? 1 : 0;
  }
  CHECK(coloured > 100);
}

TEST_CASE("Basic Master Jr replays from a state (local)", "[basicmaster][local]") {
  TestMachine machine("basicmaster", kModel);
  machine.run(kStartFrames);
  cores::testing::check_replay(machine, 120, [](int frame) -> std::vector<std::string> {
    return (frame / 5) % 2 == 0 ? std::vector<std::string>{} : std::vector<std::string>{"Key A"};
  });
}

TEST_CASE("Basic Master's demodulator tells the tones apart", "[basicmaster]") {
  constexpr int kClock = 754'560;
  cores::basicmaster::TapeInput input(kClock);
  std::int64_t clock = 0;
  bool level = false;
  const auto play = [&](int half_wave, int count) {
    for (int number = 0; number < count; ++number) {
      level = !level;
      for (int cycle = 0; cycle < half_wave; cycle += 7) {
        clock += 7;
        input.run(level, clock);
      }
    }
  };
  CHECK(input.one());
  play(314, 8);
  CHECK_FALSE(input.one());
  play(157, 8);
  CHECK(input.one());
  play(314, 3);
  CHECK_FALSE(input.one());
}
