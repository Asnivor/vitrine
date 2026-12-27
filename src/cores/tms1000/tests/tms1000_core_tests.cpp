// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The games with their own programs, which are local: what a player sees and hears. Our test ROM (tests/roms/tms1000)
// covers every game's wiring without them.

#include "cores/shared/tests/test_machine.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine::cores::testing;

bool audible(TestMachine& machine) {
  const auto audio = machine.session().core().audio().samples;
  return std::ranges::any_of(audio, [](int value) { return value > 300 || value < -300; });
}

// The lights of the display's first grid that are on.
unsigned lights(TestMachine& machine) {
  return static_cast<unsigned>(machine.peek(0, "Display") | (machine.peek(1, "Display") << 8));
}
// The lights of all grids, counted.
int count_lights(TestMachine& machine, std::size_t grids) {
  int count = 0;
  for (std::size_t at = 0; at < grids * 2; ++at) {
    count += std::popcount(machine.peek(static_cast<std::uint16_t>(at), "Display"));
  }
  return count;
}

} // namespace

TEST_CASE("TMS1000: Simon plays a tune and takes the answer", "[tms1000]") {
  TestMachine machine("tms1000", "simon");
  machine.run(60);
  CHECK(lights(machine) == 0);
  machine.press({"Start"}, 10, 0);
  // the first lamp, with its tone
  REQUIRE(machine.run_until([&] { return lights(machine) != 0; }, 300));
  const unsigned lamp = lights(machine);
  machine.run(4);
  CHECK(audible(machine));
  const std::array<std::string, 4> names = {"Green", "Red", "Yellow", "Blue"};
  std::string answer;
  for (std::size_t colour = 0; colour < names.size(); ++colour) {
    if (lamp == 1u << colour) {
      answer = names[colour];
    }
  }
  REQUIRE_FALSE(answer.empty()); // one lamp alone
  REQUIRE(machine.run_until([&] { return lights(machine) == 0; }, 200));
  machine.run(15);
  machine.press({answer}, 15, 15);
  // it goes on with the same lamp and then another
  REQUIRE(machine.run_until([&] { return lights(machine) != 0; }, 200));
  CHECK(lights(machine) == lamp);
  REQUIRE(machine.run_until([&] { return lights(machine) == 0; }, 200));
  CHECK(machine.run_until([&] { return lights(machine) != 0; }, 60));
}

TEST_CASE("TMS1000: Merlin starts the game that is chosen", "[tms1000]") {
  for (const char* model : {"merlin", "mmerlin"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("tms1000", model);
      machine.run(60);
      machine.press({"New Game"}, 10, 20);
      machine.press({"Key 5"}, 10, 0);
      bool lit = false;
      bool heard = false;
      for (int frame = 0; frame < 300; ++frame) {
        machine.run(1);
        lit = lit || lights(machine) != 0;
        heard = heard || audible(machine);
      }
      CHECK(lit);
      CHECK(heard);
    }
  }
}

TEST_CASE("TMS1000: the football games show the field and move the runner", "[tms1000]") {
  for (const char* model : {"cqback", "h2hfootb"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("tms1000", model);
      machine.run(60);
      machine.press({"P1 Display"}, 10, 10);
      machine.run(60);
      CHECK(count_lights(machine, 9) >= 2);
      const auto picture = machine.picture();
      machine.press({"P1 Right"}, 8, 30);
      CHECK(machine.rows_changed(picture) > 10);
    }
  }
}

TEST_CASE("TMS1000: the other games light up when they are played", "[tms1000]") {
  struct Play {
    const char* model;
    std::size_t grids;
    std::vector<std::string> buttons;
  };
  const std::vector<Play> plays = {{"ssimon", 1, {"Start"}},
                                   {"copycat", 1, {"Play"}},
                                   {"comp4", 1, {"Key 7", "Key 8", "Key 9", "Enter", "Key 0", "Key 1", "Key 4", "Enter"}},
                                   {"amaztron", 4, {"Game Select", "Game Start"}},
                                   {"bankshot", 9, {"Select/Score", "Cue Up/Shoot"}},
                                   {"splitsec", 8, {"Select", "Start"}}};
  for (const Play& play : plays) {
    DYNAMIC_SECTION(play.model) {
      TestMachine machine("tms1000", play.model);
      machine.run(60);
      int most = count_lights(machine, play.grids);
      for (const std::string& button : play.buttons) {
        machine.press({button}, 10, 0);
        for (int frame = 0; frame < 60; ++frame) {
          machine.run(1);
          most = std::max(most, count_lights(machine, play.grids));
        }
      }
      CHECK(most > 0);
    }
  }
}

TEST_CASE("TMS1000: a game is the same after going back to a state", "[tms1000][determinism]") {
  TestMachine machine("tms1000", "simon");
  check_replay(machine, 400, [](int frame) -> std::vector<std::string> {
    if (frame > 30 && frame < 40) {
      return {"Start"};
    }
    if (frame > 200 && frame < 210) {
      return {"Skill Switch"};
    }
    return frame > 220 && frame % 40 < 12 ? std::vector<std::string>{"Red"} : std::vector<std::string>{};
  });
}
