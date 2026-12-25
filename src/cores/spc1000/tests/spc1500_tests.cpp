// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SPC-1500: its menu and BASIC, every key, the switches, a program saved and loaded, the tapes there are, and
// states.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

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

const std::filesystem::path kSoftware = cores::testing::kLocalData / "asia/sl/spc1500_cass";

void type(TestMachine& machine, std::string_view text) {
  constexpr std::string_view kShifted = "!@#$%^&*()_+{}:\"<>?|~";
  constexpr std::string_view kKeys = "1234567890-=[];',./\\`";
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

// The text's memory.
std::string screen(TestMachine& machine) {
  std::string text;
  for (std::uint16_t cell = 0; cell < 0x800; ++cell) {
    const auto character = static_cast<char>(machine.peek(static_cast<std::uint16_t>(0x1000 + cell), "Video RAM"));
    text += character < ' ' ? ' ' : character;
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

void start_basic(TestMachine& machine) {
  machine.run(450);
  machine.press({"Key R"});
  REQUIRE(machine.run_until([&] { return shows(machine, "Bytes free"); }, 400));
  machine.run(30);
}

bool tape_runs(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

// RUN"" with Play down, until the tape has stood still for two seconds. How many frames it ran.
int run_tape(TestMachine& machine) {
  type(machine, "RUN\"\"\n");
  machine.press({"Play Tape"});
  int frames = 0;
  int still = 0;
  while (frames < 40000 && still < 120) {
    machine.run(1);
    ++frames;
    still = tape_runs(machine) ? 0 : still + 1;
  }
  return frames;
}

} // namespace

TEST_CASE("SPC-1500 starts BASIC and has every control (local)", "[spc1000][spc1500][local]") {
  TestMachine machine("spc1000", "spc-1500");
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(59.9227).epsilon(0.0001));
  machine.run(450);
  CHECK(shows(machine, "R : ")); // the menu, most of it in Korean
  CHECK(machine.lit_pixels() > 500);
  start_basic(machine);
  type(machine, "print 6*7\n");
  machine.run(20);
  INFO(screen(machine));
  CHECK(shows(machine, " 42"));
  cores::testing::check_controls(machine);
}

TEST_CASE("SPC-1500 keys give their characters (local)", "[spc1000][spc1500][local]") {
  TestMachine machine("spc1000", "spc-1500");
  start_basic(machine);
  constexpr std::array<std::string_view, 5> kLines = {"1234567890-=[];',./\\`", "!@#$%^&*()_+{}:\"<>?|~",
                                                      "QWERTYUIOPASDFGHJKLZXCVBNM", "qwertyuiop", "asdfghjklzxcvbnm"};
  for (const std::string_view line : kLines) {
    type(machine, line);
    machine.run(10);
    INFO(line << " gave " << screen(machine));
    CHECK(shows(machine, line));
    machine.press({"Key Return"});
    machine.run(30);
  }
}

TEST_CASE("SPC-1500 switches (local)", "[spc1000][spc1500][local]") {
  TestMachine english("spc1000", "spc-1500", {{"language", std::string("english")}});
  start_basic(english);
  CHECK(shows(english, "SPC-1500 SAMSUNG BASIC"));
  TestMachine fine("spc1000", "spc-1500", {{"lines", std::string("400")}, {"columns", std::string("80")}});
  CHECK(fine.session().core().refresh_rate().to_double() == Catch::Approx(50.784).epsilon(0.001));
  start_basic(fine);
  CHECK(fine.session().core().video().height == 436);
  CHECK(fine.lit_pixels() > 500);
}

TEST_CASE("SPC-1500 printer (local)", "[spc1000][spc1500][local]") {
  TestMachine machine("spc1000", "spc-1500");
  start_basic(machine);
  type(machine, "LPRINT \"HI\"");
  std::string printed;
  const auto idle = machine.session().make_input();
  auto enter = machine.session().make_input();
  enter.set_pressed(*machine.session().controller().find_button("Key Return"), true);
  for (int frame = 0; frame < 60; ++frame) {
    machine.session().run_frame(frame < 4 ? enter : idle);
    const auto bytes = machine.session().core().service<emu::Printer>()->printed();
    printed.append(bytes.begin(), bytes.end());
  }
  // characters go as pictures: ESC L, how many columns, and the columns
  CHECK(printed.starts_with(std::string("\x1BL\x12\0\xFF", 5)));
  CHECK(printed.ends_with("\r"));
}

TEST_CASE("SPC-1500 saves a program and loads it back (local)", "[spc1000][spc1500][local]") {
  int real_time = 0;
  for (const bool accelerate : {false, true}) {
    TestMachine machine("spc1000", "spc-1500", {{"accelerate", accelerate}});
    start_basic(machine);
    type(machine, "10 PRINT 1234*2\n");
    machine.press({"Record Tape"});
    type(machine, "SAVE\"A\"\n");
    int still = 0;
    for (int frame = 0; frame < 6000 && still < 120; ++frame) {
      machine.run(1);
      still = machine.session().core().service<emu::TapeDeckStatus>()->tape_recording() ? 0 : still + 1;
    }
    machine.press({"Stop Tape"});
    machine.press({"Rewind Tape"});
    type(machine, "NEW\nCLS\n");
    const int frames = run_tape(machine);
    INFO(screen(machine));
    CHECK(shows(machine, " 2468"));
    if (accelerate) {
      CHECK(frames * 2 < real_time);
    } else {
      real_time = frames;
    }
  }
}

TEST_CASE("SPC-1500 tapes (local)", "[spc1000][spc1500][local]") {
  SECTION("Galaga") {
    TestMachine machine("spc1000", "spc-1500");
    start_basic(machine);
    machine.insert_file("tape", kSoftware / "galaga/galaga.tap");
    run_tape(machine);
    machine.run(7000); // the parts of the tape have long gaps
    CHECK(machine.lit_pixels() > 1000); // the title, in the game's own letters
    const auto title = machine.picture();
    machine.press({"Key Space"}, 20);
    machine.run(300);
    CHECK(machine.rows_changed(title) > 50);
  }
  SECTION("Lode Runner") {
    TestMachine machine("spc1000", "spc-1500");
    start_basic(machine);
    machine.insert_file("tape", kSoftware / "ldrun/loderunner.tap");
    run_tape(machine);
    machine.run(5000); // its first part stops the tape for a quarter of a minute before it asks for the rest
    CHECK(machine.lit_pixels() > 5000);
    // its own program has taken the place of BASIC, and runs from RAM
    CHECK(machine.peek(0) == 0xC3);
  }
}

TEST_CASE("SPC-1500 states replay (local)", "[spc1000][spc1500][local]") {
  TestMachine machine("spc1000", "spc-1500");
  start_basic(machine);
  machine.insert_file("tape", kSoftware / "galaga/galaga.tap");
  type(machine, "LOAD\n");
  machine.press({"Play Tape"});
  cores::testing::check_replay(machine, 300, [](int frame) {
    return frame % 40 < 4 ? std::vector<std::string>{"Key A", "P1 Fire"} : std::vector<std::string>{};
  });
}
