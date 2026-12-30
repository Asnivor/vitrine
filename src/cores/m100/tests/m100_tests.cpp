// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Model 100, the Tandy 102 and the Tandy 200: the listing and the computer that sends it, and the machines from
// their menus: BASIC, the serial port, tape, the printer, the clock, the switch and what the battery keeps.

#include "cores/m100/nec_basic.h"
#include "cores/m100/serial_computer.h"
#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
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

// Whether the text is anywhere in the system's own memory, where every one of these machines keeps its screen.
bool in_memory(TestMachine& machine, std::string_view text) {
  constexpr std::uint16_t kSystem = 0xF000;
  constexpr std::size_t kSize = 0x1000;
  const auto memory = machine.memory(kSystem, kSize);
  return std::string(memory.begin(), memory.end()).find(text) != std::string::npos;
}

// Types on a machine whose keys aren't where the Model 100's are.
void type_script(TestMachine& machine, std::string_view script) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "m100");
  typist.type(script);
  while (typist.busy()) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
}
void start_sister(TestMachine& machine) {
  machine.run(300);
  type_script(machine, "\n");
  REQUIRE(machine.run_until([&] { return in_memory(machine, "ytes free"); }, 300));
  machine.run(30);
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
  for (const std::string model : {"M100", "T102", "KC85"}) {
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
  type_line(machine, "RUN\"COM:98N1ENN\""); // this model's ROM wants two letters more
  CHECK(machine.run_until([&] { return machine.peek(60000) == 42 && machine.peek(60001) == 43; }, 600));
}

TEST_CASE("Model 100: machine code loads from tape and starts", "[m100][local]") {
  for (const std::string model : {"M100", "T102", "T200", "KC85"}) {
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
  for (const std::string model : {"M100", "T102", "T200", "KC85"}) {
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

TEST_CASE("PC-8201: a program in tokens is listed", "[m100]") {
  // A ROM with the words PRINT, GO TO, REM, DATA, ELSE and the function PEEK, and the operator +.
  constexpr std::size_t kTable = 0x014A;
  constexpr std::size_t kSymbols = 0x039C;
  std::vector<std::uint8_t> rom(0x400, 0);
  std::size_t next = 0x017E;
  const auto words = [&](char letter, std::vector<std::uint8_t> list) {
    const std::size_t entry = kTable + 2 * static_cast<std::size_t>(letter - 'A');
    rom[entry] = static_cast<std::uint8_t>(next & 0xFF);
    rom[entry + 1] = static_cast<std::uint8_t>(next >> 8);
    for (const std::uint8_t byte : list) {
      rom[next++] = byte;
    }
    ++next;
  };
  for (char letter = 'A'; letter <= 'Z'; ++letter) {
    switch (letter) {
    case 'D':
      words(letter, {'A', 'T', 'A' | 0x80, 0x84});
      break;
    case 'E':
      words(letter, {'L', 'S', 'E' | 0x80, 0xA1});
      break;
    case 'G':
      words(letter, {'O', ' ', 'T', 'O' | 0x80, 0x89});
      break;
    case 'P':
      words(letter, {'E', 'E', 'K' | 0x80, 0x17, 'R', 'I', 'N', 'T' | 0x80, 0x91});
      break;
    case 'R':
      words(letter, {'E', 'M' | 0x80, 0x8F});
      break;
    default:
      words(letter, {});
      break;
    }
  }
  rom[kSymbols] = '+' | 0x80;
  rom[kSymbols + 1] = 0xF3;

  // Each line's body; the links are worked out as the machine would.
  const std::vector<std::pair<int, std::vector<std::uint8_t>>> lines = {
      {10, {0x91, 0x0F, 200, 0xF3, 0x12, 0xF3, 0x1C, 0x00, 0x01, 0xF3, 0x0C, 0xFF, 0xF0}},
      {20, {0x91, 0xFF, 0x97, '(', 0x1C, 0x10, 0x27, ')', ':', 0xA1, 0x91, '"', 0x91, '"'}},
      {30, {0x91, 0x1D, 0x00, 0x00, 0x40, 0x81, 0xF3, 0x1D, 0x00, 0x24, 0x74, 0x94}},
      {40, {0x84, 'A', 0x91, ':', 0x8F, 0xE4, 'x', 0x91}},
      {50, {0x89, ' ', 0x0E, 10, 0}},
  };
  std::vector<std::uint8_t> file;
  int address = 0x8001;
  for (const auto& [number, body] : lines) {
    address += static_cast<int>(body.size()) + 5;
    file.push_back(static_cast<std::uint8_t>(address & 0xFF));
    file.push_back(static_cast<std::uint8_t>(address >> 8));
    file.push_back(static_cast<std::uint8_t>(number));
    file.push_back(0);
    file.insert(file.end(), body.begin(), body.end());
    file.push_back(0);
  }
  file.insert(file.end(), {0, 0});
  const auto listing = cores::m100::list_nec_program(file, rom);
  REQUIRE(listing.has_value());
  CHECK(*listing == "10 PRINT200+1+256+&HF0FF\r\n20 PRINTPEEK(10000)ELSEPRINT\"\x91\"\r\n30 PRINT1.5+1000000!\r\n"
                    "40 DATAA\x91'x\x91\r\n50 GOTO 10\r\n");
  file[0] = static_cast<std::uint8_t>(file[0] + 1); // the first line's own address isn't known: the second is wrong
  CHECK_FALSE(cores::m100::list_nec_program(file, rom).has_value());
  CHECK_FALSE(cores::m100::list_nec_program(bytes("10 PRINT\r\n"), rom).has_value());
}

TEST_CASE("Kyotronic 85, Olivetti M10 and NEC PC-8201: the menu, and BASIC", "[m100][local]") {
  for (const std::string model : {"KC85", "M10", "PC8201A", "PC8201"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("m100", model);
      start_sister(machine);
      type_script(machine, "PRINT 6*7;\"OK\"\n");
      CHECK(machine.run_until([&] { return in_memory(machine, " 42 ok"); }, 120));
      CHECK(machine.lit_pixels() > 200);
      check_controls(machine);
    }
  }
}

TEST_CASE("Olivetti M10: each country's keyboard types what is on its keys", "[m100][local]") {
  for (const std::string keyboard : {"qwerty", "qwertz", "qzerty", "azerty"}) {
    DYNAMIC_SECTION(keyboard) {
      TestMachine machine("m100", "M10", {{"m10_keyboard", keyboard}});
      start_sister(machine);
      type_script(machine, "PRINT \"qwyzam0123456789\";(7+5)*3-2/1\n");
      CHECK(machine.run_until([&] { return in_memory(machine, "qwyzam0123456789 34 "); }, 120));
    }
  }
}

TEST_CASE("PC-8201: its banks of memory", "[m100][local]") {
  TestMachine machine("m100", "PC8201A", {{"ram", std::string("96")}});
  start_sister(machine);
  type_script(machine, "POKE 40000,42\n");
  CHECK(machine.peek(40000) == 42);
  TestMachine small("m100", "PC8201A", {{"ram", std::string("16")}});
  start_sister(small);
  CHECK(small.peek(40000) == 0xFF); // nothing there
}

TEST_CASE("Olivetti M10 and NEC PC-8201: a listing comes in by the serial port and runs", "[m100][local]") {
  for (const std::string model : {"KC85", "M10", "PC8201A", "PC8201"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("m100", model);
      std::string program;
      for (int line = 10; line < 400; line += 10) {
        program += std::to_string(line) + " A=A+1:REM " + std::string(40, 'x') + "\n";
      }
      program += "400 POKE 60000,A\n";
      machine.insert("serial", bytes(program), "SUM.BA");
      start_sister(machine);
      type_script(machine, model == "M10" || model == "KC85" ? "RUN\"COM:98N1E\"\n" : "RUN\"COM:9N81XN\"\n");
      CHECK(machine.run_until([&] { return machine.peek(60000) == 39; }, 1500));
    }
  }
}

TEST_CASE("Olivetti M10 and NEC PC-8201: machine code loads from tape and starts", "[m100][local]") {
  for (const std::string model : {"KC85", "M10", "PC8201A", "PC8201"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("m100", model);
      const std::vector<std::uint8_t> program = {0x50, 0xC3, 6, 0, 0x50, 0xC3, 0x3E, 42, 0x32, 0x60, 0xEA, 0xC9};
      machine.insert("tape", program, "GO.CO");
      start_sister(machine);
      type_script(machine, "CLEAR 256,50000\n");
      type_script(machine, model == "M10" || model == "KC85" ? "RUNM\"CAS:\"\n{Play}"
                                                             : "BLOAD\"CAS:\"\n{Play}{Tape}EXEC 50000\n");
      CHECK(machine.run_until([&] { return machine.peek(60000) == 42; }, 2400));
    }
  }
}

TEST_CASE("PC-8201: a recorded BASIC program loads and runs", "[m100][local]") {
  TestMachine machine("m100", "PC8201");
  machine.insert_file("tape", cores::testing::kLocalData /
                                  "tandy2/tape/PYUN!, THE (1984-12)(Kanda, Hiroshi)(JP)[Micom BASIC].wav");
  start_sister(machine);
  type_script(machine, "CLOAD\n{Play}{Tape}");
  machine.run(60);
  type_script(machine, "PRINT \"left\";FRE(0)\n");
  CHECK(machine.run_until([&] { return in_memory(machine, "left "); }, 120));
  CHECK_FALSE(in_memory(machine, "rror"));
}

TEST_CASE("PC-8201: what it saves on tape loads again", "[m100][local]") {
  TestMachine machine("m100", "PC8201A");
  start_sister(machine);
  type_script(machine, "10 POKE 60000,42\n");
  machine.press({"Record Tape"});
  type_script(machine, "CSAVE\"SELF\"\n");
  machine.run(1200);
  machine.press({"Stop Tape"});
  type_script(machine, "NEW\n");
  machine.press({"Rewind Tape"});
  type_script(machine, "CLOAD\n{Play}{Tape}RUN\n");
  CHECK(machine.run_until([&] { return machine.peek(60000) == 42; }, 300));
}

TEST_CASE("Olivetti M10 and NEC PC-8201: a run replays from a savestate", "[m100][local]") {
  for (const std::string model : {"KC85", "M10", "PC8201A", "PC8201"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("m100", model);
      cores::testing::check_replay(machine, 900, [](int frame) -> std::vector<std::string> {
        constexpr int kEvery = 60;
        return frame >= 300 && frame % kEvery < 6 ? std::vector<std::string>{"Key Enter"} : std::vector<std::string>{};
      });
    }
  }
}
