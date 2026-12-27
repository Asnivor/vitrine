// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Mattel's games with their own programs, which are local. Our test ROM (tests/roms/b6000) covers the wiring without.

#include "cores/shared/tests/test_machine.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine::cores::testing;

constexpr int kGrids = 9;

int count_lights(TestMachine& machine) {
  int count = 0;
  for (int at = 0; at < kGrids * 2; ++at) {
    count += std::popcount(machine.peek(static_cast<std::uint16_t>(at), "Display"));
  }
  return count;
}

bool audible(TestMachine& machine) {
  const auto audio = machine.session().core().audio().samples;
  return std::ranges::any_of(audio, [](int value) { return value > 300 || value < -300; });
}

} // namespace

TEST_CASE("Mattel's Football: the status is shown and the runner moves", "[b6000]") {
  TestMachine machine("b6000", "mfootb");
  machine.run(60);
  machine.press({"P1 Status"}, 20, 0);
  CHECK(count_lights(machine) > 10); // digits
  machine.run(30);
  const auto field = machine.picture();
  bool heard = false;
  for (int step = 0; step < 6; ++step) {
    machine.press({"P1 Right"}, 4, 0);
    heard = heard || audible(machine);
    machine.run(4);
    heard = heard || audible(machine);
  }
  CHECK(heard);
  CHECK(machine.rows_changed(field) > 5);
}

TEST_CASE("Mattel's other games light up and are heard", "[b6000]") {
  struct Play {
    const char* model;
    std::string button;
  };
  const std::vector<Play> plays = {
      {"autorace", "Gear Switch"}, {"misatk", "P1 Fire"}, {"mbaseb", "P2 Pitch"}, {"gravity", "P1 Left"}};
  for (const Play& play : plays) {
    DYNAMIC_SECTION(play.model) {
      TestMachine machine("b6000", play.model);
      machine.run(60);
      int most = 0;
      bool heard = false;
      for (int turn = 0; turn < 10; ++turn) {
        machine.press({play.button}, 6, 0);
        for (int frame = 0; frame < 30; ++frame) {
          machine.run(1);
          most = std::max(most, count_lights(machine));
          heard = heard || audible(machine);
        }
      }
      CHECK(most > 0);
      CHECK(heard);
    }
  }
}

TEST_CASE("Mattel's Football is the same after going back to a state", "[b6000][determinism]") {
  TestMachine machine("b6000", "mfootb");
  check_replay(machine, 400, [](int frame) {
    return frame % 20 < 5 ? std::vector<std::string>{frame % 40 < 20 ? "P1 Right" : "P1 Up"}
                          : std::vector<std::string>{};
  });
}
