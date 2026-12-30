// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Nintendo's games with their own programs, which are local. Our test ROM (tests/roms/gamewatch) covers the wiring
// without.

#include "cores/shared/tests/test_machine.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine::cores::testing;

constexpr int kSegments = 0x240;

std::vector<bool> segments(TestMachine& machine) {
  std::vector<bool> on;
  for (int segment = 0; segment < kSegments; ++segment) {
    on.push_back(machine.peek(static_cast<std::uint16_t>(segment), "Display") != 0);
  }
  return on;
}
int count(const std::vector<bool>& segments) { return static_cast<int>(std::ranges::count(segments, true)); }

bool audible(TestMachine& machine) {
  const auto audio = machine.session().core().audio().samples;
  return std::ranges::any_of(audio, [](int value) { return value > 300 || value < -300; });
}

// Starts a game and plays for some seconds. The display changes, and it beeps.
void check_plays(const std::string& model, const std::string& start, const std::string& play) {
  TestMachine machine("gamewatch", model);
  machine.run(120);
  machine.press({start}, 20, 20);
  std::vector<bool> before = segments(machine);
  CHECK(count(before) > 3);
  int changes = 0;
  bool heard = false;
  for (int turn = 0; turn < 12; ++turn) {
    machine.press({play}, 6, 0);
    for (int frame = 0; frame < 24; ++frame) {
      machine.run(1);
      heard = heard || audible(machine);
    }
    const auto now = segments(machine);
    changes += now != before ? 1 : 0;
    before = now;
  }
  CHECK(changes >= 2);
  CHECK(heard);
}

} // namespace

TEST_CASE("A Game & Watch shows all its figures when the battery goes in, and then plays", "[gamewatch]") {
  TestMachine machine("gamewatch", "ball");
  machine.run(60);
  CHECK(count(segments(machine)) > 40);
  const auto all = machine.picture();
  machine.press({"Game A"}, 20, 40);
  CHECK(count(segments(machine)) < 30);
  CHECK(machine.rows_changed(all) > 200);
}

TEST_CASE("A Game & Watch of each kind plays", "[gamewatch]") {
  struct Play {
    const char* model;
    const char* start;
    const char* play;
  };
  const std::vector<Play> plays = {
      {"ball", "Game A", "P1 Left"},     {"judge", "Game A", "P1 Hit"},     {"octopus", "Game A", "P1 Right"},
      {"dkong", "Game A", "P1 Button"},  {"mickdon", "Game A", "P1 Left"},  {"squish", "Game A", "P1 Up"},
      {"sbuster", "Game A", "P1 Right"}, {"gcliff", "Game", "P1 Button"},   {"zelda", "Game", "P1 Button"},
      {"climber", "Game", "P1 Button"},  {"climbern", "Game", "P1 Button"}, {"boxing", "Game A", "P1 Button"},
  };
  for (const Play& play : plays) {
    DYNAMIC_SECTION(play.model) { check_plays(play.model, play.start, play.play); }
  }
}

TEST_CASE("Ball: the juggler's arms follow the buttons", "[gamewatch]") {
  TestMachine machine("gamewatch", "ball");
  machine.run(120);
  machine.press({"Game A"}, 20, 40);
  const auto before = segments(machine);
  machine.press({"P1 Right"}, 10, 2);
  const auto after = segments(machine);
  CHECK(before != after);
}

TEST_CASE("A Game & Watch is the same after going back to a state", "[gamewatch][determinism]") {
  for (const char* model : {"ball", "dkong2", "zelda"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("gamewatch", model);
      check_replay(machine, 600, [&](int frame) {
        if (frame > 120 && frame < 140) {
          return std::vector<std::string>{std::string(model) == "zelda" ? "Game" : "Game A"};
        }
        return frame % 30 < 5 ? std::vector<std::string>{frame % 60 < 30 ? "P1 Left" : "P1 Right"}
                              : std::vector<std::string>{};
      });
    }
  }
}
