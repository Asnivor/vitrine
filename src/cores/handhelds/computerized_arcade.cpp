// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_tms1k.cpp (what the buttons are called; BSD-3-Clause) and MAME @
// db241df3f0 src/mame/layout/comparc.lay (where the lights and the print lie; CC0-1.0)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. The case drawn anew.

#include "cores/handhelds/computerized_arcade.h"

#include "cores/handhelds/shapes.h"

#include <array>
#include <cstddef>
#include <string>

namespace vitrine::cores::handhelds {
namespace {

constexpr int kArcadeRows = 4;
constexpr double kPadWidth = 130;
constexpr double kPadHeight = 134;
[[nodiscard]] constexpr double pad_x(int pad) { return 50 + pad / kArcadeRows * 165.0; }
[[nodiscard]] constexpr double pad_y(int pad) { return 112 + pad % kArcadeRows * 178.0; }

struct Pad {
  const char* game;
  const char* host;
  Colour dark;
  Colour lit;
};
// Down each column in turn, as they are numbered.
constexpr std::array<Pad, 12> kPads = {{
    {"ORGAN", "1, Keypad 1, Pad1 Left", {76, 26, 138}, {168, 92, 255}},
    {"SONG WRITER", "2, Keypad 2, Pad1 Down", {146, 104, 30}, {255, 206, 96}},
    {"REPEAT", "3, Keypad 3, Pad1 Right", {146, 34, 114}, {255, 108, 222}},
    {"TORPEDO", "4, Keypad 4, Pad1 Up", {22, 98, 24}, {76, 232, 80}},
    {"TAG-IT", "5, Keypad 5, Pad1 X", {38, 42, 142}, {104, 112, 255}},
    {"ROULETTE", "6, Keypad 6, Pad1 A", {30, 126, 140}, {112, 244, 255}},
    {"BASEBALL", "7, Keypad 7, Pad1 B", {130, 128, 30}, {255, 252, 100}},
    {"REPEAT PLUS", "8, Keypad 8, Pad1 Y", {144, 62, 28}, {255, 142, 78}},
    {"TREASURE HUNT", "9, Keypad 9, Pad1 LB", {76, 140, 70}, {172, 255, 164}},
    {"COMPETE", "0, Keypad 0, Pad1 RB", {146, 34, 36}, {255, 96, 98}},
    {"FIRE AWAY", "-, Keypad Minus, Pad1 LT", {98, 72, 144}, {204, 166, 255}},
    {"HIDE 'N SEEK", "=, Keypad Plus, Pad1 RT", {92, 38, 16}, {214, 108, 60}},
}};

void draw_computerized_arcade(Drawing& surface) {
  surface.box(6, 4, 528, 872, 18, kBlack);
  surface.box(10, 8, 520, 864, 16, {206, 206, 208});
  surface.box(10, 74, 520, 740, 0, {30, 30, 34});
  surface.text("COMPUTERIZED ARCADE", {270, 26}, 15, {40, 40, 46});
  for (int pad = 0; pad < static_cast<int>(kPads.size()); ++pad) {
    const Pad& it = kPads[static_cast<std::size_t>(pad)];
    surface.box(pad_x(pad), pad_y(pad), kPadWidth, kPadHeight, 6, it.dark);
    surface.text(it.game, {pad_x(pad) + 58, pad_y(pad) + kPadHeight + 15}, 10, kWhite);
    surface.text(std::to_string(pad + 1), {pad_x(pad) + 136, pad_y(pad) + kPadHeight + 15}, 13, kWhite);
  }
}

} // namespace

void add_computerized_arcade(Game& game, const ArcadeWiring& wiring) {
  game.maker = "Tandy";
  game.width = 540;
  game.height = 880;
  game.behind = {58, 60, 64};
  game.draw = draw_computerized_arcade;
  for (int pad = 0; pad < static_cast<int>(kPads.size()); ++pad) {
    const Pad& it = kPads[static_cast<std::size_t>(pad)];
    const LampAt lamp = wiring.lamp(pad);
    const KeyAt at = wiring.button(pad);
    game.lights.push_back(bar(lamp.grid, lamp.segment, pad_x(pad) + 4, pad_y(pad) + 4, kPadWidth - 8, kPadHeight - 8,
                              it.lit));
    game.buttons.push_back(bare("Lighted Button " + std::to_string(pad + 1), it.host, at.line, at.bits, pad_x(pad),
                                pad_y(pad), kPadWidth, kPadHeight));
  }
  const Colour orange{230, 166, 76};
  const Colour grey{70, 70, 74};
  const auto add = [&game](const char* control, const char* host, const KeyAt& at, double x, double y, double height,
                           const char* print, const Colour& colour, const Colour& ink) {
    game.buttons.push_back(key(control, host, at.line, at.bits, x, y, 126, height, print, colour, ink));
  };
  add("Repeat 2", "R", wiring.repeat_2, 112, 42, 28, "Repeat-2", orange, kBlack);
  add("Space 2", "T", wiring.space_2, 302, 42, 28, "Space-2", orange, kBlack);
  add("Start", "Return, Pad1 Start", wiring.start, 46, 822, 40, "Start", grey, kWhite);
  add("Game Selector", "S, Pad1 Back", wiring.select, 207, 822, 40, "Select", grey, kWhite);
  add("Play 2 or Hit 7", "P, Pad1 LStick", wiring.play_2, 368, 822, 40, "Play-2/Hit-7", grey, kWhite);
}

} // namespace vitrine::cores::handhelds
