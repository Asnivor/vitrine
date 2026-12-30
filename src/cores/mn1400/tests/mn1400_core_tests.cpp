// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The games with their own programs, which are local. Our test ROM (tests/roms/mn1400) covers the wiring without.

#include "cores/shared/tests/test_machine.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine::cores::testing;

// Runs, and says how many lights were on at once at the most, and whether the loudspeaker was heard.
struct Seen {
  int lights = 0;
  bool heard = false;
};
Seen watch(TestMachine& machine, int grids, int frames) {
  Seen seen;
  for (int frame = 0; frame < frames; ++frame) {
    machine.run(1);
    int count = 0;
    for (int at = 0; at < grids * 2; ++at) {
      count += std::popcount(machine.peek(static_cast<std::uint16_t>(at), "Display"));
    }
    seen.lights = std::max(seen.lights, count);
    const auto audio = machine.session().core().audio().samples;
    seen.heard = seen.heard || std::ranges::any_of(audio, [](int value) { return value > 300 || value < -300; });
  }
  return seen;
}

} // namespace

TEST_CASE("Computer Perfection answers its buttons", "[mn1400]") {
  TestMachine machine("mn1400", "compperf");
  watch(machine, 1, 60);
  machine.press({"Set"}, 10, 0);
  Seen all;
  for (int button = 0; button < 10; ++button) {
    machine.press({"Button " + std::to_string(button)}, 10, 0);
    const Seen seen = watch(machine, 1, 30);
    all.lights = std::max(all.lights, seen.lights);
    all.heard = all.heard || seen.heard;
  }
  CHECK(all.lights > 0);
  CHECK(all.heard);
}

TEST_CASE("Tomy's Basketball shows its players and is heard", "[mn1400]") {
  TestMachine machine("mn1400", "tmbaskb");
  Seen all = watch(machine, 6, 120);
  for (const char* button : {"P1 Pass", "P1 Shoot", "P1 Defense", "P1 Shoot"}) {
    machine.press({button}, 10, 0);
    const Seen seen = watch(machine, 6, 120);
    all.lights = std::max(all.lights, seen.lights);
    all.heard = all.heard || seen.heard;
  }
  CHECK(all.lights > 1);
  CHECK(all.heard);
}

TEST_CASE("Tomy's Basketball is the same after going back to a state", "[mn1400][determinism]") {
  TestMachine machine("mn1400", "tmbaskb");
  check_replay(machine, 400, [](int frame) {
    return frame % 20 < 9 ? std::vector<std::string>{frame % 40 < 20 ? "P1 Shoot" : "P1 Pass"}
                          : std::vector<std::string>{};
  });
}

TEST_CASE("Scrabble Lexor on Matsushita's chip lights up, and answers its keys", "[mn1400]") {
  TestMachine machine("mn1400", "scrablexa");
  const Seen first = watch(machine, 8, 60);
  machine.press({"Solo"}, 20, 0);
  const Seen seen = watch(machine, 8, 120);
  CHECK(seen.lights > first.lights); // it says PLAYER
  CHECK(seen.heard);
}

TEST_CASE("Scrabble Lexor on Matsushita's chip is the same after going back to a state", "[mn1400][determinism]") {
  TestMachine machine("mn1400", "scrablexa");
  check_replay(machine, 400, [](int frame) {
    return frame % 60 < 30 ? std::vector<std::string>{"Solo"} : std::vector<std::string>{"Q"};
  });
}
