// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Apple 1: its terminal and keyboard, the monitor and BASIC, cassettes in real time and accelerated, and states.

#include "cores/apple1/keyboard.h"
#include "cores/apple1/terminal.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kTapes = cores::testing::kLocalData / "apple1";
constexpr const char* kCore = "apple1";
constexpr std::string_view kScreen = "Terminal";
constexpr int kColumns = 40;
constexpr int kRows = 24;

std::filesystem::path tape(const std::string& name) { return kTapes / name / (name + ".wav"); }

// The screen's rows, without the blanks at their ends.
std::string screen(TestMachine& machine) {
  std::string text;
  for (int row = 0; row < kRows; ++row) {
    std::string line;
    for (int column = 0; column < kColumns; ++column) {
      line += static_cast<char>(machine.peek(static_cast<std::uint16_t>(row * kColumns + column), kScreen));
    }
    line.erase(line.find_last_not_of(' ') + 1);
    text += line + "\n";
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

void type(TestMachine& machine, std::string_view text) {
  constexpr int kHold = 3;
  constexpr int kAnswer = 30; // the keyboard's port keeps one key: what is typed over the answer is lost
  for (const char character : text) {
    if (character == '\n') {
      machine.press({"Key Return"}, kHold, kAnswer);
    } else if (character == '=') {
      machine.press_shifted("Key Shift", "Key -", kHold, kHold);
    } else if (character == '*') {
      machine.press_shifted("Key Shift", "Key :", kHold, kHold);
    } else if (character == '"') {
      machine.press_shifted("Key Shift", "Key 2", kHold, kHold);
    } else {
      machine.type(std::string(1, character), kHold, kHold);
    }
  }
}

// Loads with the cassette interface's program: `ranges` is what it is told.
void load_tape(TestMachine& machine, const std::string& name, const std::string& ranges, int seconds) {
  machine.run(30);
  type(machine, "C100R\n");
  machine.run(10);
  machine.insert_file("tape", tape(name));
  type(machine, ranges + "\n");
  machine.press({"Play Tape"}, 2, 0);
  // the monitor's prompt again, a "\" at the start of a line
  const bool done = machine.run_until([&] { return screen(machine).rfind("\n\\") != std::string::npos; }, seconds * 60);
  INFO(screen(machine));
  REQUIRE(done);
}

} // namespace

TEST_CASE("Apple 1 terminal", "[apple1]") {
  cores::apple1::Terminal terminal;
  terminal.power_on();
  CHECK(terminal.cells()[0] == '_');
  CHECK(terminal.cells()[1] == '@');
  terminal.clear();
  CHECK(std::ranges::all_of(terminal.cells(), [](auto cell) { return cell == ' '; }));

  for (const char character : std::string_view("Ab1\x07?")) { // a bell isn't shown
    terminal.put(static_cast<std::uint8_t>(character | 0x80));
  }
  CHECK(terminal.cells()[0] == 'A');
  CHECK(terminal.cells()[1] == 'B'); // there is no lower case
  CHECK(terminal.cells()[2] == '1');
  CHECK(terminal.cells()[3] == '?');
  CHECK(terminal.cursor_column() == 4);

  terminal.put('\r');
  CHECK(terminal.cursor_row() == 1);
  for (int count = 0; count < kColumns; ++count) {
    terminal.put('X');
  }
  CHECK(terminal.cursor_row() == 2);
  CHECK(terminal.cursor_column() == 0);
  for (int row = 2; row < kRows; ++row) {
    terminal.put('\r');
  }
  CHECK(terminal.cursor_row() == kRows - 1);
  CHECK(terminal.cells()[0] == 'X'); // it has scrolled by a row
}

TEST_CASE("Apple 1 keyboard codes", "[apple1]") {
  emu::ControllerDefinition controller("test");
  cores::apple1::Keyboard keyboard(controller);
  const auto strike = [&](std::initializer_list<const char*> names) {
    keyboard.sample(emu::InputFrame(controller));
    emu::InputFrame input(controller);
    for (const char* name : names) {
      input.set_pressed(*controller.find_button(name), true);
    }
    keyboard.sample(input);
    const int code = keyboard.struck().value_or(0xFF);
    keyboard.sample(input);
    CHECK_FALSE(keyboard.struck().has_value()); // once a press
    return code;
  };
  CHECK(strike({"Key A"}) == 'A');
  CHECK(strike({"Key 0"}) == '0');
  CHECK(strike({"Key Shift", "Key 2"}) == '"');
  CHECK(strike({"Key Shift", "Key 9"}) == ')');
  CHECK(strike({"Key Shift", "Key :"}) == '*');
  CHECK(strike({"Key Shift", "Key -"}) == '=');
  CHECK(strike({"Key Shift", "Key ;"}) == '+');
  CHECK(strike({"Key Shift", "Key ,"}) == '<');
  CHECK(strike({"Key Shift", "Key O"}) == '_');
  CHECK(strike({"Key Shift", "Key P"}) == '@');
  CHECK(strike({"Key Shift", "Key A"}) == 'A');
  CHECK(strike({"Key Ctrl", "Key D"}) == 0x04);
  CHECK(strike({"Key Esc"}) == 0x1B);
  CHECK(strike({"Key Return"}) == 0x0D);
  CHECK(strike({"Key Rub Out"}) == '_');
  CHECK(strike({"Key Space"}) == ' ');
}

TEST_CASE("Apple 1 monitor (local)", "[apple1][local]") {
  TestMachine machine(kCore, kCore);
  machine.run(30);
  CHECK(screen(machine).starts_with("\\\n"));
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(60.0544).epsilon(0.0001));
  type(machine, "0300: A9 2A 8D 00 04 4C 1F FF\n");
  type(machine, "300.307\n");
  machine.run(60);
  INFO(screen(machine));
  CHECK(shows(machine, "\n0300: A9 2A 8D 00 04 4C 1F FF\n"));
  type(machine, "300R\n");
  machine.run(20);
  CHECK(machine.peek(0x0400) == 0x2A);
  cores::testing::check_controls(machine);

  machine.press({"Key Clear Screen"});
  CHECK_FALSE(shows(machine, "300"));
  machine.press({"Key Reset"});
  machine.run(10);
  CHECK(screen(machine).starts_with("\\\n"));
}

TEST_CASE("Apple 1 writes 60 characters a second (local)", "[apple1][local]") {
  TestMachine machine(kCore, kCore);
  machine.run(30);
  // a loop that writes "A" for ever
  type(machine, "0: A9 C1 20 EF FF 4C 0 0\n0R\n");
  machine.run(60);
  const auto count = [&] {
    const std::string text = screen(machine);
    return std::ranges::count(text, 'A');
  };
  const auto before = count();
  machine.run(100);
  CHECK(count() - before >= 99);
  CHECK(count() - before <= 101);
}

TEST_CASE("Apple 1 as it was sold waits for its two buttons (local)", "[apple1][local]") {
  TestMachine machine(kCore, kCore, {{"ram", std::string("8")}, {"autostart", false}, {"basic", false}});
  machine.run(60);
  CHECK(screen(machine).starts_with("_@_@"));
  machine.press({"Key Clear Screen"});
  machine.press({"Key Reset"});
  machine.run(10);
  CHECK(screen(machine).starts_with("\\\n"));
  CHECK(machine.peek(0x1000) == 0xFF); // nothing there
  CHECK(machine.peek(0xE000) == 0x00);
}

TEST_CASE("Apple 1 BASIC runs a typed line (local)", "[apple1][local]") {
  TestMachine machine(kCore, kCore);
  if (machine.peek(0xE000) != 0x4C) {
    SKIP("Apple 1 BASIC is missing from the local firmware");
  }
  machine.run(30);
  type(machine, "E000R\n");
  machine.run(30);
  CHECK(shows(machine, "\n>"));
  type(machine, "10 PRINT \"VITRINE\",6*7\n20 END\nRUN\n");
  machine.run(60);
  INFO(screen(machine));
  CHECK(shows(machine, "\nVITRINE         42\n")); // a comma goes to a tab stop
}

TEST_CASE("Apple 1 programs go straight into memory (local)", "[apple1][local]") {
  TestMachine machine(kCore, kCore);
  machine.run(30);
  const std::string text = "0300: A2 5\n: 8A 09 B0 20 EF FF CA D0 F7\n: 4C 1F FF\n300R\n";
  machine.insert("program", {text.begin(), text.end()}, "count.txt");
  type(machine, "300R\n");
  machine.run(60);
  INFO(screen(machine));
  CHECK(shows(machine, "54321"));

  TestMachine small(kCore, kCore, {{"ram", std::string("4")}});
  const std::string high = "2000: 1 2 3\n";
  CHECK_THROWS(small.insert("program", {high.begin(), high.end()}, "high.txt"));
}

TEST_CASE("Apple 1 tapes load the same in real time and accelerated (local)", "[apple1][local]") {
  const std::string name = "Mastermind (1976)(Apple)[PN A1T002X][300.03FFR, 0300R]";
  TestMachine quick(kCore, kCore);
  load_tape(quick, name, "300.3FFR", 30);
  TestMachine real(kCore, kCore, {{"accelerate", false}});
  load_tape(real, name, "300.3FFR", 30);
  const auto program = quick.memory(0x0300, 0x100);
  CHECK(program[0] == 0xA2);
  CHECK(program[1] == 0x08);
  CHECK(program == real.memory(0x0300, 0x100));
  CHECK(quick.session().core().counters().frame * 3 < real.session().core().counters().frame * 2);
}

TEST_CASE("Apple 1 loads BASIC from its cassette (local)", "[apple1][local]") {
  TestMachine machine(kCore, kCore, {{"basic", false}});
  load_tape(machine, "Apple 1 Basic (1976)(Apple)[pn A1T001X][E000.EFFFR, E000R]", "E000.EFFFR", 60);
  const auto basic = machine.memory(0xE000, 0x1000);
  const auto file = cores::testing::kLocalData / "firmware/apple1/basic.bin";
  if (std::filesystem::exists(file)) {
    const auto expected = cores::testing::read_file(file);
    REQUIRE(expected.size() == basic.size());
    const auto differs = std::ranges::mismatch(basic, expected).in1 - basic.begin();
    INFO("the first byte that differs: " << differs);
    CHECK((basic == expected));
  }
  type(machine, "E000R\nPRINT 2*3\n");
  machine.run(30);
  INFO(screen(machine));
  CHECK(shows(machine, "\n6\n"));
}

TEST_CASE("Apple 1 software from cassettes (local)", "[apple1][local]") {
  struct Title {
    const char* name;
    const char* load;
    const char* start;
    const char* shown;
  };
  constexpr Title kTitles[] = {
      {"Apple 30th (2006)(Schmenk, Dave)[load at 280.FFFR, enter at 280R]", "280.FFFR", "280R", "@@@@@@@@@@"},
      {"Codebreaker (19xx)(-)[280.BFFRE000.EFFFR, 280R]", "280.BFFRE000.EFFFR", "280R", "WOULD YOU LIKE TO PLAY"},
      {"Life (1976)(Apple)[2000.21FFR, 2000R]", "2000.21FFR", "2000R", "CONWAY'S GAME OF LIFE"},
      {"Microchess (19xx)(Jennings, Peter)[1000.18FFR, 1000R]", "1000.18FFR", "1000R", "SELECT LEVEL"},
      {"Applesoft Lite (2008)(Briel, Vince)[6000.7EFFR, 6000R]", "6000.7EFFR", "6000R", "\n]"},
      {"Blackjack (1976)(Apple)[PN A1T004X][req BASIC][4A.00FFR800.0FFFR, E2B3R]", "4A.00FFR800.0FFFR", "E2B3R\nRUN",
       "WELCOME TO 21"},
      {"Hangman (19xx)(-)[req BASIC][4A.00FFR300.3FFFR, E2B3R]", "4A.00FFR300.3FFFR", "E2B3R\nRUN",
       "WHAT IS YOUR GUESS"},
  };
  for (const Title& title : kTitles) {
    DYNAMIC_SECTION(title.name) {
      TestMachine machine(kCore, kCore);
      load_tape(machine, title.name, title.load, 130);
      type(machine, std::string(title.start) + "\n");
      const bool shown = machine.run_until([&] { return shows(machine, title.shown); }, 60 * 30);
      const auto after = screen(machine);
      INFO(after);
      CHECK(shown);
      CHECK(after.find("ERR") == std::string::npos);
    }
  }
}

TEST_CASE("Apple 1 loads a tape that is cut off at its last wave (local)", "[apple1][local]") {
  // By hand: the tape runs first, because this one begins with a click.
  TestMachine machine(kCore, kCore);
  machine.run(30);
  type(machine, "C100R\n");
  machine.run(10);
  machine.insert_file("tape", tape("ELIZA (19xx)(-)[req BASIC][4A.00FFR300.3FFFR, E2B3R]"));
  type(machine, "4A.00FFR300.3FFFR");
  machine.press({"Play Tape"}, 2, 150);
  type(machine, "\n");
  const bool done = machine.run_until([&] { return screen(machine).rfind("\n\\") != std::string::npos; }, 130 * 60);
  INFO(screen(machine));
  REQUIRE(done);
  type(machine, "E2B3R\nRUN\n");
  machine.run(60 * 10);
  INFO(screen(machine));
  CHECK(shows(machine, "ELIZA"));
}

TEST_CASE("Apple 1 records a tape and reads it back (local)", "[apple1][local]") {
  std::vector<std::uint8_t> recording;
  std::vector<std::uint8_t> saved;
  {
    TestMachine machine(kCore, kCore);
    machine.run(30);
    saved = machine.memory(0xFF00, 0x100);
    type(machine, "C100R\n");
    const auto blank = machine.session().core().service<emu::TapeDeckStatus>()->blank_tape();
    REQUIRE(blank.has_value());
    machine.insert("tape", blank->image, "blank.csw");
    machine.press({"Record Tape"}, 2, 2);
    type(machine, "FF00.FFFFW\n");
    REQUIRE(machine.run_until([&] { return screen(machine).rfind("\n\\") != std::string::npos; }, 60 * 20));
    machine.press({"Stop Tape"}, 2, 2);
    auto* bay = machine.session().core().service<emu::MediaBay>();
    const auto current = bay->current(machine.slot("tape"));
    REQUIRE(current.has_value());
    const auto written = bay->written(machine.slot("tape"), *current);
    REQUIRE(written.has_value());
    recording = written->image;
  }
  TestMachine machine(kCore, kCore);
  machine.run(30);
  machine.insert("tape", recording, "saved.csw");
  type(machine, "C100R\n0400.04FFR\n");
  machine.press({"Play Tape"}, 2, 0);
  REQUIRE(machine.run_until([&] { return screen(machine).rfind("\n\\") != std::string::npos; }, 60 * 30));
  CHECK(machine.memory(0x0400, 0x100) == saved);
}

TEST_CASE("Apple 1 states replay (local)", "[apple1][local]") {
  TestMachine machine(kCore, kCore);
  machine.run(30);
  cores::testing::check_replay(machine, 200, [](int frame) -> std::vector<std::string> {
    constexpr const char* kLine[] = {"Key F", "Key F", "Key 0", "Key 0", "Key .", "Key F", "Key F", "Key F", "Key F",
                                     "Key Return"};
    const auto index = static_cast<std::size_t>(frame / 8);
    return frame % 8 < 4 && index < std::size(kLine) ? std::vector<std::string>{kLine[index]}
                                                     : std::vector<std::string>{};
  });
}

TEST_CASE("Apple 1 states replay while a tape loads (local)", "[apple1][local]") {
  TestMachine machine(kCore, kCore);
  machine.run(30);
  type(machine, "C100R\n300.3FFR\n");
  machine.insert_file("tape", tape("Mastermind (1976)(Apple)[PN A1T002X][300.03FFR, 0300R]"));
  machine.press({"Play Tape"}, 2, 0);
  cores::testing::check_replay(machine, 400, [](int) { return std::vector<std::string>{}; });
}
