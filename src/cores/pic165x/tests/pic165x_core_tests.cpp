// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The games with their own programs, which are local. Our test ROM (tests/roms/pic165x) covers the wiring without.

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

TEST_CASE("Games on the PIC1650 and PIC1655 light up and are heard", "[pic165x]") {
  struct Play {
    const char* model;
    int grids;                        // 0: no lights
    std::vector<std::string> buttons; // one after another
  };
  const std::vector<Play> plays = {{"touchme", 7, {"Start", "Blue Button", "Green Button"}},
                                   {"maniac", 1, {"P1 Button", "P2 Button"}},
                                   {"flash", 2, {"Target 5", "Target 1", "Target 3"}},
                                   {"matchme", 1, {"Start", "Button 1", "Button 5"}},
                                   {"melodym", 1, {"Novice", "Note 1", "Note 8", "Note 20"}},
                                   {"leboom", 1, {"Red Button 1", "Red-Red Button", "Shortest Fuse", "Blue Button 3"}},
                                   {"sfxphasor", 0, {"On / Sounds", "Key 1", "Key 7"}},
                                   {"rockpin", 9, {"Ball", "Left Flipper", "Right Flipper"}},
                                   {"hccbaskb", 7, {"P1 Up", "P1 Right", "Shoot"}},
                                   {"drdunk", 6, {"P1 Up", "P1 Right", "Shoot"}},
                                   {"ttfball", 9, {"Status", "P1 Right", "P1 Up", "Kick"}},
                                   {"ttfballa", 9, {"Status", "Forward", "P1 Up", "Kick"}},
                                   {"us2pfball", 10, {"Status/Score", "P1 Left", "P1 Up", "Kick/Pass"}}};
  for (const Play& play : plays) {
    DYNAMIC_SECTION(play.model) {
      TestMachine machine("pic165x", play.model);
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
      CHECK((most > 0 || play.grids == 0));
      CHECK(heard);
    }
  }
}

TEST_CASE("Rocket Pinball is the same after going back to a state", "[pic165x][determinism]") {
  TestMachine machine("pic165x", "rockpin");
  check_replay(machine, 400, [](int frame) {
    return frame % 20 < 9 ? std::vector<std::string>{frame % 40 < 20 ? "Ball" : "Left Flipper"}
                          : std::vector<std::string>{};
  });
}

TEST_CASE("The Sound FX Phasor's fading sound is the same after going back to a state", "[pic165x][determinism]") {
  TestMachine machine("pic165x", "sfxphasor");
  check_replay(machine, 300, [](int frame) {
    return frame % 60 < 9 ? std::vector<std::string>{frame % 120 < 60 ? "On / Sounds" : "Key 5"}
                          : std::vector<std::string>{};
  });
}
