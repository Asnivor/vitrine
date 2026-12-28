// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Select-A-Game with its six cartridges, which are local. Our test ROMs (tests/roms/selectagame) cover the wiring
// without.

#include "cores/shared/tests/test_machine.h"
#include "host/media/media_files.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/entex_sag/titles/entex_sag";

// As the user has them: a zip with the files of one cartridge.
void insert_zip(TestMachine& machine, const std::string& name) {
  const auto path = kCartridges / (name + ".zip");
  if (!std::filesystem::exists(path)) {
    SKIP("no local cartridges");
  }
  auto* bay = machine.session().core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto files = host::read_media_files(path, *bay, 0);
  REQUIRE(files.size() == 1);
  machine.insert("cartridge", files.front().data, files.front().name);
}

std::size_t lit(TestMachine& machine) {
  constexpr std::uint32_t kBright = 0xC0;
  const auto picture = machine.picture();
  return static_cast<std::size_t>(std::ranges::count_if(picture, [](std::uint32_t pixel) {
    return (pixel >> 8 & 0xFF) > kBright && (pixel & 0xFF) > kBright && (pixel >> 16 & 0xFF) < kBright; // blue-green
  }));
}

} // namespace

TEST_CASE("Select-A-Game: dark without a cartridge", "[selectagame]") {
  TestMachine machine("selectagame", "");
  machine.run(20);
  CHECK(lit(machine) == 0);
}

TEST_CASE("Select-A-Game: a TMS1670's program alone isn't enough", "[selectagame]") {
  TestMachine machine("selectagame", "");
  auto* bay = machine.session().core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  CHECK_THROWS(bay->add(0, std::vector<std::uint8_t>(0x1000), "program.bin"));
  CHECK_THROWS(bay->add(0, std::vector<std::uint8_t>(0x1234), "other.bin"));
  CHECK_NOTHROW(bay->add(0, std::vector<std::uint8_t>(0x1020), "both.bin"));
}

TEST_CASE("Select-A-Game: every cartridge shows something and answers its buttons", "[selectagame]") {
  for (const char* name : {"baseb4", "baskb3", "footb4", "pacman2", "pinball", "sinv2"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("selectagame", "");
      insert_zip(machine, name);
      REQUIRE(machine.run_until([&] { return lit(machine) > 100; }, 300));
      const auto before = machine.picture();
      int changed = 0;
      for (int turn = 0; turn < 21 && changed <= 10; ++turn) {
        machine.press({"P1 Button " + std::to_string(turn % 7 + 1)}, 8, 12);
        changed = std::max(changed, machine.rows_changed(before));
      }
      CHECK(changed > 10);
    }
  }
}

TEST_CASE("Select-A-Game: the same after going back to a state", "[selectagame][determinism]") {
  for (const char* name : {"pacman2", "footb4"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("selectagame", "");
      insert_zip(machine, name);
      cores::testing::check_replay(machine, 400, [](int frame) {
        return frame % 20 < 8 ? std::vector<std::string>{"P1 Button " + std::to_string(frame / 20 % 7 + 1)}
                              : std::vector<std::string>{};
      });
    }
  }
}
