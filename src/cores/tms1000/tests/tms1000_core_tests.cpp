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
  const std::vector<Play> plays = {
      {"ssimon", 1, {"Start"}},
      {"copycat", 1, {"Play"}},
      {"comp4", 1, {"Key 7", "Key 8", "Key 9", "Enter", "Key 0", "Key 1", "Key 4", "Enter"}},
      {"amaztron", 4, {"Game Select", "Game Start"}},
      {"bankshot", 9, {"Select/Score", "Cue Up/Shoot"}},
      {"splitsec", 8, {"Select", "Start"}},
      {"h2hbaskb", 12, {"Start/Display"}},
      {"h2hhockey", 12, {"Start/Display"}},
      {"h2hbaseb", 9, {"P1 Swing", "Button P"}},
      {"tc4", 10, {"P1 D/K", "P1 Pass/Shoot 1", "P1 Pass/Shoot 2"}},
      {"esoccer", 10, {"P1 Kick", "P1 Up"}},
      {"ebball", 9, {"Change Sides", "P2 Fast Ball", "P1 Batter"}},
      {"ebball2", 10, {"P2 Fast Ball", "P1 Batter"}},
      {"ebball3", 10, {"P2 Fast Ball", "P1 Batter"}},
      {"einvader", 10, {"P1 Fire", "P1 Left"}},
      {"raisedvl", 10, {"Shoot"}},
      {"tcfball", 11, {"P1 Status", "P1 Score"}},
      {"starwbc", 9, {"Basic Game", "Start Turn"}},
      {"lostreas", 1, {"Key 1", "Key 2", "North-South Gold"}},
      {"cnsector", 10, {"Recall", "Next Ship"}},
      {"elecdet", 7, {"Power On", "Key 1", "Enter"}},
      {"stopthief", 3, {"Power On", "Clue"}},
      {"arcmania", 1, {"Orange 2"}},
      {"mbdtower", 9, {"Move Piece", "Yes/Buy"}},
      {"ditto", 1, {"Yellow Button"}},
      {"wizatron", 9, {"Key 1", "Plus"}},
      {"lilprof", 9, {"Set", "Go"}},
      {"mathmagi", 11, {"Key 1", "Select Sum"}},
      {"f2pbball", 9, {"P2 Fast", "P1 Pitch", "P1 Swing"}},
      {"f3in1", 10, {"P Button", "K Button"}},
      {"cnfball", 9, {"P1 Status", "P1 Right"}},
      {"cnbaskb", 9, {"P1 Shoot", "P1 Right"}},
      {"tmvolleyb", 3, {"P1 Serve", "Show Score"}},
      {"ssports4", 10, {"P1 Info/Up-Right", "P1 Kick/Up-Left"}},
      {"scruiser", 8, {"P1 Kick", "P1 Info"}},
      {"playmaker", 10, {"P1 Shoot"}},
      {"dxfootb", 14, {"P1 Score", "P1 Pass"}},
      {"fingbowl", 3, {"Track 14", "Track 2"}},
      {"t7in1ss", 9, {"P1 Button 1", "P1 Button 2"}},
      {"ebaskb2", 10, {"P1 Shoot"}},
      {"h2hboxing", 11, {"P1 Block", "P1 Punch"}},
      {"matchnum", 4, {"Change Players", "Square 1"}},
      {"eleciq", 9, {"Column A", "Row 1"}},
      {"phpball", 11, {"Shoot"}},
      {"strobe", 1, {"Start"}},
      {"starwlb", 1, {"P1 Button F", "P2 Button F"}},
      {"pbmastm", 1, {"Code", "Battery Test"}},
      {"astro", 10, {"Key 1", "Plus"}},
      {"monkeysee", 1, {"Key 1", "Plus", "Key 1", "Equals", "Key 3", "Ask"}},
      {"subwars", 13, {"P1 Fire"}},
      {"ebknight", 10, {"Shoot"}},
      {"zodiac", 10, {"Key 1", "Enter Date"}},
      {"esbattle", 10, {"P1 Launch", "P2 Launch"}},
      {"blastit", 10, {"Serve"}},
      {"qfire", 1, {"Trigger", "Target 1"}},
      {"comparc", 1, {"Game Selector", "Lighted Button 1", "Start", "Lighted Button 2"}},
      {"quizwizc", 10, {"Go"}},
      {"xl25", 1, {"Random Lights", "Square 1", "Square 13"}},
      {"gpoker", 11, {"Go", "Deal"}}};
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

TEST_CASE("TMS1000: a game that is switched off stays dark until its button is pressed", "[tms1000]") {
  for (const char* model : {"elecdet", "stopthief"}) {
    DYNAMIC_SECTION(model) {
      TestMachine machine("tms1000", model);
      machine.run(60);
      machine.press({"Power Off"}, 10, 30);
      CHECK(count_lights(machine, 7) == 0);
      machine.press({"Key 1"}, 10, 30);
      CHECK(count_lights(machine, 7) == 0);
      machine.press({"Power On"}, 10, 0);
      CHECK(machine.run_until([&] { return count_lights(machine, 7) != 0; }, 300));
    }
  }
}

TEST_CASE("TMS1000: Dark Tower's drum turns", "[tms1000]") {
  TestMachine machine("tms1000", "mbdtower");
  // the windows' lamps show cards from more than one side of the drum
  unsigned sides = 0;
  const auto watch = [&](int frames) {
    for (int frame = 0; frame < frames; ++frame) {
      machine.run(1);
      for (unsigned side = 0; side < 8; ++side) {
        if (machine.peek(static_cast<std::uint16_t>((side + 2) * 2 + 1), "Display") != 0) {
          sides |= 1u << side;
        }
      }
    }
  };
  machine.run(60);
  for (const char* button : {"Move Piece", "Yes/Buy", "Yes/Buy", "Move Piece", "Tomb/Ruin", "Yes/Buy", "Bazaar"}) {
    machine.press({button}, 10, 0);
    watch(600);
  }
  CHECK(std::popcount(sides) > 1);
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
