// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The R-Zone's cartridges with their own programs, which are local. Our test ROMs (tests/roms/rzone) cover the wiring
// without.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine::cores::testing;

const std::vector<std::string> kGames = {"rzbatfor", "rztoshden", "rzindy500"};

std::vector<bool> figures(TestMachine& machine) {
  constexpr int kSegments = 0x240;
  std::vector<bool> on;
  for (int segment = 0; segment < kSegments; ++segment) {
    on.push_back(machine.peek(static_cast<std::uint16_t>(segment), "Display") != 0);
  }
  return on;
}

} // namespace

TEST_CASE("R-Zone: the cartridges start, change and are heard", "[rzone]") {
  for (const std::string& game : kGames) {
    DYNAMIC_SECTION(game) {
      TestMachine machine("rzone", game);
      machine.run(120);
      machine.press({"Power On"}, 15, 60);
      machine.press({"Start"}, 15, 100);
      machine.press({"Start"}, 15, 0); // a fight begins only after its fighter has been chosen
      bool heard = false;
      std::vector<std::vector<bool>> seen;
      for (int second = 0; second < 10; ++second) {
        machine.press({"P1 Button 1"}, 20, 0);
        for (int frame = 0; frame < 60; ++frame) {
          machine.run(1);
          const auto audio = machine.session().core().audio().samples;
          heard = heard || std::ranges::any_of(audio, [](int value) { return value > 300 || value < -300; });
        }
        if (auto now = figures(machine); std::ranges::find(seen, now) == seen.end()) {
          seen.push_back(std::move(now));
        }
      }
      CHECK(seen.size() > 2);
      CHECK(heard);
    }
  }
}

TEST_CASE("R-Zone: the same after going back to a state", "[rzone][determinism]") {
  for (const std::string& game : kGames) {
    TestMachine machine("rzone", game);
    check_replay(machine, 400, [](int frame) {
      return frame < 60    ? std::vector<std::string>{"Power On"}
             : frame < 120 ? std::vector<std::string>{"Start"}
                           : std::vector<std::string>{frame % 40 < 20 ? "P1 Left" : "P1 Button 1"};
    });
  }
}
