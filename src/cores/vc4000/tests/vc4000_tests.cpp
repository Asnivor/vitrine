// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"
#include "cores/vc4000/effects.h"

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

const std::filesystem::path kGames = cores::testing::kLocalData / "vc4000/unpacked";
const std::filesystem::path kHobby = cores::testing::kLocalData / "consoles/vc4000/hobby";

// Keys of the Hobby Module by its card: the figures, and + for what ends a line.
void type(TestMachine& machine, std::string_view keys) {
  constexpr std::string_view kCard = "0123456789ABCDEF+";
  constexpr const char* kControls[] = {"P1 Clear", "P2 Enter", "P2 0", "P2 Clear", "P1 9", "P2 7",
                                       "P2 8",     "P2 9",     "P1 6", "P2 4",     "P2 5", "P2 6",
                                       "P1 3",     "P2 1",     "P2 2", "P2 3",     "P1 0"};
  for (const char key : keys) {
    machine.press({kControls[kCard.find(key)]}, 6, 10);
  }
}

} // namespace

TEST_CASE("VC 4000: the effects register's four volumes, and an explosion that dies away", "[vc4000]") {
  cores::vc4000::Effects effects;
  effects.write(0x04);
  const int loud = effects.line(true, false);
  CHECK(loud > 0);
  CHECK(effects.line(false, false) == 0);
  effects.write(0x84);
  CHECK(effects.line(true, false) == loud * 40 / 100);
  effects.write(0x00);
  CHECK(effects.line(true, false) == 0);
  effects.write(0x10);
  for (int line = 0; line < 100; ++line) {
    static_cast<void>(effects.line(false, true));
  }
  effects.write(0x00);
  const auto loudest = [&](int lines) {
    int most = 0;
    for (int line = 0; line < lines; ++line) {
      most = std::max(most, effects.line(false, true));
    }
    return most;
  };
  const int first = loudest(1'000);
  static_cast<void>(loudest(10'000));
  CHECK(loudest(1'000) < first / 3);
  static_cast<void>(loudest(150'000));
  CHECK(loudest(1'000) == 0);
}

TEST_CASE("VC 4000: the keypads, the sticks and what isn't there", "[vc4000]") {
  TestMachine machine("vc4000", "vc4000");
  machine.run(2);
  CHECK(machine.peek(0x1E88) == 0x0F);
  machine.press({"P1 4"}, 2, 0);
  CHECK(machine.peek(0x1E88) == 0x4F);
  CHECK(machine.peek(0x1688) == 0x4F);
  machine.press({"Start", "Select"}, 2, 0);
  CHECK(machine.peek(0x1E8B) == 0xCF);
  CHECK(machine.peek(0x1E83) == 0x0F);
  CHECK(machine.peek(0x0000) == 0xFF);
}

TEST_CASE("VC 4000: games show something and take their keys (local)", "[vc4000]") {
  for (const char* game : {"airseaba.bin", "boxing.bin", "chess2.bin", "invaders.bin", "soccer.bin", "mnstrman.bin",
                           "database-munchcrn.bin", "h21-comefrut.bin", "rwtrntcs-sportwld.bin"}) {
    DYNAMIC_SECTION(game) {
      TestMachine machine("vc4000", "vc4000");
      machine.insert_file("cartridge", kGames / game);
      machine.run(60);
      machine.press({"Start"}, 10, 60);
      CHECK(machine.lit_pixels() > 200);
    }
  }
}

TEST_CASE("VC 4000: a program typed into the Hobby Module goes to tape and back (local)", "[vc4000][tape]") {
  const std::vector<std::uint8_t> program = {0x04, 0x06, 0x05, 0x02, 0x81, 0xC2, 0x40}; // the handbook's first
  TestMachine writer("vc4000", "apvs", {{"hobby", true}});
  writer.run(100);
  writer.press({"P1 8"}, 6, 10); // MEM
  type(writer, "0900+0406050281C240+");
  REQUIRE(writer.memory(0x0900, program.size()) == program);

  const auto blank = writer.session().core().service<emu::TapeDeckStatus>()->blank_tape();
  REQUIRE(blank.has_value());
  writer.insert("tape", blank->image, "blank.csw");
  writer.press({"P1 2"}, 6, 10); // WCAS: the first address, the last, where it starts, and the file's number
  type(writer, "0900+0907+0900+1");
  writer.press({"Record Tape"}, 6, 30);
  type(writer, "+");
  writer.run(400);
  writer.press({"Stop Tape"}, 6, 10);
  const auto tape = writer.session().core().service<emu::MediaBay>()->written(writer.slot("tape"), 0);
  REQUIRE(tape.has_value());

  TestMachine reader("vc4000", "apvs", {{"hobby", true}});
  reader.insert("tape", tape->image, "test." + tape->extension);
  reader.run(100);
  reader.press({"P1 1"}, 6, 10); // RCAS
  type(reader, "1+");
  reader.press({"Play Tape"}, 6, 600);
  CHECK(reader.memory(0x0900, program.size()) == program);
}

TEST_CASE("VC 4000: programs for the Hobby Module start with PC and + (local)", "[vc4000]") {
  for (const char* program : {"DigitalClock", "Enterprise1-02-1a", "FindTheAngle"}) {
    DYNAMIC_SECTION(program) {
      TestMachine machine("vc4000", "apvs", {{"hobby", true}});
      machine.insert_file("program", kHobby / "FrankWhitlock" / (std::string(program) + ".tvc"));
      machine.run(100);
      machine.press({"P1 7"}, 6, 30);
      const auto monitor = machine.picture();
      machine.press({"P1 0"}, 6, 300);
      CHECK(machine.rows_changed(monitor) > 40);
    }
  }
}

TEST_CASE("VC 4000: a game replays after going back to a state (local)", "[vc4000][determinism]") {
  TestMachine machine("vc4000", "vc4000");
  machine.insert_file("cartridge", kGames / "invaders.bin");
  machine.run(60);
  machine.press({"Start"}, 10, 30);
  cores::testing::check_replay(machine, 300, [](int frame) -> std::vector<std::string> {
    return frame % 40 < 20 ? std::vector<std::string>{"P1 Left"} : std::vector<std::string>{"P1 Right", "P1 2"};
  });
}
