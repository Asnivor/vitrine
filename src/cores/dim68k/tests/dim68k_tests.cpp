// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Micro Craft Dimension 68000 with its own ROM and Micro Craft's CP/M-68K disks: the ROM's welcome, the system from
// its disk, and a run that replays from a state.

#include "cores/shared/tests/test_machine.h"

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

TEST_CASE("Dimension 68000: CP/M-68K starts from its disk (local)", "[dim68k][local]") {
  TestMachine machine("dim68k", "dim68k");
  machine.insert_file("disk1", kDisks / "cpm124/system.imd");
  REQUIRE(machine.run_until([&] { return shows(machine, "A>"); }, 3000));
  INFO(screen(machine));
  CHECK(shows(machine, "CP/M"));
}

TEST_CASE("Dimension 68000: a run is deterministic and a state halfway replays it (local)", "[dim68k][local]") {
  TestMachine machine("dim68k", "dim68k");
  machine.insert_file("disk1", kDisks / "cpm124/system.imd");
  check_replay(machine, 600, [](int frame) {
    return frame >= 400 && frame < 404 ? std::vector<std::string>{"Key D"} : std::vector<std::string>{};
  });
}
