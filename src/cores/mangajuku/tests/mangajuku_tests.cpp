// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Denshi Mangajuku with its own ROM and cartridges (local). Our own programs for it are in tests/roms/mangajuku.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/bdesignm";

} // namespace

TEST_CASE("Mangajuku: the same after going back to a state", "[mangajuku][determinism]") {
  TestMachine machine("mangajuku", "");
  cores::testing::check_replay(machine, 400, [](int frame) {
    return frame % 60 < 20 ? std::vector<std::string>{"P1 Pen"}
                           : (frame % 60 < 40 ? std::vector<std::string>{"Key 2"} : std::vector<std::string>{});
  });
}

TEST_CASE("Mangajuku: it comes on ready to draw", "[mangajuku]") {
  TestMachine machine("mangajuku", "");
  machine.run(2);
  const auto before = machine.picture();
  machine.run(200);
  CHECK(machine.rows_changed(before) > 8);
}

TEST_CASE("Mangajuku: with low batteries the console says so", "[mangajuku]") {
  TestMachine full("mangajuku", "");
  TestMachine low("mangajuku", "", {{"battery", std::string("low")}});
  full.run(300);
  low.run(300);
  CHECK(low.rows_changed(full.picture()) > 4);
}

TEST_CASE("Mangajuku: games and design cartridges start", "[mangajuku]") {
  struct Cartridge {
    const char* slot;
    const char* file;
  };
  for (const Cartridge& cartridge : {Cartridge{"cartridge", "dbzg/g01_dragonballz.bin"},
                                     {"cartridge", "ddiver/g02_dungeondiver.bin"},
                                     {"cartridge", "sailormng/g03_sailormoon.bin"},
                                     {"cartridge", "rockmang/g04_rockman.bin"},
                                     {"cartridge", "shonen/weekly_shonen_jump_special.bin"},
                                     {"design", "dbzm/m01_dragonballz.bin"},
                                     {"design", "slamdunkm/m02_slamdunk.bin"},
                                     {"design", "sf2m/m03_streetfighterii.bin"},
                                     {"design", "rockmanm/m04_rockman.bin"}}) {
    DYNAMIC_SECTION(cartridge.file) {
      TestMachine machine("mangajuku", "");
      machine.insert_file(cartridge.slot, kCartridges / cartridge.file);
      machine.run(2);
      const auto before = machine.picture();
      machine.run(300);
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}
