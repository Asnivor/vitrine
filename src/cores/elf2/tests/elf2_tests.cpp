// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Netronics ELF II: programs keyed in by its switches, the Giant Board's monitor and tapes, games from files, Tiny
// BASIC and states.

#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "cdp1802/emma02/data/Elf";

// Two digits and IN for each byte.
void key_in(TestMachine& machine, std::string_view digits) {
  for (std::size_t index = 0; index + 1 < digits.size(); index += 2) {
    machine.press({std::string("Pad ") + digits[index]}, 3, 3);
    machine.press({std::string("Pad ") + digits[index + 1]}, 3, 3);
    machine.press({"Input"}, 3, 3);
  }
}

std::uint64_t register_of(TestMachine& machine, std::string_view name) {
  for (const auto& reg : machine.session().core().service<emu::Debuggable>()->registers()) {
    if (reg.name == name) {
      return reg.value;
    }
  }
  FAIL("no register " << name);
  return 0;
}

bool tape_playing(TestMachine& machine) { return machine.session().core().service<emu::TapeDeckStatus>()->playing(); }

// What Full BASIC's terminal shows, without the blanks at the end.
std::string terminal_text(TestMachine& machine) {
  const auto* domain = machine.session().core().service<emu::MemoryDomains>()->find("Terminal");
  std::string text;
  for (std::uint64_t at = 0; at < domain->size(); ++at) {
    text += static_cast<char>(domain->peek(at));
  }
  return text.substr(0, text.find_last_not_of(' ') + 1);
}
bool shown(TestMachine& machine, std::string_view wanted) {
  return terminal_text(machine).find(wanted) != std::string::npos;
}

// Types a line there and waits for BASIC's prompt, or for a time: SAVE ends without one.
void type_line(TestMachine& machine, const std::string& text, int frames = 0) {
  host::Typist typist(machine.session().core(), "elf2");
  typist.type(text + "\n");
  while (typist.busy()) {
    auto input = machine.session().make_input();
    typist.fill(input);
    machine.session().run_frame(input);
  }
  machine.run(30 + frames);
  if (frames != 0) {
    return;
  }
  INFO(text);
  REQUIRE(machine.run_until([&] { return terminal_text(machine).ends_with(':'); }, 4000));
  machine.run(10);
}

} // namespace

TEST_CASE("ELF II programs are keyed in with LOAD and IN", "[elf2]") {
  TestMachine machine("elf2", "elf2", {{"ram", std::string("256")}, {"giant_board", false}});
  machine.press({"Run"}, 3, 3); // down: reset
  machine.press({"Load"}, 3, 3);
  key_in(machine, "7B300100");
  CHECK(machine.memory(0, 3) == std::vector<std::uint8_t>{0x7B, 0x30, 0x01});
  CHECK(machine.peek(0x1200) == 0x7B); // the 256 bytes are everywhere
  CHECK(register_of(machine, "Q") == 0);
  machine.press({"Load"}, 3, 3);
  machine.press({"Run"}, 3, 3);
  CHECK(register_of(machine, "Q") == 1);

  // with M/P up, IN looks at memory and changes nothing
  machine.press({"Run"}, 3, 3);
  machine.press({"Memory Protect"}, 3, 3);
  machine.press({"Load"}, 3, 3);
  key_in(machine, "FFFF");
  CHECK(machine.memory(0, 3) == std::vector<std::uint8_t>{0x7B, 0x30, 0x01});
  cores::testing::check_controls(machine);
}

TEST_CASE("ELF II displays, and the IN key's flag", "[elf2]") {
  TestMachine machine("elf2", "elf2", {{"giant_board", false}});
  machine.run(2);
  const auto dark = machine.lit_pixels();
  // SEX 0 at 0; OUT 4 shows the 88 after it; BN4 here; SEQ; BR here
  machine.insert("program", {0xE0, 0x64, 0x88, 0x3F, 0x03, 0x7B, 0x30, 0x06}, "show.ram");
  machine.run(5);
  CHECK(register_of(machine, "Q") == 0);
  CHECK(machine.lit_pixels() == dark); // the same bars, but alight
  machine.press({"Input"}, 3, 3);
  CHECK(register_of(machine, "Q") == 1);
}

TEST_CASE("ELF II Giant Board monitor (local)", "[elf2][local]") {
  TestMachine machine("elf2", "elf2");
  machine.run(20);
  CHECK((register_of(machine, "PC") & 0xFF00) == 0xF000); // waiting for a command
  // 02 writes memory: from 0300, the bytes A5 and 5A
  key_in(machine, "020300A55A");
  CHECK(machine.peek(0x300) == 0xA5);
  CHECK(machine.peek(0x301) == 0x5A);
  // 00 runs a program: SEQ; BR here
  machine.press({"Reset"}, 3, 5);
  key_in(machine, "0204007B300100");
  machine.press({"Reset"}, 3, 5);
  key_in(machine, "000400");
  CHECK(register_of(machine, "PC") >= 0x400);
  CHECK(register_of(machine, "PC") < 0x410);
}

TEST_CASE("ELF II tapes save and load through the Giant Board (local)", "[elf2][local]") {
  constexpr std::size_t kBytes = 0x101;
  std::vector<std::uint8_t> loaded[2];
  std::uint64_t frames[2] = {};
  for (const bool accelerate : {false, true}) {
    INFO((accelerate ? "accelerated" : "in real time"));
    TestMachine machine("elf2", "elf2", {{"accelerate", accelerate}});
    std::vector<std::uint8_t> block(0x500 + kBytes);
    block[0] = 0xC0; // still the jump to the monitor
    block[1] = 0xF0;
    for (std::size_t index = 0; index < kBytes; ++index) {
      block[0x500 + index] = static_cast<std::uint8_t>(index * 37 + (index >> 5));
    }
    machine.insert("program", block, "block.ram");
    machine.run(20);
    machine.press({"Record Tape"}, 1, 0);
    key_in(machine, "030500060000"); // 03 writes a tape, from 0500 to 0600, at another IN
    machine.run(1700);
    machine.press({"Stop Tape"}, 1, 1);
    machine.press({"Rewind Tape"}, 1, 1);
    machine.press({"Reset"}, 3, 20);
    machine.press({"Play Tape"}, 1, 0);
    const auto start = machine.session().core().counters().frame;
    key_in(machine, "040700080000"); // 04 reads one, to 0700 to 0800
    REQUIRE(machine.run_until([&] { return !tape_playing(machine); }, 3000));
    const int index = accelerate ? 1 : 0;
    frames[index] = machine.session().core().counters().frame - start;
    loaded[index] = machine.memory(0x700, kBytes);
    CHECK(loaded[index] == std::vector<std::uint8_t>(block.begin() + 0x500, block.end()));
  }
  CHECK(loaded[0] == loaded[1]);
  CHECK(frames[1] < frames[0]);
}

TEST_CASE("ELF II games run (local)", "[elf2][local]") {
  for (const char* game :
       {"Games/Space Invaders.bin", "Games/Blockade.hex", "Games/kaleidoscope.cos", "Games/elfinvad.bin"}) {
    DYNAMIC_SECTION(game) {
      TestMachine machine("elf2", "elf2");
      machine.insert_file("program", kSoftware / game);
      const int panel = machine.lit_pixels();
      machine.run(300);
      CHECK(machine.lit_pixels() > panel + 200);
    }
  }
}

TEST_CASE("ELF II runs CHIP-8 programs (local)", "[elf2][local]") {
  TestMachine machine("elf2", "elf2");
  // store 5 at 0300; wait for a key and store that
  machine.insert("program", {0x60, 0x05, 0xA3, 0x00, 0xF0, 0x55, 0xF0, 0x0A, 0xA3, 0x20, 0xF0, 0x55, 0x12, 0x0C},
                 "keys.ch8");
  machine.run(60);
  CHECK(machine.peek(0x300) == 5);
  machine.press({"Pad 7"}, 8, 8);
  CHECK(machine.peek(0x320) == 7);
}

TEST_CASE("ELF II Tiny BASIC (local)", "[elf2][local]") {
  TestMachine machine("elf2", "elf2", {{"ascii_keyboard", true}});
  machine.insert_file("program", kSoftware / "netronic.tinyBasic.hex");
  machine.run(200);
  const int prompt = machine.lit_pixels();
  machine.press({"Key Enter"}, 6, 20);
  machine.type("PRINT 42\n", 6, 8);
  machine.run(20);
  CHECK(machine.lit_pixels() > prompt + 100);
  cores::testing::check_controls(machine);
}

TEST_CASE("ELF II states round-trip and replay (local)", "[elf2][local]") {
  const auto play = [](int frame) -> std::vector<std::string> {
    const bool down = frame > 60 && (frame / 6) % 3 == 0;
    return down ? std::vector<std::string>{(frame / 18) % 2 == 0 ? "Pad 5" : "Input"} : std::vector<std::string>{};
  };
  SECTION("the monitor") {
    TestMachine machine("elf2", "elf2");
    cores::testing::check_replay(machine, 301, play);
  }
  SECTION("a game") {
    TestMachine machine("elf2", "elf2");
    machine.insert_file("program", kSoftware / "Games/Space Invaders.bin");
    cores::testing::check_replay(machine, 501, play);
  }
  SECTION("Full BASIC") {
    TestMachine machine("elf2", "elf2", {{"full_basic", true}});
    const std::vector<std::string> keys = {"6", "4", "Return", "", "", "", "", "", "", "", "", "", "P", "I"};
    cores::testing::check_replay(machine, 601, [&](int frame) -> std::vector<std::string> {
      const auto at = static_cast<std::size_t>(std::max(frame - 200, 0) / 20);
      const bool down = frame >= 200 && frame % 20 < 4 && at < keys.size() && !keys[at].empty();
      return down ? std::vector<std::string>{"Key " + keys[at]} : std::vector<std::string>{};
    });
  }
}

TEST_CASE("ELF II Full BASIC does its sums on the calculator chip (local)", "[elf2][local]") {
  TestMachine machine("elf2", "elf2", {{"full_basic", true}});
  REQUIRE(machine.run_until([&] { return shown(machine, "WIDTH<32-64>?"); }, 400));
  type_line(machine, "64");
  CHECK(shown(machine, "NETRONICS BASIC LEV III"));
  type_line(machine, "PRINT #2SQRT;#30SIN");
  CHECK(shown(machine, "1.41421360.5"));
  type_line(machine, "PRINT #1#0/");
  CHECK(shown(machine, "CONDITION #")); // the chip's error flag

  // a program, to a tape and back
  type_line(machine, "10 A=#22#7/");
  type_line(machine, "20 PRINT A");
  type_line(machine, "30 END");
  machine.press({"Record Tape"}, 3, 3);
  type_line(machine, "SAVE", 1000);
  machine.press({"Stop Tape"}, 3, 3);
  type_line(machine, "NEW");
  machine.press({"Rewind Tape"}, 3, 60);
  machine.press({"Play Tape"}, 3, 3);
  type_line(machine, "LOAD");
  type_line(machine, "CLS");
  CHECK_FALSE(shown(machine, "PRINT A"));
  type_line(machine, "LIST");
  CHECK(shown(machine, "PRINT A"));
  type_line(machine, "RUN");
  CHECK(shown(machine, "3.1428571"));

  CHECK_THROWS(machine.insert("program", {0x7B}, "q.bin")); // its place is the ROM's
}
