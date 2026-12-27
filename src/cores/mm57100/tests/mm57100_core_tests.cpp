// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"

#include <algorithm>
#include <string>
#include <vector>

namespace {

using namespace vitrine::cores::testing;

constexpr std::uint16_t kPhase = 2; // of the chip's registers
constexpr std::uint8_t kPlaying = 1;

bool audible(TestMachine& machine) {
  const auto audio = machine.session().core().audio().samples;
  return std::ranges::any_of(audio, [](int value) { return value > 500 || value < -500; });
}

} // namespace

TEST_CASE("Adversary: serves by itself, sounds, and Game Select changes the colours", "[mm57100]") {
  TestMachine machine("mm57100", "");
  machine.run(95);
  CHECK(machine.peek(kPhase, "Registers") == 0);
  machine.run(1);
  CHECK(machine.peek(kPhase, "Registers") == kPlaying);
  CHECK(machine.lit_pixels() > 1000);
  machine.press({"P1 Up", "P2 Up"}, 40, 0); // where a ball that is served upwards soon meets the wall
  bool heard = false;
  CHECK(machine.run_until(
      [&] {
        heard = heard || audible(machine);
        return heard;
      },
      900));
  const auto tennis = machine.picture();
  machine.press({"Game Select"});
  CHECK(machine.rows_changed(tennis) == 242);
}

TEST_CASE("Adversary: practice moves both bats with one control", "[mm57100]") {
  const auto changed = [](bool practice) {
    TestMachine machine("mm57100", "", {{"practice", practice}});
    machine.run(1);
    const auto before = machine.picture();
    machine.press({"P1 Down"}, 20, 0);
    const auto after = machine.picture();
    int dots = 0;
    for (std::size_t dot = 0; dot < before.size(); ++dot) {
      dots += before[dot] != after[dot] ? 1 : 0;
    }
    return dots;
  };
  CHECK(changed(true) == 2 * changed(false));
}

TEST_CASE("Adversary: a state in the middle of a volley plays on the same", "[mm57100]") {
  TestMachine machine("mm57100", "");
  check_replay(machine, 1200, [](int frame) -> std::vector<std::string> {
    if (frame < 4) {
      return {"Game Select"};
    }
    return {frame / 40 % 2 == 0 ? "P1 Down" : "P1 Up", frame / 25 % 2 == 0 ? "P2 Up" : "P2 Down"};
  });
}
