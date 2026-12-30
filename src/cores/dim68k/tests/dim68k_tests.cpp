// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Micro Craft Dimension 68000 with its own ROM and Micro Craft's CP/M-68K disks: the ROM's welcome, the system from
// its disk, and a run that replays from a state.

#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::check_controls;
using cores::testing::check_replay;
using cores::testing::kLocalData;
using cores::testing::TestMachine;

const std::filesystem::path kDisks = kLocalData / "m68kbox/dim68k-disks";

// The text of the picture as the ROM sets it up: 25 rows of 80 characters in the main memory from &200.
std::string screen(TestMachine& machine) {
  constexpr std::uint16_t kStart = 0x200;
  constexpr std::uint16_t kCharacters = 80 * 25;
  std::string text;
  for (std::uint16_t place = 0; place < kCharacters; ++place) {
    const auto character = static_cast<char>(machine.peek(static_cast<std::uint16_t>(kStart + place), "RAM") & 0x7F);
    text += character >= ' ' ? character : ' ';
  }
  return text;
}

bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

// Types and waits until the screen shows the words.
bool answers(TestMachine& machine, std::string_view script, std::string_view words, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "dim68k");
  typist.type(script);
  for (int frame = 0; frame < static_cast<int>(script.size()) * 12 + 20; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
  return machine.run_until([&] { return shows(machine, words); }, frames);
}

} // namespace

TEST_CASE("Dimension 68000: the ROM welcomes (local)", "[dim68k][local]") {
  TestMachine machine("dim68k", "dim68k");
  check_controls(machine);
  REQUIRE(machine.run_until([&] { return shows(machine, "Dimension Computing"); }, 600));
  INFO(screen(machine));
  CHECK(shows(machine, "Welcome to the Realm"));
  CHECK(shows(machine, "Micro Craft Corporation"));
  CHECK(machine.lit_pixels() > 1000);
}

TEST_CASE("Dimension 68000: CP/M-68K starts, lists its disk and renames a file on it (local)", "[dim68k][local]") {
  TestMachine machine("dim68k", "dim68k");
  machine.insert_file("disk1", kDisks / "cpm124/system.imd");
  REQUIRE(machine.run_until([&] { return shows(machine, "A>"); }, 3000));
  CHECK(shows(machine, "CP/M-68K Version 1.24"));
  CHECK(shows(machine, "Micro Craft Corporation 1983,1984"));
  machine.run(600); // its start-up file, CPMCONF.SUB, runs first
  // what is typed is echoed as it is typed, and the directory's lines have the name and its type apart
  const bool listed = answers(machine, "DIR *.SUB\n", "CPMCONF  SUB", 900);
  INFO(screen(machine));
  CHECK(shows(machine, "A>dir *.sub"));
  REQUIRE(listed);
  machine.run(120);
  const bool renamed = answers(machine, "REN VITRINE.SUB=CPMCONF.SUB\n", "A>ren vitrine.sub=cpmconf.sub", 900);
  machine.run(300);
  const bool listed_again = answers(machine, "DIR *.SUB\n", "VITRINE  SUB", 900);
  INFO(screen(machine));
  CHECK(renamed);
  CHECK(listed_again);
  auto* bay = machine.session().core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  CHECK(bay->written(0, 0).has_value());
}

TEST_CASE("Dimension 68000: UniBasic runs the colour demonstration from the disk (local)", "[dim68k][local]") {
  TestMachine machine("dim68k", "dim68k");
  machine.insert_file("disk1", kDisks / "cpm124/system.imd");
  REQUIRE(machine.run_until([&] { return shows(machine, "A>"); }, 3000));
  machine.run(600);
  REQUIRE(answers(machine, "BASIC\n", "UniBasic", 1500));
  machine.run(300);
  // the file's name in capitals, by the Caps Lock key
  REQUIRE(answers(machine, "{Caps Lock}~30RUN COLORDEM.BAS\n", "Which would you like?", 2400));
  INFO(screen(machine));
  CHECK(shows(machine, "Micro Craft Dimension 68000 demonstration programs"));
  // "standard color numbers": sixteen bars of colour in a frame
  answers(machine, "2\n", "", 0);
  machine.run(600);
  std::set<std::uint32_t> colours;
  for (const std::uint32_t pixel : machine.picture()) {
    colours.insert(pixel);
  }
  CHECK(colours.size() >= 12);
}

TEST_CASE("Dimension 68000: ROSE draws in the dots of the bitmap (local)", "[dim68k][local]") {
  TestMachine machine("dim68k", "dim68k");
  machine.insert_file("disk1", kDisks / "cpm124/system.imd");
  REQUIRE(machine.run_until([&] { return shows(machine, "A>"); }, 3000));
  machine.run(600);
  REQUIRE(answers(machine, "BASIC\n", "UniBasic", 1500));
  machine.run(300);
  answers(machine, "{Caps Lock}~30RUN ROSE.BAS\n", "", 0);
  machine.run(2000);
  const auto picture = machine.picture();
  CHECK(std::set<std::uint32_t>(picture.begin(), picture.end()).size() == 2);
  CHECK(machine.lit_pixels() > 8000);
}

TEST_CASE("Dimension 68000: a run is deterministic and a state halfway replays it (local)", "[dim68k][local]") {
  TestMachine machine("dim68k", "dim68k");
  machine.insert_file("disk1", kDisks / "cpm124/system.imd");
  check_replay(machine, 600, [](int frame) {
    return frame >= 400 && frame < 404 ? std::vector<std::string>{"Key D"} : std::vector<std::string>{};
  });
}
