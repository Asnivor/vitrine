// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The games with their own programs, which are local. Our test ROM (tests/roms/mm5799) covers the wiring without.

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

// The bars of one digit.
int bars(TestMachine& machine, int grid) {
  return machine.peek(static_cast<std::uint16_t>(grid * 2), "Display") & 0x7F;
}

} // namespace

TEST_CASE("Games on the MM5799 light up, and those with a loudspeaker are heard", "[mm5799]") {
  struct Play {
    const char* model;
    int grids;
    bool sound;
    std::vector<std::string> buttons; // one after another
  };
  const std::vector<Play> plays = {
      {"mbaskb", 8, true, {"P1 Up", "P1 Right", "Shoot"}},      {"msoccer", 8, true, {"P1 Up", "P1 Right", "Shoot"}},
      {"mhockey", 8, true, {"P1 Up", "P1 Right", "Shoot"}},     {"mhockeya", 8, true, {"P1 Up", "P1 Right", "Shoot"}},
      {"qkracer", 9, false, {"Amateur", "Plus", "Key 5"}},      {"qkspeller", 4, false, {"Start", "Letter O", "Next"}},
      {"cambrp", 9, false, {"Key 1", "Plus", "Key 2", "Enter"}}};
  for (const Play& play : plays) {
    DYNAMIC_SECTION(play.model) {
      TestMachine machine("mm5799", play.model);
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
      CHECK(heard == play.sound);
    }
  }
}

TEST_CASE("The Cambridge Programmable adds", "[mm5799]") {
  TestMachine machine("mm5799", "cambrp");
  machine.run(60);
  for (const char* button : {"Key 1", "Plus", "Key 2", "Enter"}) {
    machine.press({button}, 8, 20);
  }
  machine.run(60);
  constexpr int kThree = 0x4F;
  bool found = false;
  for (int grid = 0; grid < 9; ++grid) {
    found = found || bars(machine, grid) == kThree;
  }
  CHECK(found);
}

TEST_CASE("Mattel's Basketball is the same after going back to a state", "[mm5799][determinism]") {
  TestMachine machine("mm5799", "mbaskb");
  check_replay(machine, 400, [](int frame) {
    return frame % 20 < 9 ? std::vector<std::string>{frame % 40 < 20 ? "Shoot" : "P1 Up"} : std::vector<std::string>{};
  });
}
