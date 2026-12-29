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
  struct Game {
    const char* name;
    const char* starts;
  };
  constexpr Game kGames[] = {{"beamgala", "P1 Star"}, {"gunprof", "P1 1"}, {"misvader", "P1 1"}, {"othello", "P2 Star"},
                             {"pacpac", "P1 1"},      {"spfire", "P1 1"},  {"submar", "P1 1"}};
  for (const auto& [game, starts] : kGames) {
    DYNAMIC_SECTION(game) {
      TestMachine machine("sv8000", "");
      machine.insert_file("cartridge", kCartridges / (std::string(game) + ".bin"));
      machine.run(180);
      const auto before = machine.picture();
      CHECK(machine.lit_pixels() > 100);
      machine.press({starts}, 20, 60); // Beamgalaxian looks four times a second
      CHECK(machine.rows_changed(before) > 0);
    }
  }
}
