// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/apple2/clones.h"
#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::apple2::CloneBoard;
using cores::apple2::Model;
using cores::testing::TestMachine;

namespace {

// The 40-column text page, a line for each row, without the inverse and flashing marks.
std::string screen(TestMachine& machine) {
  std::string text;
  for (int row = 0; row < 24; ++row) {
    const auto start = static_cast<std::uint16_t>((row & 7) * 0x80 + (row >> 3) * 40 + 0x400);
    for (int column = 0; column < 40; ++column) {
      const auto code = machine.peek(static_cast<std::uint16_t>(start + column), "Main RAM") & 0x7F;
      text += static_cast<char>(code < ' ' ? code + 0x40 : code);
    }
    text += '\n';
  }
  return text;
}

bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

// Types as the auto-typist does, and gives what was printed meanwhile.
std::string enter(TestMachine& machine, std::string_view text) {
  std::string paper;
  host::Typist typist(machine.session().core(), "apple2");
  typist.type(text);
  const auto* printer = machine.session().core().service<emu::Printer>();
  while (typist.busy()) {
    auto input = machine.session().make_input();
    typist.fill(input);
    machine.session().run_frame(input);
    for (const auto byte : printer != nullptr ? printer->printed() : std::vector<std::uint8_t>{}) {
      paper += static_cast<char>(byte & 0x7F);
    }
  }
  return paper;
}

struct Clone {
  const char* model;
  const char* title;
};
constexpr Clone kClones[] = {
    {"Ace100", "ACE 100"},   {"Ace1000", "ACE 1000"},    {"Unitron", "UNITRON"},
    {"CEC1", "VERSION1.21"}, {"CECE", "CEC-E"},          {"CECG", "CEC-G"},
    {"CECM", "VERSION 1.0"}, {"CEC2000", "VERSION 3.0"}, {"TK3000", "TK3000//e"},
};

// To BASIC, with capitals.
void start_basic(TestMachine& machine, const Clone& clone) {
  REQUIRE(machine.run_until([&] { return shows(machine, clone.title); }, 300));
  machine.run(250); // the CECs beep a tune first
  if (std::string_view(clone.model) == "TK3000") {
    machine.press({"Key Caps Lock"});
  }
}

} // namespace

TEST_CASE("The China Education Computers show ROM where others have auxiliary RAM", "[apple2][clones]") {
  std::vector<std::uint8_t> system(0x10000), chinese(0x40000);
  system[0x0000] = 1; // the first ROM, then the second
  system[0x8000] = 2;
  system[0x4100] = 3;
  system[0xC100] = 4;
  system[0x6000] = 5;
  system[0xE000] = 6;
  chinese[0x8000] = 7;
  CloneBoard board(Model::Cec1, system, chinese);
  CloneBoard::View view{};
  CHECK(board.peek(0x8000, view) == CloneBoard::kNotMine);
  view.ramrd = true;
  CHECK(board.peek(0x8000, view) == 2);
  CHECK(board.colour());
  board.write_port(0xB0, 0x22);
  CHECK(board.peek_port(0xB0, false) == 0x22);
  CHECK(board.peek(0x8000, view) == 1);
  CHECK(board.peek(0x4000, view) == 7);
  CHECK_FALSE(board.colour());
  view = {};
  CHECK(board.peek(0xC100, view) == 4);
  CHECK(board.peek(0xE000, view) == 5);
  view.intcxrom = view.lc_read = true;
  CHECK(board.peek(0xC100, view) == 3);
  CHECK(board.peek(0xE000, view) == CloneBoard::kNotMine); // the language card
  view.altzp = true;
  CHECK(board.peek(0xE000, view) == 6);
}

TEST_CASE("The later Franklins' function keys are taken when they are read", "[apple2][clones]") {
  const std::vector<std::uint8_t> system(0x8000);
  for (const auto& [model, port] : {std::pair{Model::Ace500, 0xB4u}, std::pair{Model::Ace2200, 0x27u}}) {
    CloneBoard board(model, system, {});
    CHECK(board.peek_port(port, false) == 0x80);
    board.press_function_key();
    CHECK(board.peek_port(port, false) == 0);
    CHECK(board.read_port(port));
    CHECK(board.peek_port(port, false) == 0x80);
  }
}

TEST_CASE("The Apple II's relatives calculate in BASIC (local)", "[apple2][clones]") {
  for (const auto& clone : kClones) {
    INFO(clone.model);
    TestMachine machine("apple2", clone.model, {{"disk_card", false}});
    start_basic(machine, clone);
    enter(machine, "PRINT \"A&(\";6*7\n~30");
    INFO(screen(machine));
    CHECK(shows(machine, "PRINT \"A&(\";6*7"));
    CHECK(shows(machine, "\nA&(42 "));
  }
}

TEST_CASE("A tape recorded on an Apple II plays without being taken out (local)", "[apple2][clones]") {
  for (const auto& clone : {Clone{"IIe", "Apple ]["}, kClones[2]}) { // and the Unitron
    INFO(clone.model);
    TestMachine machine("apple2", clone.model, {{"disk_card", false}});
    auto* deck = machine.session().core().service<emu::TapeDeckStatus>();
    REQUIRE(deck != nullptr);
    machine.insert("tape", deck->blank_tape().value().image, "blank.csw");
    start_basic(machine, clone);
    enter(machine, " 10 PRINT 6*7\n{Record Tape}SAVE\n~1500{Stop Tape}{RTZ Tape}NEW\nLOAD\n{Play Tape}~1500LIST\n~30");
    INFO(screen(machine));
    CHECK(shows(machine, "10  PRINT 6 * 7"));
  }
}

TEST_CASE("The TK3000's Mode key changes its letters (local)", "[apple2][clones]") {
  TestMachine machine("apple2", "TK3000", {{"disk_card", false}});
  machine.run(300);
  enter(machine, "[]~30");
  const auto english = machine.picture();
  machine.press({"Key Mode"});
  machine.run(10);
  CHECK(machine.rows_changed(english) > 0); // the brackets are accented letters in Portuguese
}

TEST_CASE("The CEC-I finds Chinese characters by their sound (local)", "[apple2][clones]") {
  TestMachine machine("apple2", "CEC1", {{"disk_card", false}});
  start_basic(machine, kClones[3]);
  machine.press({"Key CN"});
  machine.run(60);
  machine.press({"Key F2"});
  machine.run(30);
  const auto before = machine.picture();
  enter(machine, "ZHONG ~30");
  // The characters come on the bottom line alone, sixteen lines high.
  const int changed = machine.rows_changed(before);
  CHECK(changed >= 8);
  CHECK(changed <= 64);
}

TEST_CASE("The later Franklins look for a disk and print (local)", "[apple2][clones]") {
  for (const char* model : {"Ace2200", "Ace500"}) {
    INFO(model);
    TestMachine machine("apple2", model);
    CHECK(machine.run_until([&] { return shows(machine, "ACE "); }, 300));
    machine.run(200);
    machine.press({"Reset"});
    machine.run(60);
    REQUIRE(shows(machine, "]"));
    enter(machine, "{Caps Lock}PR#1\n~30");
    const auto paper = enter(machine, "PRINT 6*7\n~120");
    INFO(paper);
    CHECK(paper.find("42\r") != std::string::npos);
  }
}

TEST_CASE("The Apple II's relatives play back from a state (local)", "[apple2][clones]") {
  for (const char* model : {"Ace1000", "Unitron", "CEC1", "CECM", "TK3000", "Ace2200", "Ace500"}) {
    INFO(model);
    TestMachine machine("apple2", model);
    machine.run(60);
    cores::testing::check_replay(machine, 240, [](int frame) {
      return frame % 40 < 4 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
    });
    cores::testing::check_controls(machine);
  }
}
