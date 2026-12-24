// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Research Machines' LINK 480Z: each machine starts, its BASIC calculates and draws, tapes come back, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

constexpr int kStartFrames = 200;

std::string screen(TestMachine& machine) {
  std::string text;
  for (int row = 0; row < 24; ++row) {
    for (int column = 0; column < 80; ++column) {
      const std::uint8_t value = machine.peek(static_cast<std::uint16_t>(row * 80 + column), "Picture");
      text += value >= 0x20 && value < 0x7F ? static_cast<char>(value) : ' ';
    }
    while (!text.empty() && text.back() == ' ') {
      text.pop_back();
    }
    text += '\n';
  }
  return text;
}
void shows(TestMachine& machine, std::string_view text) {
  const std::string now = screen(machine);
  INFO(now);
  CAPTURE(text);
  CHECK(now.find(text) != std::string::npos);
}

void type(TestMachine& machine, std::string_view text) {
  constexpr std::string_view kShifted = "!\"#$%&'()_=~|`{+*}<>?";
  constexpr std::string_view kUnder = "1234567890-^\\@[;:],./";
  for (const char character : text) {
    if (character == '\n') {
      machine.press({"Key Return"});
      machine.run(20);
    } else if (character == ' ') {
      machine.press({"Key Space"});
    } else if (const auto place = kShifted.find(character); place != std::string_view::npos) {
      machine.press_shifted("Key Shift", std::string("Key ") + kUnder[place]);
    } else {
      machine.press({std::string("Key ") + static_cast<char>(std::toupper(static_cast<unsigned char>(character)))});
    }
  }
}

void start_basic(TestMachine& machine) {
  machine.run(kStartFrames);
  type(machine, "r");
  machine.run(100);
}

} // namespace

TEST_CASE("480Z: each machine starts, and its BASIC calculates", "[rm480z]") {
  for (const std::string model : {"mark2", "mark1"}) {
    TestMachine machine("rm480z", model);
    machine.run(kStartFrames);
    INFO(model);
    shows(machine, "LINK 480Z");
    CHECK(machine.lit_pixels() > 200);
    CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(4e6 / (312 * 256)));
    type(machine, "r");
    machine.run(100);
    shows(machine, "BASIC in ROM");
    type(machine, "print 6*7\n");
    machine.run(20);
    shows(machine, "\n 42");
  }
}

TEST_CASE("480Z: Shift counts when it goes down in the same frame as the key", "[rm480z]") {
  TestMachine machine("rm480z", "mark2");
  start_basic(machine);
  type(machine, "print ");
  machine.press({"Key Shift", "Key 2"});
  machine.press({"Key A"});
  machine.press({"Key Shift", "Key 2"});
  machine.run(20);
  shows(machine, "PRINT \"A\"");
}

TEST_CASE("480Z: controls", "[rm480z]") {
  TestMachine machine("rm480z", "mark2");
  cores::testing::check_controls(machine);
}

TEST_CASE("480Z: a program goes to tape and back", "[rm480z]") {
  TestMachine machine("rm480z", "mark2");
  start_basic(machine);
  type(machine, "10 print \"hello\"\n");
  const auto blank = machine.session().core().service<emu::TapeDeckStatus>()->blank_tape();
  REQUIRE(blank.has_value());
  machine.insert("tape", blank->image, "blank.csw");
  machine.press({"Record Tape"});
  type(machine, "save \"a\"\n");
  machine.run(1000);
  machine.press({"Stop Tape"});
  const auto written = machine.session().core().service<emu::MediaBay>()->written(machine.slot("tape"), 0);
  INFO(screen(machine));
  REQUIRE(written.has_value());

  TestMachine second("rm480z", "mark2");
  start_basic(second);
  second.insert("tape", written->image, "a." + written->extension);
  type(second, "load \"a\"\n");
  second.press({"Play Tape"});
  second.run(400);
  type(second, "run\n");
  second.run(30);
  shows(second, "\nHELLO"); // Caps Lock is down at power-on
}

TEST_CASE("480Z: states replay", "[rm480z]") {
  TestMachine machine("rm480z", "mark2");
  start_basic(machine);
  cores::testing::check_replay(machine, 400, [](int frame) -> std::vector<std::string> {
    if (frame % 40 < 5) {
      return {"Key D"};
    }
    return {};
  });
}
