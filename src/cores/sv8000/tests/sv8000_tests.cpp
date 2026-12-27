// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

const std::filesystem::path kCartridges = cores::testing::kLocalData / "sv8000/unpacked";

} // namespace

TEST_CASE("Super Vision 8000: the cartridges run (local)", "[sv8000]") {
  for (const char* game : {"beamgala", "gunprof", "misvader", "othello", "pacpac", "spfire", "submar"}) {
    DYNAMIC_SECTION(game) {
      TestMachine machine("sv8000", "");
      machine.insert_file("cartridge", kCartridges / (std::string(game) + ".bin"));
      machine.run(180);
      const auto before = machine.picture();
      CHECK(machine.lit_pixels() > 100);
      machine.press({"P1 1"}, 6, 60);
      machine.press({"P2 1"}, 6, 60);
      machine.run(180);
      CHECK(machine.rows_changed(before) > 0);
    }
  }
}
