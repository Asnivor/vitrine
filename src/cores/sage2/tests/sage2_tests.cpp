// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Sage II with its own ROM and its makers' disks: the start-up test, the ROM's debugger, CP/M-68K with a file
// renamed on the disk, the p-System's filer, and a run that replays from a state.

#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::check_controls;
using cores::testing::check_replay;
using cores::testing::kLocalData;
using cores::testing::TestMachine;

const std::filesystem::path kDisks = kLocalData / "m68kbox/sage2-disks";

std::string screen(TestMachine& machine) {
  constexpr std::uint16_t kCharacters = 80 * 24;
  std::string text;
  for (std::uint16_t place = 0; place < kCharacters; ++place) {
    const auto character = static_cast<char>(machine.peek(place, "Terminal") & 0x7F);
    text += character >= ' ' ? character : ' ';
  }
  return text;
}

bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

// Types and waits until the screen shows the words.
bool answers(TestMachine& machine, std::string_view script, std::string_view words, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "sage2");
  typist.type(script);
  for (int frame = 0; frame < static_cast<int>(script.size()) * 12 + 20; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
  return machine.run_until([&] { return shows(machine, words); }, frames);
}

} // namespace

TEST_CASE("Sage II: the ROM tests the machine, counts its memory and asks for a disk (local)", "[sage2][local]") {
  TestMachine machine("sage2", "sage2");
  check_controls(machine);
  REQUIRE(machine.run_until([&] { return shows(machine, "Booting from Floppy"); }, 1200));
  INFO(screen(machine));
  CHECK(shows(machine, "SAGE II"));
  CHECK(shows(machine, "Startup Test [1.2]"));
  CHECK(shows(machine, "RAM Size = 512K"));
  // with no disk in the drive it gives up and its debugger asks for a command
  CHECK(machine.run_until([&] { return shows(machine, "Drive Error 0A on drive 0"); }, 1200));
}

TEST_CASE("Sage II: 128K, and the ROM's debugger answers (local)", "[sage2][local]") {
  TestMachine machine("sage2", "sage2", {{"ram", std::string("128")}, {"boot", std::string("debugger")}});
  REQUIRE(machine.run_until([&] { return shows(machine, "RAM Size = 128K"); }, 1200));
  machine.run(60);
  INFO(screen(machine));
  // DM shows memory: the ROM's own first words, at its own address
  CHECK(answers(machine, "DM FE0000 FE000F\n", "00FE0000: 0000 0400 0000 003C", 300));
}

TEST_CASE("Sage II: CP/M-68K starts, lists its disk and renames a file on it (local)", "[sage2][local]") {
  TestMachine machine("sage2", "sage2");
  machine.insert_file("disk1", kDisks / "cpm68k/master-c.imd");
  REQUIRE(machine.run_until([&] { return shows(machine, "A>"); }, 3000));
  machine.run(30);
  CHECK(shows(machine, "CP/M - 68k  1.1"));
  REQUIRE(answers(machine, "DIR\n", "SAGEBIOS", 900));
  machine.run(120);
  REQUIRE(answers(machine, "REN VITRINE.SUB=GENCPM.SUB\n", "A>", 900));
  machine.run(120);
  CHECK(answers(machine, "DIR *.SUB\n", "VITRINE  SUB", 900));
  INFO(screen(machine));
  auto* bay = machine.session().core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  CHECK(bay->written(0, 0).has_value());
}

TEST_CASE("Sage II: the p-System starts and its filer lists the disk (local)", "[sage2][local]") {
  TestMachine machine("sage2", "sage2");
  machine.insert_file("disk1", kDisks / "psysiv13/system.imd");
  REQUIRE(machine.run_until([&] { return shows(machine, "Command:"); }, 3000));
  machine.run(30);
  CHECK(shows(machine, "U.C.S.D.  p-System  IV.13"));
  REQUIRE(answers(machine, "F", "Filer: G(et, S(ave", 900));
  REQUIRE(answers(machine, "L", "Dir listing of what vol ?", 600));
  CHECK(answers(machine, "*\n", "SYSTEM.PASCAL    132  7-Nov-83", 900));
  INFO(screen(machine));
}

TEST_CASE("Sage II: a run is deterministic and a state halfway replays it (local)", "[sage2][local]") {
  TestMachine machine("sage2", "sage2");
  machine.insert_file("disk1", kDisks / "cpm68k/master-c.imd");
  // the disk is being read at the half, and a key goes down after it
  check_replay(machine, 600, [](int frame) {
    return frame >= 400 && frame < 404 ? std::vector<std::string>{"Key D"} : std::vector<std::string>{};
  });
}
