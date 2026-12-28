// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_pic16.cpp (how the lights, buttons and loudspeakers are wired;
// BSD-3-Clause) and MAME @ db241df3f0 src/mame/layout/{flash, leboom, maniac, matchme, melodym, touchme}.lay (where the
// lights and the print lie; CC0-1.0) Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables
// for Vitrine's own machine, with the buttons laid out anew.

// Toys.

#include "cores/handhelds/faces.h"
#include "cores/handhelds/shapes.h"
#include "cores/pic165x/games.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::pic165x {
namespace {

using namespace handhelds;
using Outputs = Game::Outputs;
using P = Print::Shape;
using L = Lamp::Shape;

[[nodiscard]] Button with_power(Button button, Button::Power power) {
  button.power = power;
  return button;
}

// ---- Touch Me ----

constexpr Print kTouchMePrints[] = {
    {P::Box, 5, 5.45, 2.3, 1.8, {24, 24, 28}},
    {P::Box, 1.7, 9.7, 8.9, 8.9, {0, 0, 0}},
    {P::Box, 2, 10, 4, 4, {51, 64, 230}},
    {P::Box, 6.3, 10, 4, 4, {230, 230, 51}},
    {P::Box, 2, 14.3, 4, 4, {230, 26, 38}},
    {P::Box, 6.3, 14.3, 4, 4, {51, 230, 76}},
    {P::Box, 1.5, 9.3, 1.55, 1.55, {178, 184, 191}},
    {P::Disc, 1.7, 9.7, 2.6, 2.6, {0, 0, 0}},
    {P::Disc, 2, 10, 2, 2, {51, 64, 230}},
    {P::Disc, 2, 10, 2, 2, {51, 64, 230}},
    {P::Disc, 2, 10, 2, 2, {51, 64, 230}},
    {P::Disc, 2, 10.1, 2, 2, {51, 64, 230}},
    {P::Disc, 2.1, 10, 2, 2, {51, 64, 230}},
    {P::Disc, 2.1, 10.1, 2, 2, {51, 64, 230}},
    {P::Disc, 2, 10.2, 2, 2, {51, 64, 230}},
    {P::Disc, 2.2, 10, 2, 2, {51, 64, 230}},
    {P::Disc, 2.2, 10.2, 2, 2, {51, 64, 230}},
    {P::Disc, 2, 10.3, 2, 2, {51, 64, 230}},
    {P::Disc, 2.3, 10, 2, 2, {51, 64, 230}},
    {P::Disc, 2.3, 10.3, 2, 2, {51, 64, 230}},
    {P::Disc, 2, 10.4, 2, 2, {51, 64, 230}},
    {P::Disc, 2.4, 10, 2, 2, {51, 64, 230}},
    {P::Disc, 2.4, 10.4, 2, 2, {51, 64, 230}},
    {P::Disc, 2, 10.5, 2, 2, {51, 64, 230}},
    {P::Disc, 2.5, 10, 2, 2, {51, 64, 230}},
    {P::Disc, 2.5, 10.5, 2, 2, {51, 64, 230}},
    {P::Disc, 2, 10.6, 2, 2, {51, 64, 230}},
    {P::Disc, 2.6, 10, 2, 2, {51, 64, 230}},
    {P::Disc, 2.6, 10.6, 2, 2, {51, 64, 230}},
    {P::Disc, 2, 10.7, 2, 2, {51, 64, 230}},
    {P::Disc, 2.7, 10, 2, 2, {51, 64, 230}},
    {P::Disc, 2.7, 10.7, 2, 2, {51, 64, 230}},
    {P::Disc, 2, 10.8, 2, 2, {51, 64, 230}},
    {P::Disc, 2.8, 10, 2, 2, {51, 64, 230}},
    {P::Disc, 2.8, 10.8, 2, 2, {51, 64, 230}},
    {P::Disc, 2, 10.9, 2, 2, {51, 64, 230}},
    {P::Disc, 2.9, 10, 2, 2, {51, 64, 230}},
    {P::Disc, 2.9, 10.9, 2, 2, {51, 64, 230}},
    {P::Box, 9.25, 9.3, 1.55, 1.55, {178, 184, 191}},
    {P::Disc, 8, 9.7, 2.6, 2.6, {0, 0, 0}},
    {P::Disc, 8.31, 10, 2, 2, {230, 230, 51}},
    {P::Disc, 8.31, 10, 2, 2, {230, 230, 51}},
    {P::Disc, 8.31, 10, 2, 2, {230, 230, 51}},
    {P::Disc, 8.31, 10.1, 2, 2, {230, 230, 51}},
    {P::Disc, 8.21, 10, 2, 2, {230, 230, 51}},
    {P::Disc, 8.21, 10.1, 2, 2, {230, 230, 51}},
    {P::Disc, 8.31, 10.2, 2, 2, {230, 230, 51}},
    {P::Disc, 8.11, 10, 2, 2, {230, 230, 51}},
    {P::Disc, 8.11, 10.2, 2, 2, {230, 230, 51}},
    {P::Disc, 8.31, 10.3, 2, 2, {230, 230, 51}},
    {P::Disc, 8.01, 10, 2, 2, {230, 230, 51}},
    {P::Disc, 8.01, 10.3, 2, 2, {230, 230, 51}},
    {P::Disc, 8.31, 10.4, 2, 2, {230, 230, 51}},
    {P::Disc, 7.91, 10, 2, 2, {230, 230, 51}},
    {P::Disc, 7.91, 10.4, 2, 2, {230, 230, 51}},
    {P::Disc, 8.31, 10.5, 2, 2, {230, 230, 51}},
    {P::Disc, 7.81, 10, 2, 2, {230, 230, 51}},
    {P::Disc, 7.81, 10.5, 2, 2, {230, 230, 51}},
    {P::Disc, 8.31, 10.6, 2, 2, {230, 230, 51}},
    {P::Disc, 7.71, 10, 2, 2, {230, 230, 51}},
    {P::Disc, 7.71, 10.6, 2, 2, {230, 230, 51}},
    {P::Disc, 8.31, 10.7, 2, 2, {230, 230, 51}},
    {P::Disc, 7.61, 10, 2, 2, {230, 230, 51}},
    {P::Disc, 7.61, 10.7, 2, 2, {230, 230, 51}},
    {P::Disc, 8.31, 10.8, 2, 2, {230, 230, 51}},
    {P::Disc, 7.51, 10, 2, 2, {230, 230, 51}},
    {P::Disc, 7.51, 10.8, 2, 2, {230, 230, 51}},
    {P::Disc, 8.31, 10.9, 2, 2, {230, 230, 51}},
    {P::Disc, 7.41, 10, 2, 2, {230, 230, 51}},
    {P::Disc, 7.41, 10.9, 2, 2, {230, 230, 51}},
    {P::Box, 1.5, 17.25, 1.55, 1.55, {178, 184, 191}},
    {P::Disc, 1.7, 16, 2.6, 2.6, {0, 0, 0}},
    {P::Disc, 2, 16.31, 2, 2, {230, 26, 38}},
    {P::Disc, 2, 16.31, 2, 2, {230, 26, 38}},
    {P::Disc, 2, 16.31, 2, 2, {230, 26, 38}},
    {P::Disc, 2, 16.21, 2, 2, {230, 26, 38}},
    {P::Disc, 2.1, 16.31, 2, 2, {230, 26, 38}},
    {P::Disc, 2.1, 16.21, 2, 2, {230, 26, 38}},
    {P::Disc, 2, 16.11, 2, 2, {230, 26, 38}},
    {P::Disc, 2.2, 16.31, 2, 2, {230, 26, 38}},
    {P::Disc, 2.2, 16.11, 2, 2, {230, 26, 38}},
    {P::Disc, 2, 16.01, 2, 2, {230, 26, 38}},
    {P::Disc, 2.3, 16.31, 2, 2, {230, 26, 38}},
    {P::Disc, 2.3, 16.01, 2, 2, {230, 26, 38}},
    {P::Disc, 2, 15.91, 2, 2, {230, 26, 38}},
    {P::Disc, 2.4, 16.31, 2, 2, {230, 26, 38}},
    {P::Disc, 2.4, 15.91, 2, 2, {230, 26, 38}},
    {P::Disc, 2, 15.81, 2, 2, {230, 26, 38}},
    {P::Disc, 2.5, 16.31, 2, 2, {230, 26, 38}},
    {P::Disc, 2.5, 15.81, 2, 2, {230, 26, 38}},
    {P::Disc, 2, 15.71, 2, 2, {230, 26, 38}},
    {P::Disc, 2.6, 16.31, 2, 2, {230, 26, 38}},
    {P::Disc, 2.6, 15.71, 2, 2, {230, 26, 38}},
    {P::Disc, 2, 15.61, 2, 2, {230, 26, 38}},
    {P::Disc, 2.7, 16.31, 2, 2, {230, 26, 38}},
    {P::Disc, 2.7, 15.61, 2, 2, {230, 26, 38}},
    {P::Disc, 2, 15.51, 2, 2, {230, 26, 38}},
    {P::Disc, 2.8, 16.31, 2, 2, {230, 26, 38}},
    {P::Disc, 2.8, 15.51, 2, 2, {230, 26, 38}},
    {P::Disc, 2, 15.41, 2, 2, {230, 26, 38}},
    {P::Disc, 2.9, 16.31, 2, 2, {230, 26, 38}},
    {P::Disc, 2.9, 15.41, 2, 2, {230, 26, 38}},
    {P::Box, 9.25, 17.25, 1.55, 1.55, {178, 184, 191}},
    {P::Disc, 8, 16, 2.6, 2.6, {0, 0, 0}},
    {P::Disc, 8.31, 16.31, 2, 2, {51, 230, 76}},
    {P::Disc, 8.31, 16.31, 2, 2, {51, 230, 76}},
    {P::Disc, 8.31, 16.31, 2, 2, {51, 230, 76}},
    {P::Disc, 8.31, 16.21, 2, 2, {51, 230, 76}},
    {P::Disc, 8.21, 16.31, 2, 2, {51, 230, 76}},
    {P::Disc, 8.21, 16.21, 2, 2, {51, 230, 76}},
    {P::Disc, 8.31, 16.11, 2, 2, {51, 230, 76}},
    {P::Disc, 8.11, 16.31, 2, 2, {51, 230, 76}},
    {P::Disc, 8.11, 16.11, 2, 2, {51, 230, 76}},
    {P::Disc, 8.31, 16.01, 2, 2, {51, 230, 76}},
    {P::Disc, 8.01, 16.31, 2, 2, {51, 230, 76}},
    {P::Disc, 8.01, 16.01, 2, 2, {51, 230, 76}},
    {P::Disc, 8.31, 15.91, 2, 2, {51, 230, 76}},
    {P::Disc, 7.91, 16.31, 2, 2, {51, 230, 76}},
    {P::Disc, 7.91, 15.91, 2, 2, {51, 230, 76}},
    {P::Disc, 8.31, 15.81, 2, 2, {51, 230, 76}},
    {P::Disc, 7.81, 16.31, 2, 2, {51, 230, 76}},
    {P::Disc, 7.81, 15.81, 2, 2, {51, 230, 76}},
    {P::Disc, 8.31, 15.71, 2, 2, {51, 230, 76}},
    {P::Disc, 7.71, 16.31, 2, 2, {51, 230, 76}},
    {P::Disc, 7.71, 15.71, 2, 2, {51, 230, 76}},
    {P::Disc, 8.31, 15.61, 2, 2, {51, 230, 76}},
    {P::Disc, 7.61, 16.31, 2, 2, {51, 230, 76}},
    {P::Disc, 7.61, 15.61, 2, 2, {51, 230, 76}},
    {P::Disc, 8.31, 15.51, 2, 2, {51, 230, 76}},
    {P::Disc, 7.51, 16.31, 2, 2, {51, 230, 76}},
    {P::Disc, 7.51, 15.51, 2, 2, {51, 230, 76}},
    {P::Disc, 8.31, 15.41, 2, 2, {51, 230, 76}},
    {P::Disc, 7.41, 16.31, 2, 2, {51, 230, 76}},
    {P::Disc, 7.41, 15.41, 2, 2, {51, 230, 76}},
    {P::Box, 4.15, 12.65, 1.6, 1.1, {0, 0, 0}},
    {P::Box, 6.55, 12.65, 1.6, 1.1, {0, 0, 0}},
    {P::Box, 4.15, 14.55, 1.6, 1.1, {0, 0, 0}},
    {P::Box, 6.55, 14.55, 1.6, 1.1, {0, 0, 0}},
    {P::Box, 4.2, 12.7, 1.5, 1, {51, 64, 230}},
    {P::Box, 6.6, 12.7, 1.5, 1, {230, 230, 51}},
    {P::Box, 4.2, 14.6, 1.5, 1, {230, 26, 38}},
    {P::Box, 6.6, 14.6, 1.5, 1, {51, 230, 76}},
    {P::Text, 1.8, 7.8, 1.5, 0.5, {5, 5, 5}, "START"},
    {P::Text, 4.2, 7.8, 1.5, 0.5, {5, 5, 5}, "LAST"},
    {P::Text, 6.6, 7.8, 1.5, 0.5, {5, 5, 5}, "HIGH"},
    {P::Text, 9, 7.8, 1.5, 0.5, {5, 5, 5}, "SKILL"},
    {P::Box, 1.75, 8.35, 1.6, 1.1, {0, 0, 0}},
    {P::Box, 4.15, 8.35, 1.6, 1.1, {0, 0, 0}},
    {P::Box, 6.55, 8.35, 1.6, 1.1, {0, 0, 0}},
    {P::Box, 8.95, 8.35, 1.6, 1.1, {0, 0, 0}},
    {P::Box, 1.8, 8.4, 1.5, 1, {230, 26, 38}},
    {P::Box, 4.2, 8.4, 1.5, 1, {230, 102, 38}},
    {P::Box, 6.6, 8.4, 1.5, 1, {230, 153, 51}},
    {P::Box, 9, 8.4, 1.5, 1, {230, 230, 51}},
};
constexpr Lamp kTouchMeLamps[] = {
    {0, 0, L::Digit, 5.15, 5.6, 1, 1.5}, {1, 0, L::Digit, 6.15, 5.6, 1, 1.5}, {3, 8, L::Disc, 2.4, 10.4, 1, 1},
    {4, 8, L::Disc, 8.9, 10.4, 1, 1},    {5, 8, L::Disc, 2.4, 16.9, 1, 1},    {6, 8, L::Disc, 8.9, 16.9, 1, 1},
};
constexpr Scale kTouchMeScale{42, -38.8, -190};

Outputs wire_touch_me(const Pins& pins) {
  return {~pins.b & 0x7Bu, (pins.c & 0x7Fu) | 0x100, 0, loud((pins.b & 0x80) != 0) - loud((pins.c & 0x80) != 0)};
}
std::uint32_t read_touch_me(Port port, const Pins& pins, const Lines& lines) {
  return port == Port::A ? closed_on(lines, ~std::uint32_t{pins.b}, 3) : 0;
}

PicGame make_touch_me() {
  PicGame made;
  Game& game = made.game;
  game.id = "touchme";
  game.name = "Touch Me";
  game.maker = "Atari";
  game.clock_hz = 250'000;
  game.cycles = 4;
  game.grids = 7;
  game.share = 9;
  game.width = 440;
  game.height = 690;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) { draw_face(surface, {{176, 180, 188}, {}, kTouchMeScale, kTouchMePrints}); };
  add_lamps(game.lights, kTouchMeLamps, kTouchMeScale);
  game.buttons = {
      bare("Blue Button", "1, Left, Pad1 X, Pad1 Left", 1, 1, 45.2, 230, 168, 168),
      bare("Yellow Button", "2, Up, Pad1 Y, Pad1 Up", 1, 2, 225.8, 230, 168, 168),
      bare("Red Button", "3, Down, Pad1 A, Pad1 Down", 1, 4, 45.2, 410.6, 168, 168),
      bare("Green Button", "4, Right, Pad1 B, Pad1 Right", 1, 8, 225.8, 410.6, 168, 168),
      bare("Start", "Return, Pad1 Start", 0, 1, 36.8, 162.8, 63, 42),
      bare("Last", "L, Pad1 LB", 0, 2, 137.6, 162.8, 63, 42),
      bare("High", "H, Pad1 RB", 0, 4, 238.4, 162.8, 63, 42),
      bare("Skill", "G, Pad1 LT", 0, 8, 339.2, 162.8, 63, 42),
  };
  game.switches = {
      slide("Game Select", "M, Pad1 Back", "Game", {{"1", 2, 1}, {"2", 2, 2}, {"3", 2, 4}}, 170, 656, 100, 16,
            {14, 14, 16}),
  };
  made.chip = devices::Pic165xModel::Pic1655;
  made.label = "pic_1655a-053";
  made.sha1 = "53ffe111d43db1c110847590350ef62f02ed5e0e";
  made.counts = Counts::Cycles;
  made.wire = wire_touch_me;
  made.read = read_touch_me;
  return made;
}

// ---- Maniac ----

constexpr Print kManiacPrints[] = {
    {P::Box, 19, 19.5, 22, 16, {24, 24, 28}},
};
constexpr Lamp kManiacLamps[] = {
    {0, 0, L::Digit, 20, 20, 10, 15},
    {0, 8, L::Digit, 30, 20, 10, 15},
};
constexpr Scale kManiacScale{9, -7, -16};

Outputs wire_maniac(const Pins& pins) {
  return {1, (~pins.b & 0x7Fu) | ((~pins.c & 0x7Fu) << 8), 0, loud((pins.b & 0x80) != 0) - loud((pins.c & 0x80) != 0)};
}
std::uint32_t read_maniac(Port port, const Pins& /*pins*/, const Lines& lines) {
  return port == Port::A ? lines[0] : 0;
}

PicGame make_maniac() {
  PicGame made;
  Game& game = made.game;
  game.id = "maniac";
  game.name = "Maniac";
  game.maker = "Ideal";
  game.clock_hz = 1'000'000;
  game.cycles = 4;
  game.grids = 1;
  game.share = 1;
  game.width = 560;
  game.height = 500;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{196, 40, 44}, {"MANIAC", {264, 110}, 26}, kManiacScale, kManiacPrints});
  };
  add_lamps(game.lights, kManiacLamps, kManiacScale);
  game.buttons = {
      round_key("P1 Button", "1, Space, Pad1 A", 0, 1, 371, 56, 90, "1", {216, 216, 212}),
      round_key("P2 Button", "2, Pad2 A", 0, 2, 371, 317, 90, "2", {216, 216, 212}),
      round_key("P3 Button", "3, Pad3 A", 0, 4, 65, 317, 90, "3", {216, 216, 212}),
      round_key("P4 Button", "4, Pad4 A", 0, 8, 65, 56, 90, "4", {216, 216, 212}),
  };
  made.chip = devices::Pic165xModel::Pic1655;
  made.label = "pic_1655a-036";
  made.sha1 = "e97ae44d3c1e74c7e1024bb0bdab03eecdc9f827";
  made.wire = wire_maniac;
  made.read = read_maniac;
  return made;
}

// ---- Flash ----

constexpr Print kFlashPrints[] = {
    {P::Disc, 48, 24.5, 16, 16, {191, 0, 26}},
    {P::Disc, 64, 30.5, 16, 16, {51, 178, 204}},
    {P::Disc, 70, 46.5, 16, 16, {217, 140, 64}},
    {P::Disc, 64, 62.5, 16, 16, {89, 204, 26}},
    {P::Disc, 48, 68.5, 16, 16, {217, 76, 26}},
    {P::Disc, 32, 62.5, 16, 16, {13, 0, 178}},
    {P::Disc, 26, 46.5, 16, 16, {217, 217, 51}},
    {P::Disc, 32, 30.5, 16, 16, {0, 140, 51}},
    {P::Disc, 40, 38.5, 32, 32, {0, 0, 0}},
    {P::Disc, 43, 41.5, 26, 26, {217, 217, 217}},
    {P::Disc, 44, 42.5, 24, 24, {0, 0, 0}},
    {P::Text, 30, 80, 12, 2, {204, 204, 204}, "GAME"},
    {P::Text, 50, 86.4, 12, 2, {204, 204, 204}, "START"},
    {P::Text, 70, 80, 12, 2, {204, 204, 204}, "PLAYERS"},
};
constexpr Lamp kFlashLamps[] = {
    {0, 7, L::Disc, 54.4, 30.9, 3.2, 3.2}, {0, 8, L::Disc, 70.4, 36.9, 3.2, 3.2},
    {0, 9, L::Disc, 76.4, 52.9, 3.2, 3.2}, {0, 10, L::Disc, 70.4, 68.9, 3.2, 3.2},
    {1, 7, L::Disc, 54.4, 74.9, 3.2, 3.2}, {1, 8, L::Disc, 38.4, 68.9, 3.2, 3.2},
    {1, 9, L::Disc, 32.4, 52.9, 3.2, 3.2}, {1, 10, L::Disc, 38.4, 36.9, 3.2, 3.2},
    {1, 0, L::Digit, 50, 50, 6, 9},        {0, 0, L::Digit, 56, 50, 6, 9},
};
constexpr Scale kFlashScale{9, -192, -182.5};

Outputs wire_flash(const Pins& pins) {
  return {(~pins.b >> 4) & 3u, ((~pins.c >> 1) & 0x7Fu) | ((~std::uint32_t{pins.b} << 7) & 0x780u), 0,
          loud((pins.b & 0x80) != 0)};
}
std::uint32_t read_flash(Port port, const Pins& pins, const Lines& lines) {
  if (port == Port::C) {
    return (pins.c & 1) == 0 ? lines[1] : 0; // C0 lets the buttons through
  }
  return port == Port::A ? lines[0] : 0;
}

PicGame make_flash() {
  PicGame made;
  Game& game = made.game;
  game.id = "flash";
  game.name = "Flash";
  game.maker = "Ideal";
  game.clock_hz = 1'050'000;
  game.cycles = 4;
  game.grids = 2;
  game.share = 3;
  game.width = 680;
  game.height = 690;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) { draw_face(surface, {{38, 40, 48}, {}, kFlashScale, kFlashPrints}); };
  add_lamps(game.lights, kFlashLamps, kFlashScale);
  game.buttons = {
      bare("Target 1", "1, Pad1 Up", 0, 1, 240, 38, 144, 144),
      bare("Target 2", "2, Pad1 B", 1, 2, 384, 92, 144, 144),
      bare("Target 3", "3, Pad1 Right", 1, 4, 438, 236, 144, 144),
      bare("Target 4", "4, Pad1 X", 1, 8, 384, 380, 144, 144),
      bare("Target 5", "5, Return, Pad1 Start, Pad1 Down", 1, 16, 240, 434, 144, 144),
      bare("Target 6", "6, Pad1 Y", 1, 32, 96, 380, 144, 144),
      bare("Target 7", "7, Pad1 Left", 1, 64, 42, 236, 144, 144),
      bare("Target 8", "8, Pad1 A", 1, 128, 96, 92, 144, 144),
  };
  made.chip = devices::Pic165xModel::Pic1655;
  made.label = "pic_1655a-078";
  made.sha1 = "57ac4620d87492280ab8cf69c148f98e38ecedc4";
  made.sound = Sound::FadingByB6;
  made.wire = wire_flash;
  made.read = read_flash;
  return made;
}

// ---- Match Me ----

constexpr Print kMatchMePrints[] = {
    {P::Disc, 6.75, 6.75, 6.5, 6.5, {153, 153, 153}},  {P::Text, 8.68, 12.34, 0.5, 0.5, {5, 5, 5}, "1"},
    {P::Text, 7.16, 10.82, 0.5, 0.5, {5, 5, 5}, "2"},  {P::Text, 7.16, 8.68, 0.5, 0.5, {5, 5, 5}, "3"},
    {P::Text, 8.68, 7.16, 0.5, 0.5, {5, 5, 5}, "4"},   {P::Text, 10.82, 7.16, 0.5, 0.5, {5, 5, 5}, "5"},
    {P::Text, 12.34, 8.68, 0.5, 0.5, {5, 5, 5}, "6"},  {P::Text, 12.34, 10.82, 0.5, 0.5, {5, 5, 5}, "7"},
    {P::Text, 10.82, 12.34, 0.5, 0.5, {5, 5, 5}, "8"},
};
constexpr Lamp kMatchMeLamps[] = {
    {0, 0, L::Disc, 6.89, 13.42, 2.4, 2.4},
};
constexpr Lamp kMatchMeLamps2[] = {
    {0, 1, L::Disc, 4.18, 10.71, 2.4, 2.4},
};
constexpr Lamp kMatchMeLamps3[] = {
    {0, 2, L::Disc, 4.18, 6.89, 2.4, 2.4},
};
constexpr Lamp kMatchMeLamps4[] = {
    {0, 3, L::Disc, 6.89, 4.18, 2.4, 2.4},
};
constexpr Lamp kMatchMeLamps5[] = {
    {0, 4, L::Disc, 10.71, 4.18, 2.4, 2.4},
};
constexpr Lamp kMatchMeLamps6[] = {
    {0, 5, L::Disc, 13.42, 6.89, 2.4, 2.4},
};
constexpr Lamp kMatchMeLamps7[] = {
    {0, 6, L::Disc, 13.42, 10.71, 2.4, 2.4},
};
constexpr Lamp kMatchMeLamps8[] = {
    {0, 7, L::Disc, 10.71, 13.42, 2.4, 2.4},
};
constexpr Scale kMatchMeScale{52, -188, -188};

Outputs wire_match_me(const Pins& pins) { return {1, pins.b, 0, loud((pins.c & 0x80) != 0)}; }
std::uint32_t read_match_me(Port port, const Pins& pins, const Lines& lines) {
  switch (port) {
  case Port::A:
    return lines[3];
  case Port::C:
    return crossed(lines, pins.c, 3);
  default:
    return 0;
  }
}

PicGame make_match_me() {
  PicGame made;
  Game& game = made.game;
  game.id = "matchme";
  game.name = "Match Me";
  game.maker = "Kingsford";
  game.clock_hz = 15'600'000;
  game.cycles = 52;
  game.grids = 1;
  game.share = 1;
  game.width = 664;
  game.height = 664;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) { draw_face(surface, {{26, 26, 30}, {}, kMatchMeScale, kMatchMePrints}); };
  add_lamps(game.lights, kMatchMeLamps, kMatchMeScale, {230, 77, 255});
  add_lamps(game.lights, kMatchMeLamps2, kMatchMeScale, {255, 102, 102});
  add_lamps(game.lights, kMatchMeLamps3, kMatchMeScale, {255, 255, 102});
  add_lamps(game.lights, kMatchMeLamps4, kMatchMeScale, {88, 88, 255});
  add_lamps(game.lights, kMatchMeLamps5, kMatchMeScale, {255, 40, 44});
  add_lamps(game.lights, kMatchMeLamps6, kMatchMeScale, {77, 230, 255});
  add_lamps(game.lights, kMatchMeLamps7, kMatchMeScale, {255, 178, 77});
  add_lamps(game.lights, kMatchMeLamps8, kMatchMeScale, {40, 255, 128});
  game.buttons = {
      bare("Button 1", "1, Pad1 Down", 0, 1, 167.68, 507.24, 130, 130),
      bare("Button 2", "2, Pad1 Left", 0, 2, 26.76, 366.32, 130, 130),
      bare("Button 3", "3, Pad1 X", 0, 4, 26.76, 167.68, 130, 130),
      bare("Button 4", "4, Pad1 Up", 0, 8, 167.68, 26.76, 130, 130),
      bare("Button 5", "5, Pad1 Y", 1, 1, 366.32, 26.76, 130, 130),
      bare("Button 6", "6, Pad1 RB", 1, 2, 507.24, 167.68, 130, 130),
      bare("Button 7", "7, Pad1 B", 1, 4, 507.24, 366.32, 130, 130),
      bare("Button 8", "8, Pad1 A", 1, 8, 366.32, 507.24, 130, 130),
      key("Start", "Return, Pad1 Start", 2, 1, 296, 412, 72, 34, "Start", {224, 118, 40}),
      key("Last", "L, Pad1 LB", 2, 2, 232, 372, 60, 34, "Last", {224, 118, 40}),
      key("Long", "O, Pad1 LStick", 2, 4, 372, 372, 60, 34, "Long", {224, 118, 40}),
  };
  game.switches = {
      slide("Music Switch", "U, Pad1 RStick", "Music", {{"Man", 2, 0}, {"Auto", 2, 2}}, 284, 240, 96, 14, {14, 14, 16}),
      slide("Speed Switch", "S, Pad1 RT", "Speed", {{"Lo", 4, 0}, {"Hi", 4, 0, 48}}, 284, 274, 96, 14, {14, 14, 16}),
      slide("Skill Switch", "G, Pad1 LT", "Difficulty", {{"Am", 3, 0}, {"Pro", 3, 8}}, 284, 308, 96, 14, {14, 14, 16}),
      slide("Game Select", "M, Pad1 Back", "Game", {{"1", 3, 0}, {"2", 3, 1}, {"3", 3, 2}, {"4", 3, 4}}, 284, 342, 96,
            14, {14, 14, 16}),
  };
  made.chip = devices::Pic165xModel::Pic1655;
  made.label = "pic_1655a-049";
  made.sha1 = "57cbac18baa201927e99cd69cc2ffda4d2e642bb";
  made.counts = Counts::PortC7;
  made.buttons = Port::C;
  made.wire = wire_match_me;
  made.read = read_match_me;
  return made;
}

// ---- Melody Madness ----

constexpr Print kMelodyMadnessPrints[] = {
    {P::Disc, 19.5, 27.5, 5, 5, {80, 16, 20}},
    {P::Box, 9, 4, 8, 5, {51, 54, 59}},
    {P::Box, 18, 4, 8, 5, {51, 54, 59}},
    {P::Box, 27, 4, 8, 5, {51, 54, 59}},
    {P::Box, 36, 4, 8, 5, {51, 54, 59}},
    {P::Text, 9, 5.1, 8, 2.8, {230, 230, 51}, "NOVICE"},
    {P::Text, 18, 5.1, 8, 2.8, {230, 230, 51}, "WHIZ"},
    {P::Text, 27, 5.1, 8, 2.8, {230, 230, 51}, "PRO"},
    {P::Text, 36, 4.8, 8, 3.4, {230, 230, 51}, "NOTE"},
    {P::Disc, 0, 10, 8, 8, {230, 230, 51}},
    {P::Disc, 9, 10, 8, 8, {230, 115, 38}},
    {P::Disc, 18, 10, 8, 8, {230, 230, 51}},
    {P::Disc, 27, 10, 8, 8, {230, 115, 38}},
    {P::Disc, 36, 10, 8, 8, {230, 230, 51}},
    {P::Disc, 0, 19, 8, 8, {230, 115, 38}},
    {P::Disc, 9, 19, 8, 8, {230, 230, 51}},
    {P::Disc, 18, 19, 8, 8, {230, 115, 38}},
    {P::Disc, 27, 19, 8, 8, {230, 230, 51}},
    {P::Disc, 36, 19, 8, 8, {230, 115, 38}},
    {P::Disc, 0, 28, 8, 8, {230, 230, 51}},
    {P::Disc, 9, 28, 8, 8, {230, 115, 38}},
    {P::Disc, 27, 28, 8, 8, {230, 115, 38}},
    {P::Disc, 36, 28, 8, 8, {230, 230, 51}},
    {P::Disc, 0, 37, 8, 8, {230, 115, 38}},
    {P::Disc, 9, 37, 8, 8, {230, 230, 51}},
    {P::Disc, 18, 37, 8, 8, {230, 115, 38}},
    {P::Disc, 27, 37, 8, 8, {230, 230, 51}},
    {P::Disc, 36, 37, 8, 8, {230, 115, 38}},
    {P::Disc, 0, 46, 8, 8, {230, 230, 51}},
    {P::Disc, 9, 46, 8, 8, {230, 115, 38}},
    {P::Disc, 18, 46, 8, 8, {230, 230, 51}},
    {P::Disc, 27, 46, 8, 8, {230, 115, 38}},
    {P::Disc, 36, 46, 8, 8, {230, 230, 51}},
    {P::Text, 0, 11, 8, 6, {5, 5, 5}, "1"},
    {P::Text, 9, 11, 8, 6, {5, 5, 5}, "2"},
    {P::Text, 18, 11, 8, 6, {5, 5, 5}, "3"},
    {P::Text, 27, 11, 8, 6, {5, 5, 5}, "4"},
    {P::Text, 36, 11, 8, 6, {5, 5, 5}, "5"},
    {P::Text, 0, 20, 8, 6, {5, 5, 5}, "6"},
    {P::Text, 9, 20, 8, 6, {5, 5, 5}, "7"},
    {P::Text, 18, 20, 8, 6, {5, 5, 5}, "8"},
    {P::Text, 27, 20, 8, 6, {5, 5, 5}, "9"},
    {P::Text, 36, 20, 8, 6, {5, 5, 5}, "10"},
    {P::Text, 0, 29, 8, 6, {5, 5, 5}, "11"},
    {P::Text, 9, 29, 8, 6, {5, 5, 5}, "12"},
    {P::Text, 27, 29, 8, 6, {5, 5, 5}, "14"},
    {P::Text, 36, 29, 8, 6, {5, 5, 5}, "15"},
    {P::Text, 0, 38, 8, 6, {5, 5, 5}, "16"},
    {P::Text, 9, 38, 8, 6, {5, 5, 5}, "17"},
    {P::Text, 18, 38, 8, 6, {5, 5, 5}, "18"},
    {P::Text, 27, 38, 8, 6, {5, 5, 5}, "19"},
    {P::Text, 36, 38, 8, 6, {5, 5, 5}, "20"},
    {P::Text, 0, 47, 8, 6, {5, 5, 5}, "21"},
    {P::Text, 9, 47, 8, 6, {5, 5, 5}, "22"},
    {P::Text, 18, 47, 8, 6, {5, 5, 5}, "23"},
    {P::Text, 27, 47, 8, 6, {5, 5, 5}, "24"},
    {P::Text, 36, 47, 8, 6, {5, 5, 5}, "25"},
};
constexpr Lamp kMelodyMadnessLamps[] = {
    {0, 0, L::Box, 0, -5, 17, 8},
    {0, 0, L::Box, 27, -5, 17, 8},
};
constexpr Scale kMelodyMadnessScale{13, 36, 100.6};

Outputs wire_melody_madness(const Pins& pins) { return {1, (~pins.c >> 6) & 1u, 0, loud((pins.c & 0x80) == 0)}; }
std::uint32_t read_melody_madness(Port port, const Pins& pins, const Lines& lines) {
  if (port == Port::C) {
    return closed_on(lines, ~std::uint32_t{pins.b} >> 2, 5);
  }
  return port == Port::A ? lines[5] : 0;
}

PicGame make_melody_madness() {
  PicGame made;
  Game& game = made.game;
  game.id = "melodym";
  game.name = "Melody Madness";
  game.maker = "GAF";
  game.clock_hz = 1'000'000;
  game.cycles = 4;
  game.grids = 1;
  game.share = 1;
  game.width = 640;
  game.height = 846;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{120, 24, 30}, {"MELODY MADNESS", {320, 824}, 16}, kMelodyMadnessScale, kMelodyMadnessPrints});
  };
  add_lamps(game.lights, kMelodyMadnessLamps, kMelodyMadnessScale, {255, 190, 100});
  game.buttons = {
      bare("Note 1", "1, Pad1 LB", 0, 1, 36, 230.6, 104, 104),
      bare("Note 2", "2, Pad1 RB", 0, 2, 153, 230.6, 104, 104),
      bare("Note 3", "3, Pad1 LT", 0, 4, 270, 230.6, 104, 104),
      bare("Note 4", "4, Pad1 RT", 0, 8, 387, 230.6, 104, 104),
      bare("Note 5", "5, Pad1 Back", 0, 16, 504, 230.6, 104, 104),
      bare("Note 6", "Q, Pad1 LStick", 1, 1, 36, 347.6, 104, 104),
      bare("Note 7", "W, Pad1 Up", 1, 2, 153, 347.6, 104, 104),
      bare("Note 8", "E, Pad1 RStick", 1, 4, 270, 347.6, 104, 104),
      bare("Note 9", "R, Pad1 Y", 1, 8, 387, 347.6, 104, 104),
      bare("Note 10", "T", 1, 16, 504, 347.6, 104, 104),
      bare("Note 11", "A, Pad1 Left", 2, 1, 36, 464.6, 104, 104),
      bare("Note 12", "S, Pad1 Down", 2, 2, 153, 464.6, 104, 104),
      bare("Note 14", "F, Pad1 X", 2, 8, 387, 464.6, 104, 104),
      bare("Note 15", "G, Pad1 B", 2, 16, 504, 464.6, 104, 104),
      bare("Note 16", "Z", 3, 1, 36, 581.6, 104, 104),
      bare("Note 17", "X, Pad1 Right", 3, 2, 153, 581.6, 104, 104),
      bare("Note 18", "C", 3, 4, 270, 581.6, 104, 104),
      bare("Note 19", "V, Pad1 A", 3, 8, 387, 581.6, 104, 104),
      bare("Note 20", "B", 3, 16, 504, 581.6, 104, 104),
      bare("Note 21", "N", 4, 1, 36, 698.6, 104, 104),
      bare("Note 22", "M", 4, 2, 153, 698.6, 104, 104),
      bare("Note 23", ",", 4, 4, 270, 698.6, 104, 104),
      bare("Note 24", ".", 4, 8, 387, 698.6, 104, 104),
      bare("Note 25", "/", 4, 16, 504, 698.6, 104, 104),
      bare("Novice", "7, Pad1 Start", 5, 1, 153, 152.6, 104, 65),
      bare("Whiz", "8", 5, 2, 270, 152.6, 104, 65),
      bare("Pro", "9", 5, 4, 387, 152.6, 104, 65),
      bare("Play a Tune", "0", 5, 8, 504, 152.6, 104, 65),
  };
  made.chip = devices::Pic165xModel::Pic1655;
  made.label = "pic_1655a-094";
  made.sha1 = "20e326085878f69a9d4ef1651ef4443f27188567";
  made.buttons = Port::C;
  made.wire = wire_melody_madness;
  made.read = read_melody_madness;
  return made;
}

// ---- Le Boom ----

constexpr Print kLeBoomPrints[] = {
    {P::Text, 0, -1.7, 4, 1.2, {204, 204, 204}, "GAME"},
    {P::Text, 5, -1.7, 4, 1.2, {204, 204, 204}, "ROWS"},
    {P::Text, 10, -1.7, 4, 1.2, {204, 204, 204}, "FUSE"},
    {P::Disc, 0, 0, 4, 4, {230, 38, 43}},
    {P::Disc, 0, 4.5, 4, 4, {230, 38, 43}},
    {P::Disc, 0, 9, 4, 4, {230, 38, 43}},
    {P::Disc, 0, 13.5, 4, 4, {230, 38, 43}},
    {P::Text, 1, 1.25, 2, 1.5, {8, 8, 8}, "1"},
    {P::Text, 1, 5.75, 2, 1.5, {8, 8, 8}, "2"},
    {P::Text, 1, 10.25, 2, 1.5, {8, 8, 8}, "3"},
    {P::Text, 1, 14.75, 2, 1.5, {8, 8, 8}, "4"},
    {P::Disc, 5, 0, 4, 4, {230, 38, 43}},
    {P::Disc, 5, 4.5, 4, 4, {230, 38, 43}},
    {P::Disc, 5, 9, 4, 4, {230, 38, 43}},
    {P::Disc, 5, 13.5, 4, 4, {230, 38, 43}},
    {P::Disc, 6.25, 1.25, 1.5, 1.5, {8, 8, 8}},
    {P::Disc, 6.25, 5.75, 1.5, 1.5, {8, 8, 8}},
    {P::Disc, 6.25, 10.25, 1.5, 1.5, {8, 8, 8}},
    {P::Disc, 6.25, 14.75, 1.5, 1.5, {8, 8, 8}},
    {P::Disc, 6.4, 1.4, 1.2, 1.2, {230, 38, 43}},
    {P::Disc, 6.4, 5.9, 1.2, 1.2, {76, 230, 64}},
    {P::Disc, 6.4, 10.4, 1.2, 1.2, {230, 230, 64}},
    {P::Disc, 6.4, 14.9, 1.2, 1.2, {51, 76, 230}},
    {P::Disc, 10, 0, 4, 4, {76, 230, 64}},
    {P::Disc, 10, 4.5, 4, 4, {76, 230, 64}},
    {P::Disc, 10, 9, 4, 4, {76, 230, 64}},
    {P::Disc, 10, 13.5, 4, 4, {76, 230, 64}},
    {P::Text, 10.1, 1.5, 3.8, 1, {8, 8, 8}, "SHORTEST"},
    {P::Text, 10.1, 6, 3.8, 1, {8, 8, 8}, "SHORT"},
    {P::Text, 10.1, 10.5, 3.8, 1, {8, 8, 8}, "LONG"},
    {P::Text, 10.1, 15, 3.8, 1, {8, 8, 8}, "LONGEST"},
    {P::Disc, 15, 0, 4, 4, {230, 230, 64}},
    {P::Disc, 15, 4.5, 4, 4, {230, 230, 64}},
    {P::Disc, 15, 9, 4, 4, {230, 230, 64}},
    {P::Disc, 15, 13.5, 4, 4, {230, 230, 64}},
    {P::Disc, 20, 0, 4, 4, {51, 76, 230}},
    {P::Disc, 20, 4.5, 4, 4, {51, 76, 230}},
    {P::Disc, 20, 9, 4, 4, {51, 76, 230}},
    {P::Disc, 20, 13.5, 4, 4, {51, 76, 230}},
    {P::Disc, 25, 0, 4, 4, {51, 76, 230}},
    {P::Disc, 25, 4.5, 4, 4, {51, 76, 230}},
    {P::Disc, 25, 9, 4, 4, {51, 76, 230}},
    {P::Disc, 25, 13.5, 4, 4, {51, 76, 230}},
    {P::Disc, 30, 6.75, 4, 4, {20, 20, 22}},
};
constexpr Lamp kLeBoomLamps[] = {
    {0, 0, L::Disc, 31, 7.75, 2, 2},
};
constexpr Scale kLeBoomScale{22, 24, 68};

Outputs wire_le_boom(const Pins& pins) { return {1, (pins.c >> 4) & 1u, 0, loud((pins.c & 0x40) != 0)}; }
std::uint32_t read_le_boom(Port port, const Pins& pins, const Lines& lines) {
  return port == Port::A ? closed_on(lines, ~std::uint32_t{pins.b}, 6) : 0;
}

PicGame make_le_boom() {
  PicGame made;
  Game& game = made.game;
  game.id = "leboom";
  game.name = "Le Boom";
  game.maker = "Lakeside";
  game.clock_hz = 1'000'000;
  game.cycles = 4;
  game.grids = 1;
  game.share = 1;
  game.width = 786;
  game.height = 476;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{52, 54, 60}, {"LE BOOM", {728, 60}, 11}, kLeBoomScale, kLeBoomPrints});
  };
  add_lamps(game.lights, kLeBoomLamps, kLeBoomScale);
  game.buttons = {
      bare("Red Button 1", "1, Pad1 Up", 0, 1, 24, 68, 88, 88),
      bare("Red Button 2", "Q, Pad1 Right", 0, 2, 24, 167, 88, 88),
      bare("Red Button 3", "A, Pad1 Down", 0, 4, 24, 266, 88, 88),
      bare("Red Button 4", "Z, Pad1 Left", 0, 8, 24, 365, 88, 88),
      bare("Red-Red Button", "2, Pad1 LB", 1, 1, 134, 68, 88, 88),
      bare("Red-Green Button", "W, Pad1 RB", 1, 2, 134, 167, 88, 88),
      bare("Red-Yellow Button", "S, Pad1 LT", 1, 4, 134, 266, 88, 88),
      bare("Red-Blue Button", "X, Pad1 RT", 1, 8, 134, 365, 88, 88),
      bare("Shortest Fuse", "3, Pad1 Start", 2, 1, 244, 68, 88, 88),
      bare("Short Fuse", "E, Pad1 Back", 2, 2, 244, 167, 88, 88),
      bare("Long Fuse", "D", 2, 4, 244, 266, 88, 88),
      bare("Longest Fuse", "C", 2, 8, 244, 365, 88, 88),
      bare("Yellow Button 1", "4, Pad1 Y", 3, 1, 354, 68, 88, 88),
      bare("Yellow Button 2", "R, Pad1 B", 3, 2, 354, 167, 88, 88),
      bare("Yellow Button 3", "F, Pad1 A", 3, 4, 354, 266, 88, 88),
      bare("Yellow Button 4", "V, Pad1 X", 3, 8, 354, 365, 88, 88),
      bare("Blue Button 1", "5, Pad1 LStickUp", 4, 1, 464, 68, 88, 88),
      bare("Blue Button 2", "T, Pad1 LStickRight", 4, 2, 464, 167, 88, 88),
      bare("Blue Button 3", "G, Pad1 LStickDown", 4, 4, 464, 266, 88, 88),
      bare("Blue Button 4", "B, Pad1 LStickLeft", 4, 8, 464, 365, 88, 88),
      bare("Blue Button 5", "6, Pad1 RStickUp", 5, 1, 574, 68, 88, 88),
      bare("Blue Button 6", "Y, Pad1 RStickRight", 5, 2, 574, 167, 88, 88),
      bare("Blue Button 7", "H, Pad1 RStickDown", 5, 4, 574, 266, 88, 88),
      bare("Blue Button 8", "N, Pad1 RStickLeft", 5, 8, 574, 365, 88, 88),
  };
  made.chip = devices::Pic165xModel::Pic1655;
  made.label = "pic_1655a-061";
  made.sha1 = "e3795b347fd5df9de084da36e33f6b70fbc0b0ae";
  made.sound = Sound::FadingByC7;
  made.wire = wire_le_boom;
  made.read = read_le_boom;
  return made;
}

// ---- Sound FX Phasor ----

constexpr Print kSoundFxPhasorPrints[] = {
    {P::Box, 90, 34, 360, 60, {16, 16, 18}}, {P::Box, 106, 42, 8, 44, {60, 62, 70}},
    {P::Box, 130, 42, 8, 44, {60, 62, 70}},  {P::Box, 154, 42, 8, 44, {60, 62, 70}},
    {P::Box, 178, 42, 8, 44, {60, 62, 70}},  {P::Box, 202, 42, 8, 44, {60, 62, 70}},
    {P::Box, 226, 42, 8, 44, {60, 62, 70}},  {P::Box, 250, 42, 8, 44, {60, 62, 70}},
    {P::Box, 274, 42, 8, 44, {60, 62, 70}},  {P::Box, 298, 42, 8, 44, {60, 62, 70}},
    {P::Box, 322, 42, 8, 44, {60, 62, 70}},  {P::Box, 346, 42, 8, 44, {60, 62, 70}},
    {P::Box, 370, 42, 8, 44, {60, 62, 70}},  {P::Box, 394, 42, 8, 44, {60, 62, 70}},
    {P::Box, 418, 42, 8, 44, {60, 62, 70}},
};
constexpr Scale kSoundFxPhasorScale{1, 0, 0};

Outputs wire_sound_fx_phasor(const Pins& pins) {
  static_cast<void>(pins); // nothing to see, and the machine makes the sound from B itself
  return {};
}
std::uint32_t read_sound_fx_phasor(Port port, const Pins& pins, const Lines& lines) {
  if (port == Port::C) {
    return crossed(lines, pins.c, 4);
  }
  return port == Port::A ? lines[4] : 0;
}

PicGame make_sound_fx_phasor() {
  PicGame made;
  Game& game = made.game;
  game.id = "sfxphasor";
  game.name = "Sound FX Phasor";
  game.maker = "Electroplay";
  game.clock_hz = 950'000;
  game.cycles = 4;
  game.grids = 1;
  game.share = 1;
  game.width = 540;
  game.height = 660;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{44, 48, 60}, {"SOUND FX PHASOR", {270, 122}, 18}, kSoundFxPhasorScale, kSoundFxPhasorPrints});
  };
  game.buttons = {
      with_power(key("On / Sounds", "F1, Pad1 Start", 4, 4, 90, 150, 150, 56, "On\nSounds", {198, 44, 38}, kWhite),
                 Button::Power::On),
      with_power(key("On / Music", "F2, Pad1 Back", 4, 8, 300, 150, 150, 56, "On\nMusic", {198, 44, 38}, kWhite),
                 Button::Power::On),
      key("Key 0", "0, Keypad 0, Pad1 Y", 0, 2, 36, 232, 104, 84, "0\nHelicopter"),
      key("Key 1", "1, Keypad 1, Pad1 LT", 1, 2, 154, 232, 104, 84, "1\nTelephone"),
      key("Key 2", "2, Keypad 2, Pad1 Down", 3, 2, 272, 232, 104, 84, "2\nRace car"),
      key("Key 3", "3, Keypad 3, Pad1 RT", 2, 2, 390, 232, 104, 84, "3\nUFO"),
      key("Key 4", "4, Keypad 4, Pad1 Left", 0, 1, 36, 332, 104, 84, "4\nLocomotive"),
      key("Key 5", "5, Keypad 5, Pad1 A", 1, 1, 154, 332, 104, 84, "5\nBee"),
      key("Key 6", "6, Keypad 6, Pad1 Right", 3, 1, 272, 332, 104, 84, "6\nBoat"),
      key("Key 7", "7, Keypad 7, Pad1 LB", 2, 1, 390, 332, 104, 84, "7\nPolice"),
      key("Key 8", "8, Keypad 8, Pad1 Up", 0, 4, 36, 432, 104, 84, "8", {226, 190, 52}),
      key("Key 9", "9, Keypad 9, Pad1 RB", 1, 4, 154, 432, 104, 84, "9", {226, 190, 52}),
      key("Key A", "A", 3, 4, 272, 432, 104, 84, "A\nVibrato", {52, 98, 186}, kWhite),
      key("Key B", "B", 2, 4, 390, 432, 104, 84, "B\nVibrato", {52, 98, 186}, kWhite),
      key("Key C", "C", 0, 8, 36, 532, 104, 84, "C\nDecay", {52, 98, 186}, kWhite),
      key("Key D", "D", 1, 8, 154, 532, 104, 84, "D\nTimbre", {52, 98, 186}, kWhite),
      key("Key E", "E", 3, 8, 272, 532, 104, 84, "E\nTimbre", {52, 98, 186}, kWhite),
      key("Key F", "F, Return, Keypad Enter, Pad1 X", 2, 8, 390, 532, 104, 84, "F / Enter", {52, 98, 186}, kWhite),
  };
  made.chip = devices::Pic165xModel::Pic1655;
  made.label = "pic_1655a-522";
  made.sha1 = "49b089681149254041c14a740cad19a619725c3c";
  made.sound = Sound::Synthesiser;
  made.buttons = Port::C;
  made.wire = wire_sound_fx_phasor;
  made.read = read_sound_fx_phasor;
  return made;
}

} // namespace

std::vector<const PicGame*> toy_games() {
  static const PicGame kTouchMe = make_touch_me();
  static const PicGame kManiac = make_maniac();
  static const PicGame kFlash = make_flash();
  static const PicGame kMatchMe = make_match_me();
  static const PicGame kMelodyMadness = make_melody_madness();
  static const PicGame kLeBoom = make_le_boom();
  static const PicGame kSoundFxPhasor = make_sound_fx_phasor();
  return {&kTouchMe, &kManiac, &kFlash, &kMatchMe, &kMelodyMadness, &kLeBoom, &kSoundFxPhasor};
}

} // namespace vitrine::cores::pic165x
