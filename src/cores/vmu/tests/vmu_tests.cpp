// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Visual Memory with its own ROM and games (local). Our own programs for it are in tests/roms/vmu.

#include "cores/shared/tests/test_machine.h"
#include "emu/services.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kGames = cores::testing::kLocalData / "consoles/svmu";

std::vector<std::uint8_t> vmi(std::string_view resource, std::uint32_t size) {
  std::vector<std::uint8_t> data(108);
  std::ranges::copy(std::string("A Visual Memory game"), data.begin());
  std::ranges::copy(std::string("Vitrine"), data.begin() + 32);
  std::ranges::copy(std::string("1999-12-31"), data.begin() + 64);
  std::ranges::fill(data.begin() + 80, data.begin() + 88, std::uint8_t{' '});
  for (std::size_t index = 0; index < std::min(resource.size(), std::size_t{8}); ++index) {
    data[80 + index] = static_cast<std::uint8_t>(resource[index]);
  }
  std::ranges::copy(std::string("GAME ON MEMORY"), data.begin() + 88);
  data[100] = 3;
  data[101] = 0;
  data[104] = static_cast<std::uint8_t>(size);
  data[105] = static_cast<std::uint8_t>(size >> 8);
  data[106] = static_cast<std::uint8_t>(size >> 16);
  data[107] = static_cast<std::uint8_t>(size >> 24);
  return data;
}

std::vector<std::uint8_t> loose_game() {
  std::vector<std::uint8_t> data(1100, 0x11);
  data[0] = 0x21;
  std::ranges::copy(std::string("GAME            "), data.begin() + 0x200);
  data[0x240] = 2;
  data[0x241] = 0;
  return data;
}

// What the loading script types: the date, and the game's mode.
void start_game(TestMachine& machine) {
  constexpr int kHeld = 12;
  machine.run(220);
  for (int part = 0; part < 5; ++part) {
    machine.press({"P1 A"}, kHeld, 40);
  }
  machine.press({"P1 Left"}, kHeld, 40);
  machine.press({"P1 A"}, kHeld, 60);
  machine.press({"P1 Mode"}, kHeld, 60);
  machine.press({"P1 A"}, kHeld, 0);
}

} // namespace

TEST_CASE("Visual Memory: a VMI joins its VMS without regard to case", "[vmu][vmi]") {
  TestMachine machine("vmu", "");
  auto* bay = machine.session().core().service<emu::MediaBay>();
  const std::vector<std::uint8_t> game = loose_game();
  const std::vector<std::uint8_t> header = vmi("GAME", static_cast<std::uint32_t>(game.size()));
  const std::vector<emu::NamedFile> files{{"SAVE.VMI", header}, {"other/GaMe.vms", game}};
  const auto merged = bay->merge_files(0, files);
  REQUIRE(merged);
  CHECK(*merged == game);
}

TEST_CASE("Visual Memory: a VMI names its missing VMS", "[vmu][vmi]") {
  TestMachine machine("vmu", "");
  auto* bay = machine.session().core().service<emu::MediaBay>();
  const std::vector<std::uint8_t> header = vmi("GAME", 1100);
  const std::vector<emu::NamedFile> files{{"SAVE.VMI", header}};
  CHECK_THROWS_WITH(bay->merge_files(0, files), "Visual Memory file GAME.vms is missing");
}

TEST_CASE("Visual Memory: a VMI cut short is refused", "[vmu][vmi]") {
  TestMachine machine("vmu", "");
  auto* bay = machine.session().core().service<emu::MediaBay>();
  const std::vector<std::uint8_t> header(107);
  const std::vector<emu::NamedFile> files{{"SAVE.VMI", header}};
  CHECK_THROWS_AS(bay->merge_files(0, files), std::runtime_error);
}

TEST_CASE("Visual Memory: a VMI size disagrees with its VMS", "[vmu][vmi]") {
  TestMachine machine("vmu", "");
  auto* bay = machine.session().core().service<emu::MediaBay>();
  const std::vector<std::uint8_t> game = loose_game();
  const std::vector<std::uint8_t> header = vmi("GAME", static_cast<std::uint32_t>(game.size() + 1));
  const std::vector<emu::NamedFile> files{{"SAVE.VMI", header}, {"GAME.VMS", game}};
  CHECK_THROWS_AS(bay->merge_files(0, files), std::runtime_error);
}

TEST_CASE("Visual Memory: the same after going back to a state", "[vmu][determinism]") {
  TestMachine machine("vmu", "");
  cores::testing::check_replay(machine, 400, [](int frame) {
    return frame % 60 < 20 ? std::vector<std::string>{"P1 A"} : std::vector<std::string>{};
  });
}

TEST_CASE("Visual Memory: both ROMs ask for the date", "[vmu]") {
  for (const std::string rom : {"west", "japan"}) {
    DYNAMIC_SECTION(rom) {
      TestMachine machine("vmu", "", {{"rom", rom}});
      machine.run(4);
      const auto before = machine.picture();
      machine.run(200);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Visual Memory: games start", "[vmu]") {
  std::error_code none;
  int games = 0;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(kGames, none)) {
    if (entry.path().extension() != ".vms") {
      continue;
    }
    ++games;
    DYNAMIC_SECTION(entry.path().parent_path().filename().string()) {
      TestMachine machine("vmu", "");
      machine.insert_file("flash", entry.path());
      start_game(machine);
      // The game's sign, by itself, comes on when one runs; some are over in a moment.
      constexpr std::uint16_t kGame = 0x102, kFile = 0x101, kClock = 0x103;
      CHECK(machine.run_until(
          [&machine] {
            return (machine.peek(kGame, "Display RAM") & 0x10) != 0 &&
                   (machine.peek(kFile, "Display RAM") & 0x40) == 0 && (machine.peek(kClock, "Display RAM") & 4) == 0;
          },
          300));
    }
  }
  if (games == 0) {
    SKIP("Local software is missing: " << kGames.string());
  }
}
