// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The other makers' games with their own programs, which are local. Our test ROM (tests/roms/lcdgames) covers the
// wiring without.

#include "cores/shared/tests/test_machine.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine::cores::testing;

std::vector<bool> figures(TestMachine& machine) {
  constexpr int kSegments = 0x240;
  std::vector<bool> on;
  for (int segment = 0; segment < kSegments; ++segment) {
    on.push_back(machine.peek(static_cast<std::uint16_t>(segment), "Display") != 0);
  }
  return on;
}

bool audible(TestMachine& machine) {
  const auto audio = machine.session().core().audio().samples;
  return std::ranges::any_of(audio, [](int value) { return value > 300 || value < -300; });
}

} // namespace

TEST_CASE("The other makers' LCD games start, change and beep", "[lcdgames]") {
  struct Play {
    const char* model;
    const char* start;
    const char* play;
  };
  const std::vector<Play> plays = {
      {"ktopgun", "Start", "P1 Button 1"},     {"kbucky", "Start", "P1 Button 1"},
      {"tddragon", "Start", "P1 Button 1"},    {"tbtoads", "Start", "P1 Button 1"},
      {"tmchammer", "Start", "P1 Left Up"},    {"tsonic", "Start", "P1 Right"},
      {"nupogodi", "Game A", "P1 Right Down"}, {"vinnpukh", "Game A", "P1 Right"},
      {"trsrescue", "Game A", "P1 Left"},      {"trtreisl", "Game A", "P1 Button 1"},
      {"trdivadv", "Game A", "P1 Up"},         {"nummunch", "Game", "P1 Right"},
  };
  for (const Play& play : plays) {
    DYNAMIC_SECTION(play.model) {
      TestMachine machine("lcdgames", play.model);
      machine.run(120);
      machine.press({play.start}, 15, 60);
      machine.press({play.start}, 15, 0);
      bool heard = false;
      for (int frame = 0; frame < 300; ++frame) { // Top Gun shows its stage for as long as buttons go down
        machine.run(1);
        heard = heard || audible(machine); // Double Dragon has a tune here, and then only blows that hit
      }
      std::vector<bool> before = figures(machine);
      int changes = 0;
      for (int turn = 0; turn < 24; ++turn) {
        machine.press({play.play}, 6, 0);
        for (int frame = 0; frame < 24; ++frame) {
          machine.run(1);
          heard = heard || audible(machine);
        }
        const auto now = figures(machine);
        changes += now != before ? 1 : 0;
        before = now;
      }
      CHECK(changes >= 2);
      CHECK(heard);
    }
  }
}

TEST_CASE("Other makers' LCD games are the same after going back to a state", "[lcdgames][determinism]") {
  for (const char* model : {"tddragon", "tsonic", "trtreisl"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("lcdgames", model);
      check_replay(machine, 600, [&](int frame) {
        if (frame > 120 && frame < 140) {
          return std::vector<std::string>{std::string(model) == "trtreisl" ? "Game A" : "Start"};
        }
        return frame % 30 < 5 ? std::vector<std::string>{frame % 60 < 30 ? "P1 Left" : "P1 Right"}
                              : std::vector<std::string>{};
      });
    }
  }
}
