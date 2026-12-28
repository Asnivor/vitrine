// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The games with their own programs, which are local. Our test ROM (tests/roms/ucom4) covers the wiring without.

#include "cores/shared/tests/test_machine.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine::cores::testing;

int count_lights(TestMachine& machine, int grids) {
  int count = 0;
  for (int at = 0; at < grids * 2; ++at) {
    count += std::popcount(machine.peek(static_cast<std::uint16_t>(at), "Display"));
  }
  return count;
}

bool audible(TestMachine& machine) {
  const auto audio = machine.session().core().audio().samples;
  return std::ranges::any_of(audio, [](int value) { return value > 300 || value < -300; });
}

} // namespace

TEST_CASE("Games on the uCOM-4 light up and are heard", "[ucom4]") {
  struct Play {
    const char* model;
    int grids;
    std::vector<std::string> buttons; // one after another
  };
  const std::vector<Play> plays = {{"grobot9", 1, {"Select", "Start/Pitch", "Key 1", "Key 5"}},
                                   {"tactix", 4, {"New Game", "Square 1", "New Game", "Square 6", "Computer's Turn"}},
                                   {"ctntune", 1, {"Start", "Play", "Bid 3", "Yellow Button"}},
                                   {"mvbfree", 14, {"P1 Up", "P1 Down", "P2 Up"}},
                                   {"efball", 10, {"Down/Field", "P1 Kick", "P1 Forward", "P1 Up"}}};
  for (const Play& play : plays) {
    DYNAMIC_SECTION(play.model) {
      TestMachine machine("ucom4", play.model);
      int most = 0;
      bool heard = false;
      for (int turn = 0; turn < 12; ++turn) {
        machine.press({play.buttons[static_cast<std::size_t>(turn) % play.buttons.size()]}, 8, 0);
        for (int frame = 0; frame < 40; ++frame) {
          machine.run(1);
          most = std::max(most, count_lights(machine, play.grids));
          heard = heard || audible(machine);
        }
      }
      CHECK(most > 0);
      CHECK(heard);
    }
  }
}

TEST_CASE("Break Free is the same after going back to a state", "[ucom4][determinism]") {
  TestMachine machine("ucom4", "mvbfree");
  check_replay(machine, 400, [](int frame) {
    return frame % 20 < 9 ? std::vector<std::string>{frame % 40 < 20 ? "P1 Up" : "P2 Down"}
                          : std::vector<std::string>{};
  });
}
