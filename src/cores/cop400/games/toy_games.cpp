// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_cop400.cpp (how the lights, buttons and loudspeakers are wired;
// BSD-3-Clause) and MAME @ db241df3f0 src/mame/layout/{bshipg, ctstein, funjacks, funrlgl, funtag, lchicken, lightfgt,
// lilcomp, minspace}.lay (where the lights and the print lie; CC0-1.0) Modifications: Copyright (C) 2026 Vitrine
// contributors, GPL-3.0-or-later. Tables for Vitrine's own machine, with the buttons laid out anew.

// Toys and board games.

#include "cores/cop400/games.h"
#include "cores/handhelds/faces.h"
#include "cores/handhelds/shapes.h"

#include <cstdint>
#include <vector>

namespace vitrine::cores::cop400 {
namespace {

using namespace handhelds;
using Outputs = Game::Outputs;
using P = Print::Shape;
using L = Lamp::Shape;

// The chicken's perch closes a contact in the last part of its turn (MAME's estimate).
constexpr std::uint8_t kPerchContact = 0xE8;

// The wand's place, of the twelve that the program can tell apart.
[[nodiscard]] int wand_place(std::uint8_t position) {
  constexpr int kPlaces = 12;
  return position * kPlaces >> 8;
}

[[nodiscard]] Button with_power(Button button, Button::Power power) {
  button.power = power;
  return button;
}

// ---- Einstein ----

constexpr Print kEinsteinPrints[] = {
    {P::Box, -1, -1, 52, 24, {191, 186, 178}},
    {P::Box, 21, 1, 8, 20, {153, 150, 145}},
    {P::Text, 13, -4.94, 24, 2.62, {40, 40, 44}, "EINSTEIN"},
};
constexpr Lamp kEinsteinLamps[] = {
    {0, 0, L::Box, -1, -1, 21, 11},
};
constexpr Lamp kEinsteinLamps2[] = {
    {0, 1, L::Box, 30, 12, 21, 11},
};
constexpr Lamp kEinsteinLamps3[] = {
    {0, 2, L::Box, -1, 12, 21, 11},
};
constexpr Lamp kEinsteinLamps4[] = {
    {0, 3, L::Box, 30, -1, 21, 11},
};
constexpr Scale kEinsteinScale{16, 36, 106};

Outputs wire_einstein(const Pins& pins) { return {1, pins.l & 0x0Fu, low_lines(pins.g, 0, 3), loud(pins.sk)}; }
Inputs read_einstein(const Pins& pins, const Lines& lines) {
  Inputs in;
  in.l = static_cast<std::uint8_t>(((~down(lines, pins.g, 0, 3) & 0x0F) << 4) | 0x0F);
  return in;
}

CopGame make_einstein() {
  CopGame made;
  Game& game = made.game;
  game.id = "ctstein";
  game.name = "Einstein";
  game.maker = "Castle Toy";
  game.clock_hz = 850'000;
  game.cycles = 4;
  game.grids = 1;
  game.share = 3;
  game.width = 872;
  game.height = 520;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) { draw_face(surface, {{206, 202, 192}, {}, kEinsteinScale, kEinsteinPrints}); };
  add_lamps(game.lights, kEinsteinLamps, kEinsteinScale, {255, 70, 50});
  add_lamps(game.lights, kEinsteinLamps2, kEinsteinScale, {255, 226, 70});
  add_lamps(game.lights, kEinsteinLamps3, kEinsteinScale, {96, 240, 80});
  add_lamps(game.lights, kEinsteinLamps4, kEinsteinScale, {84, 120, 255});
  game.buttons = {
      bare("Red Button", "1, Up, Pad1 B, Pad1 Up", 2, 1, 20, 90, 336, 176),
      bare("Yellow Button", "4, Right, Pad1 Y, Pad1 Right", 2, 2, 516, 298, 336, 176),
      bare("Green Button", "3, Down, Pad1 A, Pad1 Down", 2, 4, 20, 298, 336, 176),
      bare("Blue Button", "2, Left, Pad1 X, Pad1 Left", 2, 8, 516, 90, 336, 176),
      key("Start", "Return, Pad1 Start", 1, 1, 386, 380, 100, 46, "Start", {198, 44, 38}, kWhite),
      key("Best Score", "Tab, Pad1 Back", 1, 2, 386, 130, 100, 46, "Best", {52, 98, 186}, kWhite),
  };
  game.switches = {
      slide("Skill Switch", "G, Pad1 LT", "Difficulty", {{"1", 0, 1}, {"2", 0, 2}, {"3", 0, 4}, {"4", 0, 8}}, 376, 232,
            120, 16, {14, 14, 16}),
  };
  made.chip = devices::Cop400Model::Cop420;
  made.program = {"cop421-nez_n", "b2b74891d36813d9a1eefd56a925054997c4b7f7"};
  made.wire = wire_einstein;
  made.read = read_einstein;
  return made;
}

// ---- I Took a Lickin' From a Chicken ----

constexpr Print kChickenPrints[] = {
    {P::Disc, 6.3, 2.6, 4.4, 4.4, {236, 196, 44}},
    {P::Disc, 7.2, 0.2, 2.6, 2.6, {244, 208, 60}},
    {P::Disc, 7.75, 1, 0.4, 0.4, {20, 20, 20}},
    {P::Disc, 8.85, 1, 0.4, 0.4, {20, 20, 20}},
    {P::Box, 8.25, 1.55, 0.5, 0.45, {230, 120, 30}},
    {P::Disc, 8.1, -0.35, 0.8, 0.8, {208, 44, 40}},
    {P::Box, 0, 9.75, 17, 17.5, {178, 178, 178}},
    {P::Box, 0, 10, 17, 17, {228, 78, 52}},
    {P::Box, 0, 10, 5, 5, {230, 230, 230}},
    {P::Box, 6, 10, 5, 5, {230, 230, 230}},
    {P::Box, 12, 10, 5, 5, {230, 230, 230}},
    {P::Box, 0, 16, 5, 5, {230, 230, 230}},
    {P::Box, 6, 16, 5, 5, {230, 230, 230}},
    {P::Box, 12, 16, 5, 5, {230, 230, 230}},
    {P::Box, 0, 22, 5, 5, {230, 230, 230}},
    {P::Box, 6, 22, 5, 5, {230, 230, 230}},
    {P::Box, 12, 22, 5, 5, {230, 230, 230}},
    {P::Text, 9, 28, 5, 1, {236, 234, 226}, "CHICKEN"},
    {P::Text, 9, 29.3, 5, 1, {236, 234, 226}, "PLAYER"},
};
constexpr Lamp kChickenLamps[] = {
    {0, 2, L::Word, 0, 10, 5, 5, "1"},     {0, 1, L::Word, 6, 10, 5, 5, "2"},     {0, 0, L::Word, 12, 10, 5, 5, "3"},
    {1, 2, L::Word, 0, 16, 5, 5, "4"},     {1, 1, L::Word, 6, 16, 5, 5, "5"},     {1, 0, L::Word, 12, 16, 5, 5, "6"},
    {2, 2, L::Word, 0, 22, 5, 5, "7"},     {2, 1, L::Word, 6, 22, 5, 5, "8"},     {2, 0, L::Word, 12, 22, 5, 5, "9"},
    {0, 3, L::Disc, 7.2, 28.05, 0.9, 0.9}, {1, 3, L::Disc, 7.2, 29.35, 0.9, 0.9},
};
constexpr Lamp kChickenLamps2[] = {
    {3, 4, L::Disc, 8.28, 4.18, 0.44, 0.44},  {3, 5, L::Disc, 10.61, 4.56, 0.44, 0.44},
    {3, 6, L::Disc, 11.58, 5.48, 0.44, 0.44}, {3, 7, L::Disc, 10.61, 6.4, 0.44, 0.44},
    {3, 8, L::Disc, 8.28, 6.78, 0.44, 0.44},  {3, 9, L::Disc, 5.95, 6.4, 0.44, 0.44},
    {3, 10, L::Disc, 4.98, 5.48, 0.44, 0.44}, {3, 11, L::Disc, 5.95, 4.56, 0.44, 0.44},
};
constexpr Scale kChickenScale{26, 24, 46};

Outputs wire_chicken(const Pins& pins) {
  // the chicken turns whatever the lights do: a lamp round its perch shows where it looks
  const std::uint32_t looks = 0x10u << (pins.position >> 5);
  const std::uint32_t row = (1u << ((pins.l >> 4) & 7)) & 7;
  return {row | 8, (~pins.l & 0x0Fu) | looks, low_lines(pins.d, 0, 4), loud(pins.so)};
}
Inputs read_chicken(const Pins& pins, const Lines& lines) {
  Inputs in;
  const std::uint32_t turned = (pins.d & 8) == 0 && pins.position > kPerchContact ? 8 : 0;
  in.g = static_cast<std::uint8_t>(~(down(lines, pins.d, 0, 3) | turned) & 0x0F);
  in.si = pins.so;
  return in;
}

CopGame make_chicken() {
  CopGame made;
  Game& game = made.game;
  game.id = "lchicken";
  game.name = "I Took a Lickin' From a Chicken";
  game.maker = "LJN Toys";
  game.clock_hz = 850'000;
  game.cycles = 4;
  game.grids = 4;
  game.share = 6;
  game.width = 490;
  game.height = 872;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) { draw_face(surface, {{150, 96, 44}, {}, kChickenScale, kChickenPrints}); };
  add_lamps(game.lights, kChickenLamps, kChickenScale);
  add_lamps(game.lights, kChickenLamps2, kChickenScale, {255, 210, 90});
  game.buttons = {
      bare("Key 1", "1, Keypad 1, Pad1 LT", 2, 1, 24, 306, 130, 130),
      bare("Key 2", "2, Keypad 2, Pad1 Down", 1, 1, 180, 306, 130, 130),
      bare("Key 3", "3, Keypad 3, Pad1 RT", 0, 1, 336, 306, 130, 130),
      bare("Key 4", "4, Keypad 4, Pad1 Left", 2, 2, 24, 462, 130, 130),
      bare("Key 5", "5, Keypad 5, Pad1 A", 1, 2, 180, 462, 130, 130),
      bare("Key 6", "6, Keypad 6, Pad1 Right", 0, 2, 336, 462, 130, 130),
      bare("Key 7", "7, Keypad 7, Pad1 LB", 2, 4, 24, 618, 130, 130),
      bare("Key 8", "8, Keypad 8, Pad1 Up", 1, 4, 180, 618, 130, 130),
      bare("Key 9", "9, Keypad 9, Pad1 RB", 0, 4, 336, 618, 130, 130),
  };
  made.chip = devices::Cop400Model::Cop420;
  made.program = {"cop421-njc_n", "9714327518f65ebefe38ac7911bed2b9b9c77307"};
  made.extra = Extra::Motor;
  made.wire = wire_chicken;
  made.read = read_chicken;
  return made;
}

// ---- Funtronics: Jacks ----

constexpr Print kJacksPrints[] = {
    {P::Disc, 0.3, 0.6, 10.4, 10.4, {28, 28, 32}},
};
constexpr Lamp kJacksLamps[] = {
    {3, 1, L::Disc, 0.2, 0.2, 1, 1}, {3, 0, L::Disc, 9.8, 0.2, 1, 1}, {2, 0, L::Disc, 4, 2, 1, 1},
    {2, 1, L::Disc, 6, 2, 1, 1},     {1, 1, L::Disc, 3, 4, 1, 1},     {0, 1, L::Disc, 7, 4, 1, 1},
    {1, 0, L::Disc, 4, 6, 1, 1},     {0, 0, L::Disc, 6, 6, 1, 1},
};
constexpr Scale kJacksScale{36, 42, 70};

Outputs wire_jacks(const Pins& pins) {
  return {~pins.d & 0x0Fu, pins.l & 3u, low_lines(pins.d, 0, 3) | 8, loud((pins.g & 2) != 0)};
}
Inputs read_jacks(const Pins& pins, const Lines& lines) {
  Inputs in;
  in.l = static_cast<std::uint8_t>((~down(lines, pins.d, 0, 3) & 0x30) | (pins.l & 3));
  in.g = static_cast<std::uint8_t>((~lines[3] & 0x0C) | (pins.g & 2));
  return in;
}

CopGame make_jacks() {
  CopGame made;
  Game& game = made.game;
  game.id = "funjacks";
  game.name = "Funtronics: Jacks";
  game.maker = "Mattel Electronics";
  game.clock_hz = 850'000;
  game.cycles = 16;
  game.grids = 4;
  game.share = 6;
  game.width = 480;
  game.height = 560;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{214, 60, 50}, {"JACKS", {240, 38}, 24}, kJacksScale, kJacksPrints});
  };
  add_lamps(game.lights, kJacksLamps, kJacksScale);
  game.buttons = {
      round_key("Button 1", "1, Pad1 Y", 2, 16, 269.6, 78, 56, "1", {226, 190, 52}),
      round_key("Button 2", "2, Pad1 B", 0, 16, 341.6, 204, 56, "2", {226, 190, 52}),
      round_key("Button 3", "3, Pad1 A", 0, 32, 269.6, 330, 56, "3", {226, 190, 52}),
      round_key("Button 4", "4, Pad1 X", 1, 32, 154.4, 330, 56, "4", {226, 190, 52}),
      round_key("Button 5", "5, Pad1 LB", 1, 16, 82.4, 204, 56, "5", {226, 190, 52}),
      round_key("Button 6", "6, Pad1 RB", 2, 32, 154.4, 78, 56, "6", {226, 190, 52}),
      round_key("Start", "Return, Pad1 Start", 3, 4, 212, 405.6, 56, "Start", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 3, 0}, {"2", 3, 8}}, 376, 500, 70, 16),
  };
  made.chip = devices::Cop400Model::Cop410;
  made.program = {"cop410l_b_ngs", "f116cc27ae721b3a3e178fa13765808bdc275663"};
  made.wire = wire_jacks;
  made.read = read_jacks;
  return made;
}

// ---- Funtronics: Red Light Green Light ----

constexpr Print kRedLightPrints[] = {
    {P::Box, -0.6, -0.6, 2.2, 12.2, {30, 30, 34}},
    {P::Box, 7.4, -0.6, 2.2, 12.2, {30, 30, 34}},
    {P::Box, 3.3, 1.4, 2.4, 4.2, {30, 30, 34}},
};
constexpr Lamp kRedLightLamps[] = {
    {0, 0, L::Disc, -0.1, -0.1, 1.2, 1.2}, {1, 0, L::Disc, -0.1, 1.9, 1.2, 1.2}, {2, 0, L::Disc, -0.1, 3.9, 1.2, 1.2},
    {3, 0, L::Disc, -0.1, 5.9, 1.2, 1.2},  {0, 2, L::Disc, -0.1, 7.9, 1.2, 1.2}, {1, 2, L::Disc, -0.1, 9.9, 1.2, 1.2},
    {2, 2, L::Disc, 3.9, 1.9, 1.2, 1.2},   {0, 1, L::Disc, 7.9, -0.1, 1.2, 1.2}, {1, 1, L::Disc, 7.9, 1.9, 1.2, 1.2},
    {2, 1, L::Disc, 7.9, 3.9, 1.2, 1.2},   {3, 1, L::Disc, 7.9, 5.9, 1.2, 1.2},  {0, 3, L::Disc, 7.9, 7.9, 1.2, 1.2},
    {1, 3, L::Disc, 7.9, 9.9, 1.2, 1.2},
};
constexpr Lamp kRedLightLamps2[] = {
    {3, 3, L::Disc, 3.9, 3.9, 1.2, 1.2},
};
constexpr Scale kRedLightScale{36, 78, 92};

Outputs wire_red_light(const Pins& pins) { return {~pins.d & 0x0Fu, ~pins.l & 0x0Fu, 1, loud((pins.g & 8) != 0)}; }
Inputs read_red_light(const Pins& /*pins*/, const Lines& lines) {
  Inputs in;
  in.g = static_cast<std::uint8_t>(~lines[0] & 0x0F);
  return in;
}

CopGame make_red_light() {
  CopGame made;
  Game& game = made.game;
  game.id = "funrlgl";
  game.name = "Funtronics: Red Light Green Light";
  game.maker = "Mattel Electronics";
  game.clock_hz = 800'000;
  game.cycles = 16;
  game.grids = 4;
  game.share = 6;
  game.width = 480;
  game.height = 700;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{44, 120, 70}, {"RED LIGHT GREEN LIGHT", {240, 44}, 20}, kRedLightScale, kRedLightPrints});
  };
  add_lamps(game.lights, kRedLightLamps, kRedLightScale);
  add_lamps(game.lights, kRedLightLamps2, kRedLightScale, {60, 240, 80});
  game.buttons = {
      round_key("P1 Button", "A, Space, Pad1 A", 0, 1, 64, 560, 64, "1", {226, 190, 52}),
      round_key("P2 Button", "L, Pad2 A", 0, 2, 352, 560, 64, "2", {226, 190, 52}),
      with_power(round_key("Start", "Return, Pad1 Start", 5, 1, 208, 560, 64, "Start", {198, 44, 38}, kWhite),
                 Button::Power::Restart),
  };
  game.switches = {
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 0, 0}, {"2", 0, 4}}, 200, 650, 80, 16),
  };
  made.chip = devices::Cop400Model::Cop410;
  made.program = {"cop410l_b_nhz", "f0bc8125d922949e0d7ab1ba89c805a836d20e09"};
  made.floating_l = 0xFF;
  made.wire = wire_red_light;
  made.read = read_red_light;
  return made;
}

// ---- Funtronics: Tag ----

constexpr Print kTagPrints[] = {
    {P::Box, 2.4, 2.6, 8.2, 5.8, {30, 30, 34}},
};
constexpr Lamp kTagLamps[] = {
    {0, 1, L::Disc, 2.9, 2.9, 1.2, 1.2}, {1, 1, L::Disc, 5.9, 2.9, 1.2, 1.2}, {2, 1, L::Disc, 8.9, 2.9, 1.2, 1.2},
    {3, 0, L::Disc, 5.9, 4.9, 1.2, 1.2}, {0, 0, L::Disc, 2.9, 6.9, 1.2, 1.2}, {1, 0, L::Disc, 5.9, 6.9, 1.2, 1.2},
    {2, 0, L::Disc, 8.9, 6.9, 1.2, 1.2},
};
constexpr Scale kTagScale{37, -10, 26};

Outputs wire_tag(const Pins& pins) {
  return {~pins.d & 0x0Fu, pins.l & 3u, low_lines(pins.d, 0, 3) | 0x18, loud((pins.g & 4) != 0)};
}
Inputs read_tag(const Pins& pins, const Lines& lines) {
  Inputs in;
  in.l = static_cast<std::uint8_t>((~lines[4] & 4) | 8);
  in.g = static_cast<std::uint8_t>((~(down(lines, pins.d, 0, 3) & 3) & 3) | (~lines[3] & 8) | 4);
  return in;
}

CopGame make_tag() {
  CopGame made;
  Game& game = made.game;
  game.id = "funtag";
  game.name = "Funtronics: Tag";
  game.maker = "Mattel Electronics";
  game.clock_hz = 1'000'000;
  game.cycles = 16;
  game.grids = 4;
  game.share = 6;
  game.width = 480;
  game.height = 540;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{52, 92, 176}, {"TAG", {240, 38}, 24}, kTagScale, kTagPrints});
  };
  add_lamps(game.lights, kTagLamps, kTagScale);
  game.buttons = {
      round_key("Button 1", "1, Pad1 Y", 0, 1, 90.5, 56.2, 58, "1", {226, 190, 52}),
      round_key("Button 2", "2, Pad1 B", 1, 1, 201.5, 56.2, 58, "2", {226, 190, 52}),
      round_key("Button 3", "3, Pad1 A", 2, 1, 312.5, 56.2, 58, "3", {226, 190, 52}),
      round_key("Button 4", "4, Pad1 X", 0, 2, 90.5, 344.8, 58, "4", {226, 190, 52}),
      round_key("Button 5", "5, Pad1 LB", 1, 2, 201.5, 344.8, 58, "5", {226, 190, 52}),
      round_key("Button 6", "6, Pad1 RB", 2, 2, 312.5, 344.8, 58, "6", {226, 190, 52}),
      round_key("Start", "Return, Pad1 Start", 3, 8, 206, 440, 66, "Start", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 4, 0}, {"2", 4, 4}}, 340, 474, 70, 16),
  };
  made.chip = devices::Cop400Model::Cop410;
  made.program = {"cop410l_b_gtj", "34e5f39e32f220007d353c93787c1a6d117592c1"};
  made.wire = wire_tag;
  made.read = read_tag;
  return made;
}

// ---- Invasion From Space ----

constexpr Print kInvasionPrints[] = {
    {P::Box, -1.6, -1, 26.8, 19, {8, 8, 12}},
};
constexpr Lamp kInvasionLamps[] = {
    {0, 0, L::Rocket, -0.35, -0.2, 1.7, 1.4}, {0, 1, L::Rocket, 3.65, -0.2, 1.7, 1.4},
    {0, 2, L::Rocket, 7.65, -0.2, 1.7, 1.4},  {0, 3, L::Rocket, 11.65, -0.2, 1.7, 1.4},
    {0, 4, L::Rocket, 15.65, -0.2, 1.7, 1.4}, {0, 5, L::Rocket, 19.65, -0.2, 1.7, 1.4},
    {1, 0, L::Rocket, -0.35, 1.8, 1.7, 1.4},  {1, 1, L::Rocket, 3.65, 1.8, 1.7, 1.4},
    {1, 2, L::Rocket, 7.65, 1.8, 1.7, 1.4},   {1, 3, L::Rocket, 11.65, 1.8, 1.7, 1.4},
    {1, 4, L::Rocket, 15.65, 1.8, 1.7, 1.4},  {1, 5, L::Rocket, 19.65, 1.8, 1.7, 1.4},
    {2, 0, L::Rocket, -0.35, 3.8, 1.7, 1.4},  {2, 1, L::Rocket, 3.65, 3.8, 1.7, 1.4},
    {2, 2, L::Rocket, 7.65, 3.8, 1.7, 1.4},   {2, 3, L::Rocket, 11.65, 3.8, 1.7, 1.4},
    {2, 4, L::Rocket, 15.65, 3.8, 1.7, 1.4},  {2, 5, L::Rocket, 19.65, 3.8, 1.7, 1.4},
    {3, 0, L::Rocket, -0.35, 5.8, 1.7, 1.4},  {3, 1, L::Rocket, 3.65, 5.8, 1.7, 1.4},
    {3, 2, L::Rocket, 7.65, 5.8, 1.7, 1.4},   {3, 3, L::Rocket, 11.65, 5.8, 1.7, 1.4},
    {3, 4, L::Rocket, 15.65, 5.8, 1.7, 1.4},  {3, 5, L::Rocket, 19.65, 5.8, 1.7, 1.4},
    {4, 0, L::Rocket, -0.35, 7.8, 1.7, 1.4},  {4, 1, L::Rocket, 3.65, 7.8, 1.7, 1.4},
    {4, 2, L::Rocket, 7.65, 7.8, 1.7, 1.4},   {4, 3, L::Rocket, 11.65, 7.8, 1.7, 1.4},
    {4, 4, L::Rocket, 15.65, 7.8, 1.7, 1.4},  {4, 5, L::Rocket, 19.65, 7.8, 1.7, 1.4},
};
constexpr Lamp kInvasionLamps2[] = {
    {5, 0, L::Bunker, 1.6, 11.9, 1.8, 1.2},  {5, 1, L::Bunker, 5.6, 11.9, 1.8, 1.2},
    {5, 2, L::Bunker, 9.6, 11.9, 1.8, 1.2},  {5, 3, L::Bunker, 13.6, 11.9, 1.8, 1.2},
    {5, 4, L::Bunker, 17.6, 11.9, 1.8, 1.2}, {5, 5, L::Bunker, 21.6, 11.9, 1.8, 1.2},
};
constexpr Lamp kInvasionLamps3[] = {
    {6, 6, L::Disc, -1, 0.05, 0.8, 0.8},       {6, 7, L::Disc, -1, 2.05, 0.8, 0.8},
    {6, 8, L::Disc, -1, 4.05, 0.8, 0.8},       {6, 9, L::Disc, -1, 6.05, 0.8, 0.8},
    {6, 10, L::Disc, -1, 8.05, 0.8, 0.8},      {6, 11, L::Disc, -1, 10.05, 0.8, 0.8},
    {6, 12, L::Disc, -1, 12.05, 0.8, 0.8},     {6, 13, L::Disc, -1, 14.05, 0.8, 0.8},
    {7, 6, L::Disc, 1.18, 0.05, 0.8, 0.8},     {7, 7, L::Disc, 1.18, 2.05, 0.8, 0.8},
    {7, 8, L::Disc, 1.18, 4.05, 0.8, 0.8},     {7, 9, L::Disc, 1.18, 6.05, 0.8, 0.8},
    {7, 10, L::Disc, 1.18, 8.05, 0.8, 0.8},    {7, 11, L::Disc, 1.18, 10.05, 0.8, 0.8},
    {7, 12, L::Disc, 1.18, 12.05, 0.8, 0.8},   {7, 13, L::Disc, 1.18, 14.05, 0.8, 0.8},
    {8, 6, L::Disc, 3.36, 0.05, 0.8, 0.8},     {8, 7, L::Disc, 3.36, 2.05, 0.8, 0.8},
    {8, 8, L::Disc, 3.36, 4.05, 0.8, 0.8},     {8, 9, L::Disc, 3.36, 6.05, 0.8, 0.8},
    {8, 10, L::Disc, 3.36, 8.05, 0.8, 0.8},    {8, 11, L::Disc, 3.36, 10.05, 0.8, 0.8},
    {8, 12, L::Disc, 3.36, 12.05, 0.8, 0.8},   {8, 13, L::Disc, 3.36, 14.05, 0.8, 0.8},
    {9, 6, L::Disc, 5.55, 0.05, 0.8, 0.8},     {9, 7, L::Disc, 5.55, 2.05, 0.8, 0.8},
    {9, 8, L::Disc, 5.55, 4.05, 0.8, 0.8},     {9, 9, L::Disc, 5.55, 6.05, 0.8, 0.8},
    {9, 10, L::Disc, 5.55, 8.05, 0.8, 0.8},    {9, 11, L::Disc, 5.55, 10.05, 0.8, 0.8},
    {9, 12, L::Disc, 5.55, 12.05, 0.8, 0.8},   {9, 13, L::Disc, 5.55, 14.05, 0.8, 0.8},
    {10, 6, L::Disc, 7.73, 0.05, 0.8, 0.8},    {10, 7, L::Disc, 7.73, 2.05, 0.8, 0.8},
    {10, 8, L::Disc, 7.73, 4.05, 0.8, 0.8},    {10, 9, L::Disc, 7.73, 6.05, 0.8, 0.8},
    {10, 10, L::Disc, 7.73, 8.05, 0.8, 0.8},   {10, 11, L::Disc, 7.73, 10.05, 0.8, 0.8},
    {10, 12, L::Disc, 7.73, 12.05, 0.8, 0.8},  {10, 13, L::Disc, 7.73, 14.05, 0.8, 0.8},
    {11, 6, L::Disc, 9.91, 0.05, 0.8, 0.8},    {11, 7, L::Disc, 9.91, 2.05, 0.8, 0.8},
    {11, 8, L::Disc, 9.91, 4.05, 0.8, 0.8},    {11, 9, L::Disc, 9.91, 6.05, 0.8, 0.8},
    {11, 10, L::Disc, 9.91, 8.05, 0.8, 0.8},   {11, 11, L::Disc, 9.91, 10.05, 0.8, 0.8},
    {11, 12, L::Disc, 9.91, 12.05, 0.8, 0.8},  {11, 13, L::Disc, 9.91, 14.05, 0.8, 0.8},
    {12, 6, L::Disc, 12.09, 0.05, 0.8, 0.8},   {12, 7, L::Disc, 12.09, 2.05, 0.8, 0.8},
    {12, 8, L::Disc, 12.09, 4.05, 0.8, 0.8},   {12, 9, L::Disc, 12.09, 6.05, 0.8, 0.8},
    {12, 10, L::Disc, 12.09, 8.05, 0.8, 0.8},  {12, 11, L::Disc, 12.09, 10.05, 0.8, 0.8},
    {12, 12, L::Disc, 12.09, 12.05, 0.8, 0.8}, {12, 13, L::Disc, 12.09, 14.05, 0.8, 0.8},
    {13, 6, L::Disc, 14.27, 0.05, 0.8, 0.8},   {13, 7, L::Disc, 14.27, 2.05, 0.8, 0.8},
    {13, 8, L::Disc, 14.27, 4.05, 0.8, 0.8},   {13, 9, L::Disc, 14.27, 6.05, 0.8, 0.8},
    {13, 10, L::Disc, 14.27, 8.05, 0.8, 0.8},  {13, 11, L::Disc, 14.27, 10.05, 0.8, 0.8},
    {13, 12, L::Disc, 14.27, 12.05, 0.8, 0.8}, {13, 13, L::Disc, 14.27, 14.05, 0.8, 0.8},
    {14, 6, L::Disc, 16.45, 0.05, 0.8, 0.8},   {14, 7, L::Disc, 16.45, 2.05, 0.8, 0.8},
    {14, 8, L::Disc, 16.45, 4.05, 0.8, 0.8},   {14, 9, L::Disc, 16.45, 6.05, 0.8, 0.8},
    {14, 10, L::Disc, 16.45, 8.05, 0.8, 0.8},  {14, 11, L::Disc, 16.45, 10.05, 0.8, 0.8},
    {14, 12, L::Disc, 16.45, 12.05, 0.8, 0.8}, {14, 13, L::Disc, 16.45, 14.05, 0.8, 0.8},
    {15, 6, L::Disc, 18.64, 0.05, 0.8, 0.8},   {15, 7, L::Disc, 18.64, 2.05, 0.8, 0.8},
    {15, 8, L::Disc, 18.64, 4.05, 0.8, 0.8},   {15, 9, L::Disc, 18.64, 6.05, 0.8, 0.8},
    {15, 10, L::Disc, 18.64, 8.05, 0.8, 0.8},  {15, 11, L::Disc, 18.64, 10.05, 0.8, 0.8},
    {15, 12, L::Disc, 18.64, 12.05, 0.8, 0.8}, {15, 13, L::Disc, 18.64, 14.05, 0.8, 0.8},
    {16, 6, L::Disc, 20.82, 0.05, 0.8, 0.8},   {16, 7, L::Disc, 20.82, 2.05, 0.8, 0.8},
    {16, 8, L::Disc, 20.82, 4.05, 0.8, 0.8},   {16, 9, L::Disc, 20.82, 6.05, 0.8, 0.8},
    {16, 10, L::Disc, 20.82, 8.05, 0.8, 0.8},  {16, 11, L::Disc, 20.82, 10.05, 0.8, 0.8},
    {16, 12, L::Disc, 20.82, 12.05, 0.8, 0.8}, {16, 13, L::Disc, 20.82, 14.05, 0.8, 0.8},
    {17, 6, L::Disc, 23, 0.05, 0.8, 0.8},      {17, 7, L::Disc, 23, 2.05, 0.8, 0.8},
    {17, 8, L::Disc, 23, 4.05, 0.8, 0.8},      {17, 9, L::Disc, 23, 6.05, 0.8, 0.8},
    {17, 10, L::Disc, 23, 8.05, 0.8, 0.8},     {17, 11, L::Disc, 23, 10.05, 0.8, 0.8},
    {17, 12, L::Disc, 23, 12.05, 0.8, 0.8},    {17, 13, L::Disc, 23, 14.05, 0.8, 0.8},
};
constexpr Lamp kInvasionLamps4[] = {
    {6, 14, L::Gun, -1.35, 15.8, 1.7, 1.3},  {7, 14, L::Gun, 0.83, 15.8, 1.7, 1.3},
    {8, 14, L::Gun, 3.01, 15.8, 1.7, 1.3},   {9, 14, L::Gun, 5.2, 15.8, 1.7, 1.3},
    {10, 14, L::Gun, 7.38, 15.8, 1.7, 1.3},  {11, 14, L::Gun, 9.56, 15.8, 1.7, 1.3},
    {12, 14, L::Gun, 11.74, 15.8, 1.7, 1.3}, {13, 14, L::Gun, 13.92, 15.8, 1.7, 1.3},
    {14, 14, L::Gun, 16.1, 15.8, 1.7, 1.3},  {15, 14, L::Gun, 18.29, 15.8, 1.7, 1.3},
    {16, 14, L::Gun, 20.47, 15.8, 1.7, 1.3}, {17, 14, L::Gun, 22.65, 15.8, 1.7, 1.3},
};
constexpr Scale kInvasionScale{26, 64, 70};

Outputs wire_invasion(const Pins& pins) {
  const std::uint32_t scanned = ((~pins.g & 3u) << 4) | (~pins.d & 0x0Fu);
  const std::uint32_t lit = ~pins.l & 0xFFu;
  // Two of the lines light the lamps on the wand, which moves: they have a grid for each of its places.
  const std::uint32_t wand = ((lit & 0x80) != 0 ? scanned & 0x0F : 0) | ((lit & 0x40) != 0 ? (scanned & 0x1F) << 4 : 0);
  return {scanned | (0x40u << wand_place(pins.position)), (lit & 0x3F) | (wand << 6), low_lines(pins.g >> 2, 0, 2),
          loud(pins.so)};
}
Inputs read_invasion(const Pins& pins, const Lines& lines) {
  const int place = wand_place(pins.position);
  std::uint32_t answer = 0xFF;
  // the contacts under the wand are odd ones and even ones in turn
  if ((pins.g & ((place & 1) != 0 ? 4 : 8)) == 0) {
    answer &= ~(1u << (place >> 1));
  }
  if ((pins.g & 8) == 0 && lines[0] != 0) {
    answer &= ~0x80u;
  }
  Inputs in;
  in.l = static_cast<std::uint8_t>(answer & pins.l);
  return in;
}

CopGame make_invasion() {
  CopGame made;
  Game& game = made.game;
  game.id = "minspace";
  game.name = "Invasion From Space";
  game.maker = "Mego";
  game.clock_hz = 850'000;
  game.cycles = 4;
  game.grids = 18;
  game.share = 8;
  game.width = 744;
  game.height = 640;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{40, 42, 64}, {"INVASION FROM SPACE", {360, 28}, 18}, kInvasionScale, kInvasionPrints});
  };
  add_lamps(game.lights, kInvasionLamps, kInvasionScale);
  add_lamps(game.lights, kInvasionLamps2, kInvasionScale, {60, 240, 80});
  add_lamps(game.lights, kInvasionLamps3, kInvasionScale);
  add_lamps(game.lights, kInvasionLamps4, kInvasionScale, {60, 240, 80});
  game.buttons = {
      key("Left", "Left, Pad1 Left, Pad1 LStickLeft", 1, 1, 60, 562, 110, 52, "<"),
      key("Right", "Right, Pad1 Right, Pad1 LStickRight", 1, 2, 180, 562, 110, 52, ">"),
      key("Fire", "Space, Pad1 A", 0, 1, 540, 562, 120, 52, "Fire", {198, 44, 38}, kWhite),
  };
  made.chip = devices::Cop400Model::Cop420;
  made.program = {"cop421_us4345764", "4e5fd566a5a26c066cc14623a9bd01e109ebf797"};
  made.floating_l = 0xFF;
  made.extra = Extra::Wand;
  made.wire = wire_invasion;
  made.read = read_invasion;
  return made;
}

// ---- Plus One ----

constexpr Print kPlusOnePrints[] = {
    {P::Box, 60, 90, 360, 360, {196, 190, 178}},
    {P::Box, 160, 190, 160, 160, {120, 114, 104}},
    {P::Text, 170, 250, 140, 40, {236, 234, 226}, "+1"},
    {P::Text, 73.6, 27.8, 332.8, 36.4, {40, 40, 44}, "PLUS ONE"},
};
constexpr Scale kPlusOneScale{1, 0, 0};

Outputs wire_plus_one(const Pins& pins) { return {0, 0, 3, loud((pins.d & 1) != 0)}; }
Inputs read_plus_one(const Pins& pins, const Lines& lines) {
  Inputs in;
  in.g = static_cast<std::uint8_t>(~lines[0] & 0x0F);
  in.l = static_cast<std::uint8_t>(~lines[1] & pins.l);
  return in;
}

CopGame make_plus_one() {
  CopGame made;
  Game& game = made.game;
  game.id = "plus1";
  game.name = "Plus One";
  game.maker = "Milton Bradley";
  game.clock_hz = 850'000;
  game.cycles = 16;
  game.grids = 1;
  game.share = 3;
  game.width = 480;
  game.height = 520;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) { draw_face(surface, {{228, 224, 214}, {}, kPlusOneScale, kPlusOnePrints}); };
  game.buttons = {
      key("Red Side", "1, Up, Pad1 B, Pad1 Up", 0, 4, 160, 96, 160, 88, "Red", {198, 44, 38}, kWhite),
      key("Yellow Side", "2, Right, Pad1 Y, Pad1 Right", 1, 8, 326, 190, 88, 160, "Yellow", {226, 190, 52}),
      key("Green Side", "3, Down, Pad1 A, Pad1 Down", 0, 2, 160, 356, 160, 88, "Green", {60, 150, 72}, kWhite),
      key("Blue Side", "4, Left, Pad1 X, Pad1 Left", 1, 1, 66, 190, 88, 160, "Blue", {52, 98, 186}, kWhite),
  };
  made.chip = devices::Cop400Model::Cop410;
  made.program = {"cop410l_b_nne", "8e7284b526dc6b99b9d921c9ad608972a761dc36"};
  made.wire = wire_plus_one;
  made.read = read_plus_one;
  return made;
}

// ---- Lightfight ----

constexpr Print kLightfightPrints[] = {
    {P::Box, 9.7, 9.7, 5.6, 5.6, {12, 12, 14}},
    {P::Text, 4.95, 5.2, 4.4, 0.42, {12, 12, 14}, "LIGHTFIGHT"},
    {P::Text, 15.5, 16, 4.6, 0.5, {12, 12, 14}, "6 LIGHTFIGHT"},
    {P::Text, 15.5, 16.7, 4.6, 0.5, {12, 12, 14}, "7 NIGHTFIGHT"},
    {P::Text, 15.5, 17.4, 4.6, 0.5, {12, 12, 14}, "8 RITESITE"},
    {P::Text, 15.5, 18.1, 4.6, 0.5, {12, 12, 14}, "9 QUITEBRITE"},
    {P::Text, 15.5, 18.8, 4.6, 0.5, {12, 12, 14}, "10 RIGHTLIGHT"},
};
constexpr Lamp kLightfightLamps[] = {
    {4, 4, L::Disc, 10, 10, 1, 1, " "}, {4, 3, L::Disc, 10, 11, 1, 1, " "}, {4, 2, L::Disc, 10, 12, 1, 1, " "},
    {4, 1, L::Disc, 10, 13, 1, 1, " "}, {4, 0, L::Disc, 10, 14, 1, 1, " "}, {3, 4, L::Disc, 11, 10, 1, 1, " "},
    {3, 3, L::Disc, 11, 11, 1, 1, " "}, {3, 2, L::Disc, 11, 12, 1, 1, " "}, {3, 1, L::Disc, 11, 13, 1, 1, " "},
    {3, 0, L::Disc, 11, 14, 1, 1, " "}, {2, 4, L::Disc, 12, 10, 1, 1, " "}, {2, 3, L::Disc, 12, 11, 1, 1, " "},
    {2, 2, L::Disc, 12, 12, 1, 1, " "}, {2, 1, L::Disc, 12, 13, 1, 1, " "}, {2, 0, L::Disc, 12, 14, 1, 1, " "},
    {1, 4, L::Disc, 13, 10, 1, 1, " "}, {1, 3, L::Disc, 13, 11, 1, 1, " "}, {1, 2, L::Disc, 13, 12, 1, 1, " "},
    {1, 1, L::Disc, 13, 13, 1, 1, " "}, {1, 0, L::Disc, 13, 14, 1, 1, " "}, {0, 4, L::Disc, 14, 10, 1, 1, " "},
    {0, 3, L::Disc, 14, 11, 1, 1, " "}, {0, 2, L::Disc, 14, 12, 1, 1, " "}, {0, 1, L::Disc, 14, 13, 1, 1, " "},
    {0, 0, L::Disc, 14, 14, 1, 1, " "},
};
constexpr Scale kLightfightScale{42, -164.94, -171.94};

Outputs wire_lightfight(const Pins& pins) {
  const std::uint32_t scan = (pins.so ? 1u : 0u) | (pins.d << 1);
  return {~scan & 0x1F, pins.l & 0x1Fu, ~scan & 0x1F, loud(pins.sk)};
}
Inputs read_lightfight(const Pins& pins, const Lines& lines) {
  Inputs in;
  const std::uint32_t scan = (pins.so ? 1u : 0u) | (pins.d << 1);
  in.g = static_cast<std::uint8_t>(~down(lines, scan, 0, 5) & 0x0F);
  return in;
}

CopGame make_lightfight() {
  CopGame made;
  Game& game = made.game;
  game.id = "lightfgt";
  game.name = "Lightfight";
  game.maker = "Milton Bradley";
  game.clock_hz = 950'000;
  game.cycles = 16;
  game.grids = 5;
  game.share = 7;
  game.width = 720;
  game.height = 720;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) { draw_face(surface, {{52, 160, 214}, {}, kLightfightScale, kLightfightPrints}); };
  add_lamps(game.lights, kLightfightLamps, kLightfightScale);
  game.buttons = {
      key("P1 Button 1", "1, Pad1 Left", 0, 2, 45.06, 248.06, 189, 36.12, "1"),
      key("P1 Button 6", "6, Pad1 X", 0, 1, 258, 474.86, 36.12, 189, "6", {226, 190, 52}),
      key("P2 Button 5", "P, Pad2 LB", 0, 4, 481.86, 248.06, 189, 36.12, "5"),
      key("P2 Button 10", "T, Pad2 RB", 0, 8, 258, 38.06, 36.12, 189, "10", {226, 190, 52}),
      key("P1 Button 2", "2, Pad1 Up", 1, 2, 45.06, 290.06, 189, 36.12, "2"),
      key("P1 Button 7", "7, Pad1 Y", 1, 1, 300, 474.86, 36.12, 189, "7", {226, 190, 52}),
      key("P2 Button 4", "O, Pad2 Right", 1, 4, 481.86, 290.06, 189, 36.12, "4"),
      key("P2 Button 9", "R, Pad2 B", 1, 8, 300, 38.06, 36.12, 189, "9", {226, 190, 52}),
      key("P1 Button 3", "3, Pad1 Down", 2, 2, 45.06, 332.06, 189, 36.12, "3"),
      key("P1 Button 8", "8, Pad1 A", 2, 1, 342, 474.86, 36.12, 189, "8", {226, 190, 52}),
      key("P2 Button 3", "I, Pad2 Down", 2, 4, 481.86, 332.06, 189, 36.12, "3"),
      key("P2 Button 8", "E, Pad2 A", 2, 8, 342, 38.06, 36.12, 189, "8", {226, 190, 52}),
      key("P1 Button 4", "4, Pad1 Right", 3, 2, 45.06, 374.06, 189, 36.12, "4"),
      key("P1 Button 9", "9, Pad1 B", 3, 1, 384, 474.86, 36.12, 189, "9", {226, 190, 52}),
      key("P2 Button 2", "U, Pad2 Up", 3, 4, 481.86, 374.06, 189, 36.12, "2"),
      key("P2 Button 7", "W, Pad2 Y", 3, 8, 384, 38.06, 36.12, 189, "7", {226, 190, 52}),
      key("P1 Button 5", "5, Pad1 LB", 4, 2, 45.06, 416.06, 189, 36.12, "5"),
      key("P1 Button 10", "0, Pad1 RB", 4, 1, 426, 474.86, 36.12, 189, "10", {226, 190, 52}),
      key("P2 Button 1", "Y, Pad2 Left", 4, 4, 481.86, 416.06, 189, 36.12, "1"),
      key("P2 Button 6", "Q, Pad2 X", 4, 8, 426, 38.06, 36.12, 189, "6", {226, 190, 52}),
  };
  made.chip = devices::Cop400Model::Cop420;
  made.program = {"cop421l-hla_n", "2328cbb195faf93c575f3afa3a1fe0079180edd7"};
  made.wire = wire_lightfight;
  made.read = read_lightfight;
  return made;
}

// ---- Electronic Battleship ----

constexpr Print kBattleshipPrints[] = {
    {P::Text, 180, 202, 140, 14, {180, 180, 184}, "PLAYER 1"},
    {P::Text, 600, 202, 140, 14, {180, 180, 184}, "PLAYER 2"},
    {P::Box, 424, 16, 2, 200, {18, 18, 20}},
};
constexpr Lamp kBattleshipLamps[] = {
    {0, 0, L::Disc, 216, 14, 36, 36},
    {0, 0, L::Disc, 636, 14, 36, 36},
};
constexpr Scale kBattleshipScale{1, 0, 0};

Outputs wire_battleship(const Pins& pins) {
  constexpr std::uint32_t kPlayers = 0x0F;
  constexpr int kLoudest = 7; // three resistors on G
  const int level = (pins.g & 8) != 0 ? (pins.g & 7) * handhelds::Game::kSpeakerFull / kLoudest : 0;
  return {1, pins.so ? 1u : 0u, ~pins.d & kPlayers, level};
}
Inputs read_battleship(const Pins& pins, const Lines& lines) {
  Inputs in;
  const std::uint32_t answer = ~down(lines, pins.d, 0, 4);
  in.l = static_cast<std::uint8_t>(answer & 0xFF);
  in.in = static_cast<std::uint8_t>((answer >> 8) & 0x0F);
  in.si = lines[4] == 0;
  return in;
}

CopGame make_battleship() {
  CopGame made;
  Game& game = made.game;
  game.id = "bshipg";
  game.name = "Electronic Battleship";
  game.maker = "Milton Bradley";
  game.clock_hz = 800'000;
  game.cycles = 4;
  game.grids = 1;
  game.share = 1;
  game.width = 850;
  game.height = 230;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) { draw_face(surface, {{44, 48, 56}, {}, kBattleshipScale, kBattleshipPrints}); };
  add_lamps(game.lights, kBattleshipLamps, kBattleshipScale);
  game.buttons = {
      key("P1 A", "A", 0, 2, 86, 128, 30, 56, "A", {52, 98, 186}, kWhite),
      key("P1 1", "1", 1, 2, 86, 60, 30, 56, "1", {226, 190, 52}),
      key("P1 B", "B", 0, 4, 119, 128, 30, 56, "B", {52, 98, 186}, kWhite),
      key("P1 2", "2", 1, 4, 119, 60, 30, 56, "2", {226, 190, 52}),
      key("P1 C", "C", 0, 8, 152, 128, 30, 56, "C", {52, 98, 186}, kWhite),
      key("P1 3", "3", 1, 8, 152, 60, 30, 56, "3", {226, 190, 52}),
      key("P1 D", "D", 0, 16, 185, 128, 30, 56, "D", {52, 98, 186}, kWhite),
      key("P1 4", "4", 1, 16, 185, 60, 30, 56, "4", {226, 190, 52}),
      key("P1 E", "E", 0, 32, 218, 128, 30, 56, "E", {52, 98, 186}, kWhite),
      key("P1 5", "5", 1, 32, 218, 60, 30, 56, "5", {226, 190, 52}),
      key("P1 F", "F", 0, 64, 251, 128, 30, 56, "F", {52, 98, 186}, kWhite),
      key("P1 6", "6", 1, 64, 251, 60, 30, 56, "6", {226, 190, 52}),
      key("P1 G", "G", 0, 128, 284, 128, 30, 56, "G", {52, 98, 186}, kWhite),
      key("P1 7", "7", 1, 128, 284, 60, 30, 56, "7", {226, 190, 52}),
      key("P1 H", "H", 0, 256, 317, 128, 30, 56, "H", {52, 98, 186}, kWhite),
      key("P1 8", "8", 1, 256, 317, 60, 30, 56, "8", {226, 190, 52}),
      key("P1 I", "I", 0, 512, 350, 128, 30, 56, "I", {52, 98, 186}, kWhite),
      key("P1 9", "9", 1, 512, 350, 60, 30, 56, "9", {226, 190, 52}),
      key("P1 J", "J", 0, 1024, 383, 128, 30, 56, "J", {52, 98, 186}, kWhite),
      key("P1 10", "0", 1, 1024, 383, 60, 30, 56, "10", {226, 190, 52}),
      key("P1 Clear Last Entry", "Backspace, Pad1 X", 0, 1, 53, 128, 30, 56, "CLE", {52, 98, 186}, kWhite),
      key("P1 Clear Memory", "Insert, Pad1 Y", 1, 1, 53, 60, 30, 56, "CM", {226, 190, 52}),
      key("P1 Fire", "Space, Pad1 A", 1, 2048, 16, 60, 34, 56, "Fire", {198, 44, 38}, kWhite),
      key("P2 A", "K", 2, 2, 506, 128, 30, 56, "A", {52, 98, 186}, kWhite),
      key("P2 1", "Keypad 1", 3, 2, 506, 60, 30, 56, "1", {226, 190, 52}),
      key("P2 B", "L", 2, 4, 539, 128, 30, 56, "B", {52, 98, 186}, kWhite),
      key("P2 2", "Keypad 2", 3, 4, 539, 60, 30, 56, "2", {226, 190, 52}),
      key("P2 C", "M", 2, 8, 572, 128, 30, 56, "C", {52, 98, 186}, kWhite),
      key("P2 3", "Keypad 3", 3, 8, 572, 60, 30, 56, "3", {226, 190, 52}),
      key("P2 D", "N", 2, 16, 605, 128, 30, 56, "D", {52, 98, 186}, kWhite),
      key("P2 4", "Keypad 4", 3, 16, 605, 60, 30, 56, "4", {226, 190, 52}),
      key("P2 E", "O", 2, 32, 638, 128, 30, 56, "E", {52, 98, 186}, kWhite),
      key("P2 5", "Keypad 5", 3, 32, 638, 60, 30, 56, "5", {226, 190, 52}),
      key("P2 F", "P", 2, 64, 671, 128, 30, 56, "F", {52, 98, 186}, kWhite),
      key("P2 6", "Keypad 6", 3, 64, 671, 60, 30, 56, "6", {226, 190, 52}),
      key("P2 G", "Q", 2, 128, 704, 128, 30, 56, "G", {52, 98, 186}, kWhite),
      key("P2 7", "Keypad 7", 3, 128, 704, 60, 30, 56, "7", {226, 190, 52}),
      key("P2 H", "R", 2, 256, 737, 128, 30, 56, "H", {52, 98, 186}, kWhite),
      key("P2 8", "Keypad 8", 3, 256, 737, 60, 30, 56, "8", {226, 190, 52}),
      key("P2 I", "S", 2, 512, 770, 128, 30, 56, "I", {52, 98, 186}, kWhite),
      key("P2 9", "Keypad 9", 3, 512, 770, 60, 30, 56, "9", {226, 190, 52}),
      key("P2 J", "T", 2, 1024, 803, 128, 30, 56, "J", {52, 98, 186}, kWhite),
      key("P2 10", "Keypad 0", 3, 1024, 803, 60, 30, 56, "10", {226, 190, 52}),
      key("P2 Clear Last Entry", "Delete, Pad2 X", 2, 1, 473, 128, 30, 56, "CLE", {52, 98, 186}, kWhite),
      key("P2 Clear Memory", "Home, Pad2 Y", 3, 1, 473, 60, 30, 56, "CM", {226, 190, 52}),
      key("P2 Fire", "Return, Pad2 A", 3, 2048, 436, 60, 34, 56, "Fire", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Load/Go Switch", "F1, Pad1 Back", "Load/Go", {{"Load", 4, 0}, {"Go", 4, 1}}, 386, 34, 76, 16),
  };
  made.chip = devices::Cop400Model::Cop420;
  made.program = {"cop420-jwe_n", "34931463b806b48dce4f8ae2361512510bae0ebf"};
  made.wire = wire_battleship;
  made.read = read_battleship;
  return made;
}

// ---- My Little Computer ----

constexpr Print kLittleComputerPrints[] = {
    {P::Box, -1.4, -1.8, 24.8, 20, {244, 242, 232}},
};
constexpr Lamp kLittleComputerLamps[] = {
    {0, 3, L::Disc, 0, 0, 1.3, 1.3},   {1, 3, L::Disc, 7, 0, 1.3, 1.3},   {2, 3, L::Disc, 14, 0, 1.3, 1.3},
    {3, 3, L::Disc, 21, 0, 1.3, 1.3},  {0, 2, L::Disc, 0, 5, 1.3, 1.3},   {1, 2, L::Disc, 7, 5, 1.3, 1.3},
    {2, 2, L::Disc, 14, 5, 1.3, 1.3},  {3, 2, L::Disc, 21, 5, 1.3, 1.3},  {0, 1, L::Disc, 0, 10, 1.3, 1.3},
    {1, 1, L::Disc, 7, 10, 1.3, 1.3},  {2, 1, L::Disc, 14, 10, 1.3, 1.3}, {3, 1, L::Disc, 21, 10, 1.3, 1.3},
    {0, 0, L::Disc, 0, 15, 1.3, 1.3},  {1, 0, L::Disc, 7, 15, 1.3, 1.3},  {2, 0, L::Disc, 14, 15, 1.3, 1.3},
    {3, 0, L::Disc, 21, 15, 1.3, 1.3},
};
constexpr Scale kLittleComputerScale{15, 42, 84};

Outputs wire_little_computer(const Pins& pins) {
  return {static_cast<std::uint32_t>(pins.l >> 4), ~pins.d & 0x0Fu, low_lines(pins.l, 0, 3), loud(pins.so)};
}
Inputs read_little_computer(const Pins& pins, const Lines& lines) {
  Inputs in;
  in.g = static_cast<std::uint8_t>(~down(lines, pins.l, 0, 3) & 0x0F);
  return in;
}

CopGame make_little_computer() {
  CopGame made;
  Game& game = made.game;
  game.id = "lilcomp";
  game.name = "My Little Computer";
  game.maker = "Texas Instruments";
  game.clock_hz = 800'000;
  game.cycles = 16;
  game.grids = 4;
  game.share = 6;
  game.width = 700;
  game.height = 430;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{232, 226, 206}, {}, kLittleComputerScale, kLittleComputerPrints});
  };
  add_lamps(game.lights, kLittleComputerLamps, kLittleComputerScale);
  game.buttons = {
      key("Up", "Up, Pad1 Up, Pad1 LStickUp", 0, 4, 520, 226, 70, 44, "^"),
      key("Down", "Down, Pad1 Down, Pad1 LStickDown", 0, 1, 520, 326, 70, 44, "V"),
      key("Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 8, 446, 276, 70, 44, "<"),
      key("Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 2, 594, 276, 70, 44, ">"),
      key("Go", "Return, Pad1 Start, Space, Pad1 A", 1, 2, 520, 276, 70, 44, "Go", {60, 150, 72}, kWhite),
      key("Code 1", "1, Keypad 1, Pad1 X", 2, 1, 430, 150, 44, 44, "1", {226, 190, 52}),
      key("Code 2", "2, Keypad 2, Pad1 Y", 2, 8, 480, 150, 44, 44, "2", {226, 190, 52}),
      key("Code 3", "3, Keypad 3, Pad1 B", 2, 4, 530, 150, 44, 44, "3", {226, 190, 52}),
      key("Code 4", "4, Keypad 4, Pad1 LB", 2, 2, 580, 150, 44, 44, "4", {226, 190, 52}),
      key("Code 5", "5, Keypad 5, Pad1 RB", 1, 4, 630, 150, 44, 44, "5", {226, 190, 52}),
      with_power(key("On", "O, Pad1 LStick", 5, 1, 446, 60, 100, 44, "On", {60, 150, 72}, kWhite), Button::Power::On),
      key("Off", "Delete, Pad1 RStick", 1, 1, 564, 60, 100, 44, "Off", {198, 44, 38}, kWhite),
  };
  made.chip = devices::Cop400Model::Cop444;
  made.program = {"cop444l_1066666", "2c38c2f0bd4222166298a50dec88339b06362005"};
  made.extra = Extra::PowerOff;
  made.wire = wire_little_computer;
  made.read = read_little_computer;
  return made;
}

} // namespace

std::vector<const CopGame*> toy_games() {
  static const CopGame kEinstein = make_einstein();
  static const CopGame kChicken = make_chicken();
  static const CopGame kJacks = make_jacks();
  static const CopGame kRedLight = make_red_light();
  static const CopGame kTag = make_tag();
  static const CopGame kInvasion = make_invasion();
  static const CopGame kPlusOne = make_plus_one();
  static const CopGame kLightfight = make_lightfight();
  static const CopGame kBattleship = make_battleship();
  static const CopGame kLittleComputer = make_little_computer();
  return {&kEinstein, &kChicken, &kJacks,      &kRedLight,   &kTag,
          &kInvasion, &kPlusOne, &kLightfight, &kBattleship, &kLittleComputer};
}

} // namespace vitrine::cores::cop400
