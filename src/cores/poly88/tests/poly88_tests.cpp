// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Poly-88 with its own ROMs and tapes: the monitor's front panel, Tiny BASIC, a tape listed and loaded by the
// monitor, and PolyMorphic's BASIC from its tape.

#include "cores/poly88/character_tape.h"
#include "cores/registry.h"
#include "cores/shared/tests/test_machine.h"
#include "emu/state_archive.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::check_controls;
using cores::testing::kLocalData;
using cores::testing::TestMachine;

const std::filesystem::path kTapes = kLocalData / "s100b/poly88";
const std::filesystem::path kDisks = kLocalData / "poly88/disks";

// The screen's letters; a byte without bit 7 is six blocks, shown as a space.
std::string screen(TestMachine& machine) {
  constexpr std::uint16_t kSize = 1024;
  std::string text;
  for (std::uint16_t at = 0; at < kSize; ++at) {
    const std::uint8_t code = machine.peek(at, "Video RAM");
    text += (code & 0x80) != 0 && (code & 0x7F) >= ' ' && (code & 0x7F) < 0x7F ? static_cast<char>(code & 0x7F) : ' ';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

// The same, however many spaces are between the words.
bool says(TestMachine& machine, std::string_view text) {
  std::string words = screen(machine);
  const auto spaces = std::ranges::unique(words, [](char a, char b) { return a == ' ' && b == ' '; });
  words.erase(spaces.begin(), spaces.end());
  return words.find(text) != std::string::npos;
}

bool answers(TestMachine& machine, std::string_view script, std::string_view words, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "poly88");
  typist.type(script);
  for (int frame = 0; frame < static_cast<int>(script.size()) * 12 + 20; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
  return machine.run_until([&] { return shows(machine, words); }, frames);
}

} // namespace

TEST_CASE("Poly-88: the front panel", "[poly88][local]") {
  TestMachine machine("poly88", "");
  check_controls(machine);
  machine.run(30);
  // Ctrl-Z shows the registers and the memory at the program counter
  REQUIRE(answers(machine, "{Ctrl+Z}", "PC ", 120));
  CHECK(shows(machine, "SP "));
}

TEST_CASE("Poly-88: Tiny BASIC from Ctrl-C", "[poly88][local]") {
  TestMachine machine("poly88", "");
  machine.run(30);
  REQUIRE(answers(machine, "{Ctrl+C}", "TINY BASIC", 200));
  CHECK(answers(machine, "PRINT 6*7\n", " 42", 300));
  INFO(screen(machine));
}

TEST_CASE("Poly-88: a tape is listed without a name and loaded with it", "[poly88][local]") {
  TestMachine machine("poly88", "");
  machine.insert_file("tape", kTapes / "SMD.CAS");
  machine.run(30);
  // each record's name and number, in the 300 baud byte mode
  CHECK(answers(machine, "B\n", "SMD      0002", 1500));
  INFO(screen(machine));
}

TEST_CASE("Poly-88: BASIC from its tape, started as a game shelf would", "[poly88][local]") {
  TestMachine machine("poly88", "");
  const auto tape = cores::testing::read_file(kTapes / "BASIC.CAS");
  machine.insert("tape", tape, "BASIC.CAS");
  const auto* factory = cores::find_core("poly88");
  REQUIRE(factory != nullptr);
  const std::string script =
      host::loading_script(*factory, emu::SettingsValues(factory->sync_schema()), "BASIC.CAS", tape);
  CHECK(script == "~60PBASIC\n");
  REQUIRE(answers(machine, script, "Poly 88 BASIC version A00", 3200));
  CHECK(answers(machine, "PRINT 6*7\n", " 42", 300));
  INFO(screen(machine));
}

TEST_CASE("Poly-88: a tape keeps what is recorded on it, in its file and in a state", "[poly88]") {
  using Bytes = std::vector<std::uint8_t>;
  cores::poly88::CharacterTape tape;
  tape.record(1); // no tape is in
  CHECK_FALSE(tape.loaded());
  const Bytes blank{0xE6, 0xE6};
  const auto index = tape.add(blank, "blank.cas");
  CHECK_FALSE(tape.written(index).has_value());
  tape.record(0x41);
  std::vector<std::byte> state;
  auto save = emu::StateArchive::writer(state);
  tape.sync_state(save, true);
  tape.record(0x42);
  REQUIRE(tape.written(index).has_value());
  CHECK(tape.written(index)->image == Bytes{0xE6, 0xE6, 0x41, 0x42});
  CHECK(tape.at_end());

  auto load = emu::StateArchive::reader(state);
  tape.sync_state(load, true);
  CHECK(tape.written(index)->image == Bytes{0xE6, 0xE6, 0x41});
  CHECK(tape.at_end());
  CHECK(tape.seek(0));
  CHECK(tape.next() == 0xE6);
  CHECK_FALSE(tape.at_end());
}

TEST_CASE("Poly-88: BASIC saves a program to a blank tape and another machine loads it", "[poly88][local]") {
  const auto basic = [](TestMachine& machine, std::vector<std::uint8_t> next_tape) {
    machine.insert("tape", cores::testing::read_file(kTapes / "BASIC.CAS"), "BASIC.CAS");
    machine.run(60);
    REQUIRE(answers(machine, "PBASIC\n", "Poly 88 BASIC version A00", 3200));
    machine.insert("tape", std::move(next_tape), "program.cas");
  };
  TestMachine first("poly88", "");
  basic(first, std::vector<std::uint8_t>(16, 0xE6));
  REQUIRE(answers(first, "10 PRINT 6*7\nSAVE,ANSWER,P\n", "001", 600));
  cores::testing::check_replay(first, 200, [](int) { return std::vector<std::string>{}; });
  const auto& bay = *first.session().core().service<emu::MediaBay>();
  const auto saved = bay.written(0, bay.current(0).value());
  REQUIRE(saved.has_value());
  CHECK(saved->extension == "cas");

  TestMachine second("poly88", "");
  basic(second, saved->image);
  REQUIRE(answers(second, "LOAD,ANSWER,P\n", "ANSWER  000", 900));
  second.run(120);
  CHECK(answers(second, "RUN\n", " 42 ", 300));
  INFO(screen(second));
}

TEST_CASE("Poly-8813: Exec from its disk, BASIC, and a program saved and found again", "[poly88][local]") {
  TestMachine machine("poly88", "Poly-8813");
  check_controls(machine);
  machine.insert_file("disk1", kDisks / "EXEC961.PM");
  REQUIRE(machine.run_until([&] { return shows(machine, "(Exec 96 11/23/82- Top of RAM is FFFF)"); }, 1500));
  machine.run(60);
  REQUIRE(answers(machine, "BASIC\n", "System 88 BASIC C04", 900));
  machine.run(60);
  REQUIRE(answers(machine, "10 PRINT 6*7\nSAVE,ANSWER\n", "SAVE,ANSWER ", 300));
  machine.run(900);
  REQUIRE(answers(machine, "SCR\nLIST\nLOAD,ANSWER\n", "LOAD,ANSWER", 300));
  machine.run(900);
  CHECK(answers(machine, "RUN\n", " 42 ", 600));
  INFO(screen(machine));
  CHECK(machine.session().core().service<emu::MediaBay>()->written(0, 0).has_value());
}

TEST_CASE("Poly-8813: PolyMorphic's own test finds nothing wrong with the machine", "[poly88][local][.slow]") {
  TestMachine machine("poly88", "Poly-8813");
  machine.insert_file("disk1", kDisks / "CONFT80.PM");
  machine.insert_file("disk2", kDisks / "DEMO.PM");
  CHECK(machine.run_until([&] { return says(machine, "CPU Test: good"); }, 6000));
  CHECK(machine.run_until([&] { return says(machine, "Read Results: good good"); }, 9000));
  INFO(screen(machine));
  CHECK(says(machine, "Cumulative errors:0000"));
  CHECK(says(machine, "Motor Test: good good"));
}

TEST_CASE("Poly-8813: the same frames after a state is loaded while the disk is read", "[poly88][local]") {
  TestMachine machine("poly88", "Poly-8813");
  machine.insert_file("disk1", kDisks / "GAMES4D1.PM");
  machine.run(400);
  cores::testing::check_replay(machine, 200, [](int) { return std::vector<std::string>{}; });
}
