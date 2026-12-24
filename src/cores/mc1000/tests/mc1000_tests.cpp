// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The MC-1000: it boots and answers every key and both joysticks, both tape commands load in real time and accelerated,
// a program is saved and comes back, the printer gets its bytes, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "asia/sl/mc1000_cass";
constexpr std::uint16_t kFree = 40000;
constexpr std::uint16_t kCommandRow = 5 * 32; // of the screen, the first line typed after power-on

// Types on the machine's keys, shifted where the character is.
void type(TestMachine& machine, std::string_view text) {
  constexpr std::string_view kShifted = "!\"#$%&'()=+*<>?";
  constexpr std::string_view kKeys = "123456789-;:,./";
  for (const char character : text) {
    const auto shifted = kShifted.find(character);
    if (shifted != std::string_view::npos) {
      machine.press_shifted("Key Shift", std::string("Key ") + kKeys[shifted]);
    } else if (character == '\n') {
      machine.press({"Key Return"});
    } else {
      machine.type(std::string(1, character));
    }
  }
}

std::string screen(TestMachine& machine, std::uint16_t offset, std::size_t size) {
  std::string text;
  for (std::size_t index = 0; index < size; ++index) {
    text += static_cast<char>(machine.peek(static_cast<std::uint16_t>(offset + index), "Video RAM") & 0x7F);
  }
  return text;
}

bool tape_runs(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

// Gives the command, presses Play and waits for the tape's end. How many frames it ran.
int load(TestMachine& machine, std::string_view command) {
  type(machine, command);
  machine.press({"Play Tape"});
  int frames = 0;
  while (frames < 60000 && tape_runs(machine)) {
    machine.run(1);
    ++frames;
  }
  machine.run(60);
  return frames;
}

} // namespace

TEST_CASE("MC-1000 boots, calculates and has every control (local)", "[mc1000][local]") {
  TestMachine machine("mc1000", "mc-1000");
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(59.9227).epsilon(0.0001));
  machine.run(120);
  CHECK(screen(machine, 32, 28) == "MC-1000 CCE COLOR COMPUTER  ");
  CHECK(screen(machine, 64, 11) == "47386 BYTES");
  type(machine, "POKE 40000,6*7\n");
  machine.run(20);
  CHECK(machine.peek(kFree) == 42);
  cores::testing::check_controls(machine);

  TestMachine small("mc1000", "gem-1000", {{"ram", std::string("16k")}});
  small.run(120);
  CHECK(screen(small, 32, 7) == "MC-1000");
  CHECK(screen(small, 64, 11) != "47386 BYTES");
}

TEST_CASE("MC-1000 keys and joysticks give their characters (local)", "[mc1000][local]") {
  const std::array<std::string_view, 2> lines = {"ABCDEFGHIJKLMNOPQRSTUVWXYZ", "0123456789-^;:,./!\"#$%&'()=+*<>?"};
  for (const std::string_view line : lines) {
    TestMachine machine("mc1000", "mc-1000");
    machine.run(120);
    type(machine, line.substr(0, 30));
    machine.run(10);
    CHECK(screen(machine, kCommandRow, line.substr(0, 30).size()) == line.substr(0, 30));
  }
  TestMachine machine("mc1000", "mc-1000");
  machine.run(120);
  const std::array<const char*, 9> contacts = {"P1 Up",   "P1 Down", "P1 Left", "P1 Right", "P1 Fire",
                                               "P2 Up",   "P2 Down", "P2 Left", "P2 Right"};
  for (const char* contact : contacts) {
    machine.press({contact});
  }
  machine.run(10);
  CHECK(screen(machine, kCommandRow, contacts.size()) == "IQY19HPX0");
}

TEST_CASE("MC-1000 tapes load the same in real time and accelerated (local)", "[mc1000][local]") {
  const std::array<std::pair<const char*, const char*>, 2> tapes = {
      {{"artifact/artifact.wav", "LOAD\n"}, {"invasor/f9.wav", "TLOAD\n"}}};
  for (const auto& [file, command] : tapes) {
    INFO(file);
    std::vector<std::uint8_t> first;
    int real_time = 0;
    for (const bool accelerate : {false, true}) {
      TestMachine machine("mc1000", "mc-1000", {{"accelerate", accelerate}});
      machine.run(120);
      machine.insert_file("tape", kSoftware / file);
      const int frames = load(machine, command);
      const auto memory = machine.memory(0x0400, 0x0400);
      if (!accelerate) {
        first = memory;
        real_time = frames;
        CHECK(first != std::vector<std::uint8_t>(first.size()));
      } else {
        CHECK(memory == first);
        CHECK(frames * 3 < real_time);
      }
    }
  }
}

TEST_CASE("MC-1000 games start from their tapes (local)", "[mc1000][local]") {
  for (const char* file : {"invasor/f9.wav", "batmate/f7.wav"}) {
    INFO(file);
    TestMachine machine("mc1000", "mc-1000");
    machine.run(120);
    machine.insert_file("tape", kSoftware / file);
    load(machine, "TLOAD\n");
    machine.run(120);
    CHECK(screen(machine, 32, 7) != "MC-1000");
    CHECK(machine.lit_pixels() > 500);
  }
}

TEST_CASE("MC-1000 saves a program and loads it back (local)", "[mc1000][local]") {
  TestMachine machine("mc1000", "mc-1000");
  machine.run(120);
  type(machine, "10 POKE 40000,77\n");
  machine.press({"Record Tape"});
  type(machine, "SAVE A\n");
  machine.run(1500);
  machine.press({"Stop Tape"});
  machine.press({"Rewind Tape"});
  type(machine, "NEW\n");
  load(machine, "LOAD A\n"); // without the name it passes it by
  type(machine, "RUN\n");
  machine.run(20);
  CHECK(machine.peek(kFree) == 77);
}

TEST_CASE("MC-1000 printer (local)", "[mc1000][local]") {
  TestMachine machine("mc1000", "mc-1000");
  machine.run(120);
  type(machine, "OUT 5,72:OUT 4,0:OUT 5,73:OUT 4,0");
  auto enter = machine.session().make_input();
  enter.set_pressed(*machine.session().controller().find_button("Key Return"), true);
  const auto idle = machine.session().make_input();
  std::string printed;
  for (int frame = 0; frame < 30; ++frame) {
    machine.session().run_frame(frame < 4 ? enter : idle);
    const auto bytes = machine.session().core().service<emu::Printer>()->printed();
    printed.append(bytes.begin(), bytes.end());
  }
  CHECK(printed == "HI");
}

TEST_CASE("MC-1000 states replay (local)", "[mc1000][local]") {
  TestMachine machine("mc1000", "mc-1000");
  machine.run(120);
  machine.insert_file("tape", kSoftware / "invasor/f9.wav");
  type(machine, "TLOAD\n");
  machine.press({"Play Tape"});
  cores::testing::check_replay(machine, 400, [](int frame) {
    return frame % 40 < 4 ? std::vector<std::string>{"Key A", "P1 Fire"} : std::vector<std::string>{};
  });
}
