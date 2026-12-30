// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// A program file starts by itself on each of the single-board computers, with the keys Vitrine presses for it.

#include "cores/boards/tests/board_tests.h"
#include "cores/registry.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

constexpr std::uint8_t kMark = 0x5A;

struct Board {
  const char* core;
  std::uint16_t mark;                // where its program writes the mark
  std::vector<std::uint8_t> program; // and stays in a loop
};

// 6502: LDA #5A, STA, CLV, BVC to itself; Z80: LD A,5A, LD (nn),A, JR to itself.
std::vector<std::uint8_t> on_6502() { return {0xA9, kMark, 0x8D, 0x40, 0x02, 0xB8, 0x50, 0xFE}; }
std::vector<std::uint8_t> on_z80(std::uint8_t page) { return {0x3E, kMark, 0x32, 0x40, page, 0x18, 0xFE}; }

} // namespace

TEST_CASE("The boards start a program by themselves", "[boards][starts]") {
  const std::vector<Board> boards{
      {"kim1", 0x0240, on_6502()},
      {"sym1", 0x0240, on_6502()},
      {"aim65", 0x0240, on_6502()},
      {"tec1", 0x0840, on_z80(0x08)},
      {"lc80", 0x2040, on_z80(0x20)},
      {"mpf1", 0x1840, on_z80(0x18)},
      {"mpf1p", 0xF040, on_z80(0xF0)},
      {"pmi80", 0x1C40, {0x3E, kMark, 0x32, 0x40, 0x1C, 0xC3, 0x05, 0x1C}},  // 8080: MVI A, STA, JMP to itself
      {"et3400", 0x0040, {0x86, kMark, 0xB7, 0x00, 0x40, 0x20, 0xFE}},       // 6800: LDAA, STAA, BRA to itself
      {"mk14", 0x0F33, {0xC4, kMark, 0xC8, 0x10, 0x90, 0xFE}},               // SC/MP: LDI, ST 10(P0), JMP to itself
      {"instructor50", 0x0014, {0x04, kMark, 0xC8, 0x10, 0x1B, 0x7E}},       // 2650: LODI, STRR, BCTR to itself
  };
  for (const Board& board : boards) {
    const auto* factory = cores::find_core(board.core);
    REQUIRE(factory != nullptr);
    std::vector<std::string> models{""};
    if (const auto* field = factory->sync_schema().find("model"); field != nullptr) {
      models.clear();
      for (const auto& option : field->options) {
        models.push_back(option.value);
      }
    }
    for (const std::string& model : models) {
      DYNAMIC_SECTION(board.core << " " << model) {
      TestMachine machine(board.core, model);
      machine.insert("program", board.program, "program.bin");
      const std::string script =
          host::loading_script(*factory, machine.session().sync_settings(), "program.bin", board.program);
      REQUIRE_FALSE(script.empty());
      host::Typist typist(machine.session().core(), board.core);
      typist.type(script);
      while (typist.busy()) {
        auto input = machine.session().make_input();
        for (const auto button : typist.next_frame()) {
          input.set_pressed(button, true);
        }
        machine.session().run_frame(input);
      }
      machine.run(30);
      CHECK(machine.peek(board.mark) == kMark);
    }
    }
  }
}

// 0400: MVI A,5A; STA 1C40; JMP to itself
TEST_CASE("PMI-80: a kilobyte is a ROM for its socket", "[pmi80]") {
  TestMachine machine("pmi80", "pmi80");
  std::vector<std::uint8_t> rom{0x3E, kMark, 0x32, 0x40, 0x1C, 0xC3, 0x05, 0x04};
  rom.resize(0x400, 0xFF);
  machine.insert("program", rom, "game.bin");
  machine.run(30);
  CHECK(machine.memory(0x0400, rom.size()) == rom);
  cores::testing::press_keys(machine, "EX EX =");
  machine.run(5);
  CHECK(machine.peek(0x1C40) == kMark);
}

TEST_CASE("PMI-80: Tetris 1D plays from its ROM (local)", "[pmi80][local]") {
  TestMachine machine("pmi80", "pmi80");
  machine.insert_file("program", cores::testing::kLocalData / "pmi80/programs/tetris1d.bin");
  machine.run(60);
  cores::testing::press_keys(machine, "EX EX =");
  machine.run(400);
  CHECK(cores::testing::digits_shown(machine).find("?E?") != std::string::npos); // "tEtr IS 1d" goes by
}
