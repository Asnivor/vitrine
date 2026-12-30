// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_cop400.cpp (how the lights, buttons and loudspeakers are wired;
// BSD-3-Clause) and MAME @ db241df3f0 src/mame/layout/einvaderc.lay (where the lights and the print lie; CC0-1.0)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for Vitrine's own machine, with
// the cases drawn anew.

// Games that first came with another maker's chip, or an older one of National's.

#include "cores/cop400/games.h"
#include "cores/handhelds/computerized_arcade.h"
#include "cores/handhelds/faces.h"
#include "cores/handhelds/quizkid_racer.h"
#include "cores/handhelds/shapes.h"

#include <cstdint>
#include <vector>

namespace vitrine::cores::cop400 {
namespace {

using namespace handhelds;
using Outputs = Game::Outputs;
using P = Print::Shape;
using L = Lamp::Shape;

// ---- Space Invader ----

constexpr Print kSpaceInvaderPrints[] = {
    {P::Box, -0.6, 4.3, 21.6, 29.4, {10, 8, 10}},
    {P::Text, 7, 8.4, 6, 0.7, {200, 200, 200}, "SCORE"},
};
constexpr Lamp kSpaceInvaderLamps[] = {
    {9, 0, L::Saucer, 0.1, 10.1, 2.2, 2.2},
    {9, 1, L::Saucer, 3.6, 10.1, 2.2, 2.2},
    {9, 2, L::Saucer, 7.2, 10.1, 2.2, 2.2},
    {9, 3, L::Saucer, 10.8, 10.1, 2.2, 2.2},
    {9, 4, L::Saucer, 14.5, 10.1, 2.2, 2.2},
    {9, 5, L::Saucer, 17.9, 10.1, 2.2, 2.2},
    {8, 0, L::Rocket, 0.1, 13.4, 2.2, 2.2},
    {8, 1, L::Rocket, 3.6, 13.4, 2.2, 2.2},
    {8, 2, L::Rocket, 7.2, 13.4, 2.2, 2.2},
    {8, 3, L::Rocket, 10.8, 13.4, 2.2, 2.2},
    {8, 4, L::Rocket, 14.5, 13.4, 2.2, 2.2},
    {8, 5, L::Rocket, 17.9, 13.4, 2.2, 2.2},
    {4, 0, L::Rocket, 0.1, 16.6, 2.2, 2.2},
    {4, 1, L::Rocket, 3.6, 16.6, 2.2, 2.2},
    {4, 2, L::Rocket, 7.2, 16.6, 2.2, 2.2},
    {4, 3, L::Rocket, 10.8, 16.6, 2.2, 2.2},
    {4, 4, L::Rocket, 14.5, 16.6, 2.2, 2.2},
    {4, 5, L::Rocket, 17.9, 16.6, 2.2, 2.2},
    {5, 0, L::Rocket, 0.1, 19.8, 2.2, 2.2},
    {5, 1, L::Rocket, 3.6, 19.8, 2.2, 2.2},
    {5, 2, L::Rocket, 7.2, 19.8, 2.2, 2.2},
    {5, 3, L::Rocket, 10.8, 19.8, 2.2, 2.2},
    {5, 4, L::Rocket, 14.5, 19.8, 2.2, 2.2},
    {5, 5, L::Rocket, 17.9, 19.8, 2.2, 2.2},
    {6, 0, L::Rocket, 0.1, 23, 2.2, 2.2},
    {6, 1, L::Rocket, 3.6, 23, 2.2, 2.2},
    {6, 2, L::Rocket, 7.2, 23, 2.2, 2.2},
    {6, 3, L::Rocket, 10.8, 23, 2.2, 2.2},
    {6, 4, L::Rocket, 14.5, 23, 2.2, 2.2},
    {6, 5, L::Rocket, 17.9, 23, 2.2, 2.2},
    {7, 0, L::Rocket, 0.1, 26.2, 2.2, 2.2},
    {7, 1, L::Rocket, 3.6, 26.2, 2.2, 2.2},
    {7, 2, L::Rocket, 7.2, 26.2, 2.2, 2.2},
    {7, 3, L::Rocket, 10.8, 26.2, 2.2, 2.2},
    {7, 4, L::Rocket, 14.5, 26.2, 2.2, 2.2},
    {7, 5, L::Rocket, 17.9, 26.2, 2.2, 2.2},
    {9, 7, L::Bunker, 3.6, 28.8, 2.2, 2.2},
    {9, 6, L::Bunker, 14.5, 28.8, 2.2, 2.2},
    {3, 0, L::Gun, 0.1, 31.4, 2.2, 2.2},
    {3, 1, L::Gun, 3.6, 31.4, 2.2, 2.2},
    {3, 2, L::Gun, 7.2, 31.4, 2.2, 2.2},
    {3, 3, L::Gun, 10.8, 31.4, 2.2, 2.2},
    {3, 4, L::Gun, 14.5, 31.4, 2.2, 2.2},
    {3, 5, L::Gun, 17.9, 31.4, 2.2, 2.2},
    {0, 0, L::Digit, 7.4, 4.9, 2.1, 3.2},
    {1, 0, L::Digit, 9.5, 4.9, 2.1, 3.2},
    {2, 0, L::Digit, 11.6, 4.9, 2.1, 3.2},
};
constexpr Scale kSpaceInvaderScale{26, 36, -90};

Outputs wire_space_invader(const Pins& pins) {
  constexpr std::uint32_t kLow = 0xFF; // the grids on D and G, which light when they are low
  const std::uint32_t grids = (pins.d & 0x0Fu) | ((pins.g & 0x0Fu) << 4) | (pins.sk ? 0x100u : 0u) | (pins.so ? 0x200u : 0u);
  // L5 to L0 are the bars a to f
  std::uint32_t bars = pins.l & 0xC0u;
  for (int bar = 0; bar < 6; ++bar) {
    bars |= ((pins.l >> (5 - bar)) & 1u) << bar;
  }
  return {grids ^ kLow, bars, 1, loud(pins.sk)};
}
Inputs read_space_invader(const Pins& /*pins*/, const Lines& lines) {
  Inputs in;
  in.in = static_cast<std::uint8_t>(~lines[0] & 0x0F);
  return in;
}

CopGame make_space_invader() {
  CopGame made;
  Game& game = made.game;
  game.id = "einvaderc";
  game.name = "Space Invader (grey case)";
  game.maker = "Entex";
  game.clock_hz = 850'000;
  game.cycles = 16;
  game.grids = 10;
  game.share = 12;
  game.width = 600;
  game.height = 900;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{142, 144, 148}, {"SPACE INVADER", {300, 804}, 20}, kSpaceInvaderScale, kSpaceInvaderPrints});
  };
  add_lamps(game.lights, kSpaceInvaderLamps, kSpaceInvaderScale);
  game.buttons = {
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 2, 40, 824, 96, 56, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 4, 146, 824, 96, 56, ">"),
      key("P1 Fire", "Space, Pad1 A", 0, 8, 444, 824, 116, 56, "Fire", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"Am", 0, 0}, {"Pro", 0, 1}}, 300, 846, 80, 16),
  };
  made.chip = devices::Cop400Model::Cop444;
  made.program = {"copl444-hrz_n_inv_ii", "0e92ab0517f7b7687293b189d30d57110df20fe0"};
  made.wire = wire_space_invader;
  made.read = read_space_invader;
  return made;
}

// ---- QuizKid Racer ----

// D3 and G0 to G3 ask for a line of keys each.
[[nodiscard]] std::uint32_t racer_scan(const Pins& pins) { return ((pins.d >> 3) & 1u) | ((pins.g & 0x0Fu) << 1); }

Outputs wire_quizkid_racer(const Pins& pins) {
  const std::uint32_t digits = (pins.d & 0x0Fu) | ((pins.g & 0x0Fu) << 4);
  constexpr std::uint32_t kGreen = 0x100; // which only needs SK
  return {(~digits & 0xFF) | (pins.sk ? 0u : kGreen), (pins.l & 0x7Fu) | kGreen, low_lines(racer_scan(pins), 0, 5), 0};
}
Inputs read_quizkid_racer(const Pins& pins, const Lines& lines) {
  Inputs in;
  in.in = static_cast<std::uint8_t>(~down(lines, racer_scan(pins), 0, 5) & 0x0F);
  return in;
}

CopGame make_quizkid_racer() {
  CopGame made;
  Game& game = made.game;
  game.id = "qkracera";
  game.name = "QuizKid Racer (later chip)";
  game.clock_hz = 700'000;
  game.cycles = 16;
  handhelds::add_quizkid_racer(game);
  made.chip = devices::Cop400Model::Cop420;
  made.program = {"cop420-npg_n", "23d1a1819e6ba552d8da83da2948af1cf5b13d5b"};
  made.wire = wire_quizkid_racer;
  made.read = read_quizkid_racer;
  return made;
}

// ---- Computerized Arcade ----

constexpr int kArcadeLines = 4;
constexpr int kRepeatLine = 4;

Outputs wire_computerized_arcade(const Pins& pins) {
  return {(~unsigned{pins.l} >> 4) & 7, pins.l & 0x0Fu, low_lines(pins.d, 0, kArcadeLines), loud(pins.so)};
}
Inputs read_computerized_arcade(const Pins& pins, const Lines& lines) {
  Inputs in;
  in.g = static_cast<std::uint8_t>(~down(lines, pins.d, 0, kArcadeLines) & 0x0F);
  in.l = static_cast<std::uint8_t>((pins.l & 0x7F) | (lines[kRepeatLine] == 0 ? 0x80 : 0));
  in.si = (pins.d & 8) != 0;
  return in;
}

CopGame make_computerized_arcade() {
  CopGame made;
  Game& game = made.game;
  game.id = "comparca";
  game.name = "Computerized Arcade (later chip)";
  game.clock_hz = 550'000;
  game.cycles = 4;
  game.grids = 3;
  game.share = 4;
  add_computerized_arcade(game, {.lamp = [](int pad) { return LampAt{pad / 4, pad % 4}; },
                                 .button = [](int pad) { return KeyAt{pad / 4, 1 << pad % 4}; },
                                 .repeat_2 = {kRepeatLine, 1},
                                 .space_2 = {3, 1},
                                 .start = {3, 8},
                                 .select = {3, 2},
                                 .play_2 = {3, 4}});
  made.chip = devices::Cop400Model::Cop420;
  made.program = {"cop421-upg_n.ic1", "68bc84a108476c41f91b882d24cb516ba72a8d99"};
  made.wire = wire_computerized_arcade;
  made.read = read_computerized_arcade;
  return made;
}

} // namespace

std::vector<const CopGame*> later_games() {
  static const CopGame kSpaceInvader = make_space_invader();
  static const CopGame kQuizkidRacer = make_quizkid_racer();
  static const CopGame kComputerizedArcade = make_computerized_arcade();
  return {&kSpaceInvader, &kQuizkidRacer, &kComputerizedArcade};
}

} // namespace vitrine::cores::cop400
