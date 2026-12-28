// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The games with their own programs, which are local. Our test ROM (tests/roms/cop400) covers the wiring without.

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

TEST_CASE("Games on the COP400 light up and are heard", "[cop400]") {
  struct Play {
    const char* model;
    int grids;                        // 0: no lights, or none before a hit
    std::vector<std::string> buttons; // one after another
    bool sound = true;
    int held = 8; // frames
  };
  const std::vector<Play> plays = {{"h2hbaskbc", 14, {"Start/Display", "P1 Pass Right", "P1 Shoot"}},
                                   {"h2hhockeyc", 14, {"Start/Display", "P1 Pass Right", "P1 Shoot"}},
                                   {"h2hsoccerc", 14, {"Start/Display", "P1 Pass Right", "P1 Shoot"}},
                                   {"mbaskb2", 8, {"Defense Man", "P1 Up", "P1 Right", "Pass", "Shoot"}},
                                   {"msoccer2", 8, {"Score", "P1 Up", "P1 Right", "Pass", "Shoot"}},
                                   {"lafootb", 4, {"Kick", "P1 Up", "P1 Right", "Pass"}},
                                   {"ctstein", 1, {"Start", "Red Button", "Blue Button"}},
                                   {"lchicken", 3, {"Key 5", "Key 1", "Key 3"}},
                                   {"funjacks", 4, {"Start", "Button 1", "Button 2", "Button 3"}},
                                   {"funrlgl", 4, {"Start", "P1 Button", "P2 Button"}},
                                   {"funtag", 4, {"Start", "Button 1", "Button 2", "Button 3"}},
                                   {"minspace", 6, {"Fire", "Left", "Fire", "Right"}},
                                   {"plus1", 0, {"Red Side", "Yellow Side", "Green Side", "Blue Side"}, true, 30},
                                   {"lightfgt", 5, {"P1 Button 6", "P2 Button 7", "P1 Button 1", "P1 Button 8"}},
                                   {"bshipg", 0, {"P1 A", "P1 1", "P1 Fire", "Load/Go Switch", "P1 Fire", "P2 Fire"}},
                                   {"lilcomp", 4, {"Code 1", "Go", "Up", "Right"}},
                                   {"mdallas", 8, {"Key 2", "Enter", "Start Game", "Key 7"}},
                                   {"copspa", 8, {"Reset Key", "Modify", "Key 1", "Key 2"}, false},
                                   {"dimension", 8, {"Key 1", "Key 2", "Plus", "Key 7", "Enter"}, false},
                                   {"solution", 8, {"Key 1", "Key 2", "Plus", "Key 7", "Enter"}, false}};
  for (const Play& play : plays) {
    DYNAMIC_SECTION(play.model) {
      TestMachine machine("cop400", play.model);
      int most = 0;
      bool heard = false;
      for (int turn = 0; turn < 12; ++turn) {
        machine.press({play.buttons[static_cast<std::size_t>(turn) % play.buttons.size()]}, play.held, 0);
        for (int frame = 0; frame < 40; ++frame) {
          machine.run(1);
          most = std::max(most, count_lights(machine, play.grids));
          heard = heard || audible(machine);
        }
      }
      CHECK((most > 0 || play.grids == 0));
      CHECK((heard || !play.sound));
    }
  }
}

TEST_CASE("The Dimension adds", "[cop400]") {
  TestMachine machine("cop400", "dimension");
  machine.run(60);
  for (const char* key : {"Key 1", "Plus", "Key 7", "Enter"}) {
    machine.press({key}, 8, 8);
  }
  machine.run(30);
  // feet, inches and fractions: "8.0-"
  bool eight = false;
  for (int digit = 0; digit < 8; ++digit) {
    eight = eight || (machine.peek(static_cast<std::uint16_t>(digit * 2), "Display") & 0x7F) == 0x7F;
  }
  CHECK(eight);
}

TEST_CASE("Basketball 2, with its two processors, is the same after going back to a state", "[cop400][determinism]") {
  TestMachine machine("cop400", "mbaskb2");
  check_replay(machine, 400, [](int frame) {
    return frame % 20 < 9 ? std::vector<std::string>{frame % 40 < 20 ? "P1 Up" : "Shoot"} : std::vector<std::string>{};
  });
}
