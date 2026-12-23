// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Model 100, the Tandy 102 and the Tandy 200: the listing and the computer that sends it, and the machines from
// their menus: BASIC, the serial port, tape, the printer, the clock, the switch and what the battery keeps.

#include "cores/m100/serial_computer.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::m100::SerialComputer;
using cores::testing::TestMachine;

std::vector<std::uint8_t> bytes(std::string_view text) { return {text.begin(), text.end()}; }

// A ROM with BASIC's words where these machines have them: "W0", "W1" and so on, and REM, DATA and PRINT.
std::vector<std::uint8_t> rom_with_words() {
  std::vector<std::uint8_t> rom(0x80, 0);
  for (int token = 0x80; token < 0x100; ++token) {
    std::string word = "W" + std::to_string(token);
    if (token == 0x83) {
      word = "DATA";
    } else if (token == 0x8E) {
      word = "REM";
    } else if (token == 0x91) {
      word = "ELSE";
    } else if (token == 0xA3) {
      word = "PRINT";
    }
    word[0] = static_cast<char>(word[0] | 0x80);
    rom.insert(rom.end(), word.begin(), word.end());
  }
  rom.push_back(0x80);
  return rom;
}

// The text on a Model 100's or a Tandy 102's screen, which the ROM keeps at &FE00.
std::string screen(TestMachine& machine) {
  constexpr std::uint16_t kText = 0xFE00;
  constexpr std::size_t kLetters = 320;
  const auto text = machine.memory(kText, kLetters);
  return {text.begin(), text.end()};
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

constexpr int kHold = 6; // frames

// Types a line of BASIC. The keys are named by their unshifted letters.
void type_line(TestMachine& machine, std::string_view text) {
  constexpr std::string_view kShifted = "!@#$%^&*()_+:\"<>?";
  constexpr std::string_view kPlain = "1234567890-=;',./";
  for (const char c : text) {
    const std::size_t at = kShifted.find(c);
    if (at != std::string_view::npos) {
      machine.press_shifted("Key Shift", "Key " + std::string(1, kPlain[at]), kHold, kHold);
    } else {
      machine.type(std::string_view(&c, 1), kHold, kHold);
    }
  }
  machine.type("\n", kHold, kHold);
}

// Past the menu, where BASIC is the first choice.
void start_basic(TestMachine& machine) {
  REQUIRE(machine.run_until([&] { return shows(machine, "BASIC"); }, 600));
  machine.run(60);
  machine.type("\n", kHold, kHold);
  REQUIRE(machine.run_until([&] { return shows(machine, "Bytes free"); }, 300));
  machine.run(30);
}

} // namespace

TEST_CASE("Model 100: a program in tokens is listed", "[m100]") {
  const auto rom = rom_with_words();
  const std::vector<std::uint8_t> file = {
      0x20, 0x80, 10,  0, 0xA3, '"', 0xA3, '"', ':',  0x91, 0xA3, 0, // PRINT"."ELSEPRINT
      0x30, 0x80, 20,  0, ':',  0x8E, 0xFF, 'a', 0xA3, 0,            // ' and a graphic
      0x40, 0x80, 232, 3, 0x83, 0xA3, 0,                             // 1000 DATA
      0,    0,
  };
  const auto listing = cores::m100::list_program(file, rom);
  REQUIRE(listing.has_value());
  CHECK(*listing == "10 PRINT\"\xA3\"ELSEPRINT\r\n20 'a\xA3\r\n1000 DATA\xA3\r\n");
  CHECK_FALSE(cores::m100::list_program(bytes("10 PRINT\r\n"), rom).has_value());
  CHECK_FALSE(cores::m100::list_program({}, rom).has_value());
}

TEST_CASE("Model 100: the computer on the serial port waits for the machine", "[m100]") {
  SerialComputer computer;
  computer.insert(bytes("AB\nC\r\n"), {});
  std::int64_t clock = 0;
  CHECK_FALSE(computer.next(clock, true).has_value()); // the port is shut
  computer.set_open(true);
  CHECK(computer.next(clock, true) == std::uint8_t{'A'});
  CHECK_FALSE(computer.next(clock, true).has_value()); // still on the line
  clock += 1000;
  CHECK_FALSE(computer.next(clock, false).has_value()); // the last byte hasn't been read
  CHECK(computer.heard(0x13));
  CHECK_FALSE(computer.next(clock, true).has_value());
  CHECK(computer.heard(0x11));
  std::string rest;
  while (const auto byte = computer.next(clock, true)) {
    rest += static_cast<char>(*byte);
    clock += 1000;
  }
  CHECK(rest == "B\rC\r\x1A");
  CHECK_FALSE(computer.heard(0x13)); // over: what the machine sends is its own
  computer.set_open(false);
  computer.set_open(true);
  CHECK(computer.next(clock, true) == std::uint8_t{'A'});
}

TEST_CASE("Model 100: the menu, and BASIC", "[m100][local]") {
  for (const std::string model : {"M100", "T102"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("m100", model);
      start_basic(machine);
      type_line(machine, "PRINT 6*7;\"OK\"");
      CHECK(machine.run_until([&] { return shows(machine, " 42 ok"); }, 120));
      CHECK(machine.lit_pixels() > 200);
      check_controls(machine);
    }
  }
}

TEST_CASE("Tandy 200: the menu, and BASIC", "[m100][local]") {
  TestMachine machine("m100", "T200");
  machine.run(300);
  const int menu = machine.lit_pixels();
  CHECK(menu > 500);
  machine.type("\n", kHold, kHold);
  machine.run(120);
  const int basic = machine.lit_pixels();
  CHECK(basic > 100);
  CHECK(basic != menu);
  type_line(machine, "POKE 60000,42");
  machine.run(60);
  CHECK(machine.peek(60000) == 42);
}

TEST_CASE("Model 100: a listing comes in by the serial port and runs", "[m100][local]") {
  TestMachine machine("m100", "M100");
  std::string program;
  for (int line = 10; line < 400; line += 10) { // longer than the machine's buffer, so it must stop the sender
    program += std::to_string(line) + " A=A+1:REM " + std::string(40, 'x') + "\n";
  }
  program += "400 PRINT \"SUM\";A\n";
  machine.insert("serial", bytes(program), "SUM.BA");
  start_basic(machine);
  type_line(machine, "RUN\"COM:98N1E\"");
  CHECK(machine.run_until([&] { return shows(machine, "SUM 39"); }, 1200));
}

TEST_CASE("Tandy 200: a listing comes in by the serial port and runs", "[m100][local]") {
  TestMachine machine("m100", "T200");
  machine.insert("serial", bytes("10 POKE 60000,42\n20 POKE 60001,43\n"), "POKES.BA");
  machine.run(300);
  machine.type("\n", kHold, kHold);
  machine.run(120);
  type_line(machine, "RUN\"COM:98N1E\"");
  CHECK(machine.run_until([&] { return machine.peek(60000) == 42 && machine.peek(60001) == 43; }, 600));
}

TEST_CASE("Model 100: machine code loads from tape and starts", "[m100][local]") {
  for (const std::string model : {"M100", "T102", "T200"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("m100", model);
      // At 50000: store 42 at 60000 and return.
      const std::vector<std::uint8_t> program = {0x50, 0xC3, 6, 0, 0x50, 0xC3, 0x3E, 42, 0x32, 0x60, 0xEA, 0xC9};
      machine.insert("tape", program, "GO.CO");
      machine.run(300);
      machine.type("\n", kHold, kHold);
      machine.run(120);
      type_line(machine, "CLEAR 256,50000");
      type_line(machine, "RUNM\"CAS:\"");
      machine.press({"Play Tape"});
      CHECK(machine.run_until([&] { return machine.peek(60000) == 42; }, 2400));
    }
  }
}

TEST_CASE("Model 100: LPRINT reaches the printer", "[m100][local]") {
  for (const std::string model : {"M100", "T200"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("m100", model);
      machine.run(300);
      machine.type("\n", kHold, kHold);
      machine.run(120);
      const auto* printer = machine.session().core().service<emu::Printer>();
      REQUIRE(printer != nullptr);
      machine.type("LPRINT 34", kHold, kHold);
      std::string paper;
      auto input = machine.session().make_input();
      input.set_pressed(*machine.session().controller().find_button("Key Enter"), true);
      for (int frame = 0; frame < 30; ++frame) {
        machine.session().run_frame(input);
        for (const std::uint8_t byte : printer->printed()) {
          paper += static_cast<char>(byte);
        }
      }
      CHECK(paper.find(" 34") != std::string::npos);
    }
  }
}

TEST_CASE("Model 100: the switch, the button at the back and the battery", "[m100][local]") {
  TestMachine machine("m100", "M100");
  start_basic(machine);
  type_line(machine, "TIME$=\"12:34:00\"");
  type_line(machine, "POKE 60000,42");
  CHECK(machine.peek(60000) == 42);
  machine.press({"Power Switch"});
  machine.run(60);
  CHECK(machine.lit_pixels() == 0);
  machine.run(600); // off, with its clock going
  machine.press({"Power Switch"});
  machine.run(120);
  CHECK(machine.lit_pixels() > 0);
  CHECK(machine.peek(60000) == 42);
  type_line(machine, "PRINT TIME$");
  CHECK(machine.run_until([&] { return shows(machine, "12:34:"); }, 60));

  auto* battery = machine.session().core().service<emu::SaveRam>();
  REQUIRE(battery != nullptr);
  const auto kept = battery->save_ram();
  machine.press({"Reset"});
  machine.run(120);
  CHECK(shows(machine, "BASIC"));
  CHECK(machine.peek(60000) == 42);
  machine.press({"Power"}); // the battery out
  machine.run(120);
  CHECK(machine.peek(60000) != 42);
  battery->load_save_ram(kept);
  CHECK(machine.peek(60000) == 42);
}

TEST_CASE("Model 100: a run replays from a savestate", "[m100][local]") {
  for (const std::string model : {"M100", "T102", "T200"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("m100", model);
      machine.insert("serial", bytes("10 SOUND 5000,20:GOTO 10\n"), "S.BA");
      cores::testing::check_replay(machine, 900, [](int frame) -> std::vector<std::string> {
        constexpr int kStart = 300;
        constexpr int kEvery = 8;
        static const std::vector<std::vector<std::string>> kKeys = {
            {"Key Enter"},          {},          {},          {},          {},          {},          {},
            {"Key R"},              {"Key U"},   {"Key N"},   {"Key Shift", "Key '"}, {"Key C"}, {"Key O"}, {"Key M"},
            {"Key Shift", "Key ;"}, {"Key 9"},   {"Key 8"},   {"Key N"},   {"Key 1"},   {"Key E"},   {"Key Enter"},
        };
        const int step = (frame - kStart) / kEvery;
        const bool typed = frame >= kStart && step < static_cast<int>(kKeys.size()) && (frame - kStart) % kEvery < 4;
        return typed ? kKeys[static_cast<std::size_t>(step)] : std::vector<std::string>{};
      });
    }
  }
}

TEST_CASE("Model 100: Cross Chase, from tape", "[m100][local]") {
  TestMachine machine("m100", "M100");
  machine.insert_file("tape", cores::testing::kLocalData / "handhelds/tosec-m100" /
                                      "Tandy Radio Shack TRS-80 Model 100 - Games - [CO] (TOSEC-v2021-07-25)" /
                                      "Cross Chase (2020-04-02)(Caruso, Fabrizio)" /
                                      "Cross Chase (2020-04-02)(Caruso, Fabrizio).co");
  start_basic(machine);
  type_line(machine, "CLEAR 256,50000");
  type_line(machine, "RUNM\"CAS:\"");
  machine.press({"Play Tape"});
  machine.run(9000);
  CHECK_FALSE(shows(machine, "Error"));
  CHECK_FALSE(shows(machine, "Exe:")); // the game has cleared the ROM's words
  CHECK(machine.lit_pixels() > 100);
}
