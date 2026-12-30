// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PocketStation with its own ROMs and the programs of games (local). Our own program for it is in
// tests/roms/pockstat.

#include "cores/shared/tests/test_machine.h"
#include "devices/storage/memory_card/psx/psx_card.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kPrograms = cores::testing::kLocalData / "consoles/pockstat/tosec";
constexpr int kHeld = 12;

void set_date(TestMachine& machine) {
  machine.run(420);
  machine.press({"P1 Fire"}, kHeld, 268);
  machine.press({"P1 Up"}, kHeld, 48);
  for (int field = 0; field < 7; ++field) {
    machine.press({"P1 Right"}, kHeld, 28);
  }
  machine.run(10);
  machine.press({"P1 Fire"}, kHeld, 58);
  machine.press({"P1 Fire"}, kHeld, 68);
}

} // namespace

TEST_CASE("PocketStation: the same after going back to a state", "[pockstat][determinism]") {
  TestMachine machine("pockstat", "");
  cores::testing::check_replay(machine, 900, [](int frame) {
    return frame % 60 < 20 ? std::vector<std::string>{"P1 Fire"} : std::vector<std::string>{};
  });
}

TEST_CASE("PocketStation: both ROMs greet, and show the time", "[pockstat]") {
  for (const std::string rom : {"061", "110"}) {
    DYNAMIC_SECTION(rom) {
      TestMachine machine("pockstat", "", {{"rom", rom}});
      machine.run(120);
      constexpr int kHello = 60, kTime = 150;
      CHECK(machine.lit_pixels() > kHello);
      set_date(machine);
      CHECK(machine.lit_pixels() > kTime);
    }
  }
}

// The ROM steps each part of the date and the time to what was chosen, the seconds to nothing.
TEST_CASE("PocketStation: the clock can be set in any second, and to an odd year", "[pockstat]") {
  constexpr std::uint32_t kLooksAtClock = 0x040005B2, kClockIsSet = 0x04000660;
  for (const int wait : {0, 20, 40, 60, 80, 100}) {
    DYNAMIC_SECTION(wait) {
      TestMachine machine("pockstat", "");
      machine.run(wait);
      set_date(machine);
      const auto registers = machine.session().core().service<emu::Debuggable>()->registers();
      const auto at = std::ranges::find(registers, "PC", &emu::RegisterValue::name);
      REQUIRE(at != registers.end());
      CHECK_FALSE((at->value >= kLooksAtClock && at->value < kClockIsSet));
    }
  }
}

TEST_CASE("PocketStation: programs of games start", "[pockstat]") {
  std::error_code none;
  int programs = 0;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(kPrograms, none)) {
    const std::string name = entry.path().stem().string();
    // Not a save without a program, nor what only a developer's loader could start.
    if (!entry.is_regular_file() || name.starts_with("Rockman 3 - Part 1") ||
        devices::psx_card_file(cores::testing::read_file(entry.path()), entry.file_size()) ==
            devices::PsxCardFile::None) {
      continue;
    }
    ++programs;
    DYNAMIC_SECTION(name) {
      TestMachine machine("pockstat", "");
      machine.insert_file("flash", entry.path());
      set_date(machine);
      machine.press({"P1 Right"}, kHeld, 88); // the file's picture
      machine.press({"P1 Fire"}, kHeld, 0);
      // The ROM notes which file runs.
      constexpr std::uint16_t kRunning = 0xD0;
      CHECK(machine.run_until([&machine] { return machine.peek(kRunning, "RAM") != 0; }, 60));
      machine.run(300);
      CHECK(machine.peek(kRunning, "RAM") != 0);
    }
  }
  if (programs == 0) {
    SKIP("Local software is missing: " << kPrograms.string());
  }
}
