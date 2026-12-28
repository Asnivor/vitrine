// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_pic16.cpp (how the lights, buttons and loudspeakers are wired;
// BSD-3-Clause) and MAME @ db241df3f0 src/mame/layout/{drdunk, hccbaskb, rockpin, ttfball, us2pfball}.lay (where the
// lights and the print lie; CC0-1.0) Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables
// for Vitrine's own machine, with the buttons laid out anew.

// The sports.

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

// ---- Toytronic's Football, in both versions ----

// C5 says whether C0 to C4 are a figure and its point, for the CD4511 on the board, or three lights of the field.
[[nodiscard]] std::uint32_t football_lights(std::uint8_t c) {
  constexpr std::array<std::uint8_t, 16> kFigures = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7C, 0x07, 0x7F, 0x67};
  if ((c & 0x20) == 0) {
    return (~std::uint32_t{c} & 7) << 8;
  }
  const std::uint32_t point = (c & 0x10) == 0 ? 0x80 : 0;
  return kFigures[c & 0x0F] | point;
}
[[nodiscard]] std::uint32_t football_buttons(const Pins& pins, const Lines& lines) {
  constexpr std::uint32_t kAsked = 8;
  // four pins of B ask by going high, and C7 by going low
  const std::uint32_t asks = (pins.b & 3u) | ((pins.b >> 1) & 4u) | ((pins.b >> 4) & 8u) | ((~pins.c >> 3) & 0x10u);
  return (closed_on(lines, asks, 5) & kAsked) | (lines[5] & 7);
}

// ---- Rocket Pinball ----

constexpr Print kRocketPinballPrints[] = {
    {P::Disc, 2, 6, 20, 25, {217, 217, 217}},
    {P::Disc, 2.5, 6.5, 19, 24, {217, 76, 38}},
    {P::Box, 2, 19, 20, 31, {217, 217, 217}},
    {P::Box, 2.5, 19, 19, 30.5, {38, 89, 178}},
    {P::Box, 17.75, 24.5, 0.5, 25.2, {217, 217, 217}},
    {P::Box, 2.5, 17.7, 19, 1.8, {0, 0, 0}},
    {P::Disc, 3.5, 47.5, 2, 2, {204, 51, 51}},
    {P::Disc, 6.5, 47.5, 2, 2, {204, 51, 51}},
    {P::Box, 4.5, 47.5, 3, 2, {204, 51, 51}},
    {P::Disc, 3.7, 47.7, 1.6, 1.6, {217, 217, 217}},
    {P::Disc, 6.7, 47.7, 1.6, 1.6, {217, 217, 217}},
    {P::Box, 4.65, 47.7, 2.7, 1.6, {217, 217, 217}},
    {P::Disc, 12.5, 47.5, 2, 2, {204, 51, 51}},
    {P::Disc, 15.5, 47.5, 2, 2, {204, 51, 51}},
    {P::Box, 13.5, 47.5, 3, 2, {204, 51, 51}},
    {P::Disc, 12.7, 47.7, 1.6, 1.6, {217, 217, 217}},
    {P::Disc, 15.7, 47.7, 1.6, 1.6, {217, 217, 217}},
    {P::Box, 13.65, 47.7, 2.7, 1.6, {217, 217, 217}},
    {P::Text, 9, 25.2, 3, 2, {230, 230, 230}, "20"},
    {P::Text, 6, 33.2, 3, 2, {230, 230, 230}, "10"},
    {P::Text, 12, 33.2, 3, 2, {230, 230, 230}, "10"},
    {P::Text, 9, 41.2, 3, 2, {230, 230, 230}, "4"},
    {P::Disc, 9.5, 23.5, 2, 2, {230, 128, 51}},
    {P::Disc, 6.5, 31.5, 2, 2, {230, 230, 64}},
    {P::Disc, 12.5, 31.5, 2, 2, {230, 230, 64}},
    {P::Disc, 9.5, 39.5, 2, 2, {230, 128, 51}},
    {P::Text, 8, 10.5, 8, 2, {230, 230, 230}, "SCORE"},
    {P::Box, 6.75, 12.75, 10, 2.75, {0, 0, 0}},
    {P::Text, 5, 15.5, 14, 2, {230, 230, 230}, "PLAYER BALL"},
};
constexpr Lamp kRocketPinballLamps[] = {
    {2, 0, L::Digit, 9.5, 13, 1.5, 2.25},       {1, 0, L::Digit, 11, 13, 1.5, 2.25},
    {0, 0, L::Digit, 12.5, 13, 1.5, 2.25},      {3, 8, L::Disc, 3.92, 19.93, 1.15, 1.15},
    {4, 8, L::Disc, 6.92, 19.93, 1.15, 1.15},   {5, 8, L::Disc, 9.93, 19.93, 1.15, 1.15},
    {6, 8, L::Disc, 12.93, 19.93, 1.15, 1.15},  {7, 8, L::Disc, 15.93, 19.93, 1.15, 1.15},
    {8, 9, L::Disc, 18.93, 19.93, 1.15, 1.15},  {3, 9, L::Disc, 3.92, 23.93, 1.15, 1.15},
    {4, 9, L::Disc, 6.92, 23.93, 1.15, 1.15},   {5, 9, L::Disc, 9.93, 23.93, 1.15, 1.15},
    {6, 9, L::Disc, 12.93, 23.93, 1.15, 1.15},  {7, 9, L::Disc, 15.93, 23.93, 1.15, 1.15},
    {3, 10, L::Disc, 3.92, 27.93, 1.15, 1.15},  {4, 10, L::Disc, 6.92, 27.93, 1.15, 1.15},
    {5, 10, L::Disc, 9.93, 27.93, 1.15, 1.15},  {6, 10, L::Disc, 12.93, 27.93, 1.15, 1.15},
    {7, 10, L::Disc, 15.93, 27.93, 1.15, 1.15}, {8, 11, L::Disc, 18.93, 27.93, 1.15, 1.15},
    {3, 11, L::Disc, 3.92, 31.93, 1.15, 1.15},  {4, 11, L::Disc, 6.92, 31.93, 1.15, 1.15},
    {5, 11, L::Disc, 9.93, 31.93, 1.15, 1.15},  {6, 11, L::Disc, 12.93, 31.93, 1.15, 1.15},
    {7, 11, L::Disc, 15.93, 31.93, 1.15, 1.15}, {3, 12, L::Disc, 3.92, 35.92, 1.15, 1.15},
    {4, 12, L::Disc, 6.92, 35.92, 1.15, 1.15},  {5, 12, L::Disc, 9.93, 35.92, 1.15, 1.15},
    {6, 12, L::Disc, 12.93, 35.92, 1.15, 1.15}, {7, 12, L::Disc, 15.93, 35.92, 1.15, 1.15},
    {8, 13, L::Disc, 18.93, 35.92, 1.15, 1.15}, {3, 13, L::Disc, 3.92, 39.92, 1.15, 1.15},
    {4, 13, L::Disc, 6.92, 39.92, 1.15, 1.15},  {5, 13, L::Disc, 9.93, 39.92, 1.15, 1.15},
    {6, 13, L::Disc, 12.93, 39.92, 1.15, 1.15}, {7, 13, L::Disc, 15.93, 39.92, 1.15, 1.15},
    {3, 14, L::Disc, 3.92, 43.92, 1.15, 1.15},  {4, 14, L::Disc, 6.92, 43.92, 1.15, 1.15},
    {5, 14, L::Disc, 9.93, 43.92, 1.15, 1.15},  {6, 14, L::Disc, 12.93, 43.92, 1.15, 1.15},
    {7, 14, L::Disc, 15.93, 43.92, 1.15, 1.15}, {8, 15, L::Disc, 18.93, 43.92, 1.15, 1.15},
    {3, 15, L::Disc, 3.92, 47.92, 1.15, 1.15},  {4, 15, L::Disc, 6.92, 47.92, 1.15, 1.15},
    {5, 15, L::Disc, 9.93, 47.92, 1.15, 1.15},  {6, 15, L::Disc, 12.93, 47.92, 1.15, 1.15},
    {7, 15, L::Disc, 15.93, 47.92, 1.15, 1.15},
};
constexpr Scale kRocketPinballScale{16, 8, -80};

Outputs wire_rocket_pinball(const Pins& pins) {
  // two matrices: the score on A and B, the table on C and D
  const std::uint32_t grids = (~pins.a & 7u) | ((~pins.d & 0x3Fu) << 3);
  return {grids, (pins.b & 0x7Fu) | ((~pins.c & 0xFFu) << 8), 0, loud((pins.a & 8) != 0) - loud((pins.a & 16) != 0)};
}
std::uint32_t read_rocket_pinball(Port port, const Pins& /*pins*/, const Lines& lines) {
  return port == Port::A ? lines[0] : 0;
}

PicGame make_rocket_pinball() {
  PicGame made;
  Game& game = made.game;
  game.id = "rockpin";
  game.name = "Rocket Pinball";
  game.maker = "Tiger Electronics";
  game.clock_hz = 450'000;
  game.cycles = 4;
  game.grids = 9;
  game.share = 10;
  game.width = 400;
  game.height = 790;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{40, 42, 52}, {}, kRocketPinballScale, kRocketPinballPrints});
  };
  add_lamps(game.lights, kRocketPinballLamps, kRocketPinballScale);
  game.buttons = {
      key("Left Flipper", "Left, Z, Pad1 LB, Pad1 Left", 0, 64, 28, 722, 110, 48, "Flip", {198, 44, 38}, kWhite),
      key("Ball", "Space, Pad1 A", 0, 128, 150, 722, 100, 48, "Ball", {226, 190, 52}),
      key("Right Flipper", "Right, /, Pad1 RB, Pad1 Right", 0, 32, 262, 722, 110, 48, "Flip", {198, 44, 38}, kWhite),
  };
  made.chip = devices::Pic165xModel::Pic1650;
  made.label = "pic_1650a-110_69-11397";
  made.sha1 = "952feaff70fde53a9eda84c54704520d50749e78";
  made.counts = Counts::Cycles;
  made.wire = wire_rocket_pinball;
  made.read = read_rocket_pinball;
  return made;
}

// ---- Half Court Computer Basketball ----

constexpr Print kHalfCourtBasketballPrints[] = {
    {P::Box, 3.25, 0.8, 18.5, 24.95, {4, 4, 6}},
    {P::Box, 3.25, 5, 18.5, 20.7, {204, 204, 204}},
    {P::Box, 3.5, 5.5, 18, 20.2, {0, 0, 0}},
    {P::Box, 10, 5.25, 5, 7.25, {204, 204, 204}},
    {P::Box, 10.25, 5.5, 4.5, 7.25, {0, 0, 0}},
    {P::Disc, 11.25, 5.25, 2.5, 2.5, {204, 204, 204}},
    {P::Disc, 11.5, 5.5, 2, 2, {0, 0, 0}},
    {P::Box, 10.25, 5, 0.5, 1, {0, 0, 0}},
    {P::Box, 14.25, 5, 0.5, 1, {0, 0, 0}},
    {P::Disc, 10, 10, 5, 5, {204, 204, 204}},
    {P::Disc, 10.25, 10.25, 4.5, 4.5, {0, 0, 0}},
    {P::Box, 10.65, 9.5, 0.35, 3, {0, 0, 0}},
    {P::Box, 11.6, 9.5, 0.5, 3, {0, 0, 0}},
    {P::Box, 12.9, 9.5, 0.5, 3, {0, 0, 0}},
    {P::Box, 14, 9.5, 0.35, 3, {0, 0, 0}},
    {P::Box, 10.1, 12.25, 4.8, 0.25, {204, 204, 204}},
    {P::Box, 11.75, 11.75, 1.5, 1.5, {0, 0, 0}},
    {P::Text, 2.6, 3.75, 10, 1, {217, 217, 217}, "VISITOR"},
    {P::Text, 11, 3.75, 10, 1, {217, 217, 217}, "HOME"},
    {P::Text, 10, 1, 5, 1, {217, 217, 217}, "SCORE"},
};
constexpr Lamp kHalfCourtBasketballLamps[] = {
    {6, 0, L::Digit, 11, 2.5, 1.5, 2.25}, {5, 0, L::Digit, 12.5, 2.5, 1.5, 2.25},
    {0, 5, L::Disc, 12, 6, 1, 1},         {4, 0, L::Disc, 4, 8, 1, 1},
    {4, 1, L::Disc, 8, 8, 1, 1},          {4, 2, L::Disc, 12, 8, 1, 1},
    {4, 3, L::Disc, 16, 8, 1, 1},         {4, 4, L::Disc, 20, 8, 1, 1},
    {3, 0, L::Disc, 4, 12, 1, 1},         {3, 1, L::Disc, 8, 12, 1, 1},
    {3, 2, L::Disc, 12, 12, 1, 1},        {3, 3, L::Disc, 16, 12, 1, 1},
    {3, 4, L::Disc, 20, 12, 1, 1},        {2, 0, L::Disc, 4, 16, 1, 1},
    {2, 1, L::Disc, 8, 16, 1, 1},         {2, 2, L::Disc, 12, 16, 1, 1},
    {2, 3, L::Disc, 16, 16, 1, 1},        {2, 4, L::Disc, 20, 16, 1, 1},
    {1, 0, L::Disc, 4, 20, 1, 1},         {1, 1, L::Disc, 8, 20, 1, 1},
    {1, 2, L::Disc, 12, 20, 1, 1},        {1, 3, L::Disc, 16, 20, 1, 1},
    {1, 4, L::Disc, 20, 20, 1, 1},        {0, 0, L::Disc, 4, 24, 1, 1},
    {0, 1, L::Disc, 8, 24, 1, 1},         {0, 2, L::Disc, 12, 24, 1, 1},
    {0, 3, L::Disc, 16, 24, 1, 1},        {0, 4, L::Disc, 20, 24, 1, 1},
};
constexpr Scale kHalfCourtBasketballScale{20, -45, 0};

Outputs wire_half_court_basketball(const Pins& pins) {
  return {pins.b & 0x7Fu, ~pins.c & 0x7Fu, 0, loud((pins.b & 0x80) != 0)};
}
std::uint32_t read_half_court_basketball(Port port, const Pins& pins, const Lines& lines) {
  return port == Port::A ? (closed_on(lines, pins.b, 5) & 8) | (lines[5] & 4) : 0;
}

PicGame make_half_court_basketball() {
  PicGame made;
  Game& game = made.game;
  game.id = "hccbaskb";
  game.name = "Half Court Computer Basketball";
  game.maker = "Tiger Electronics";
  game.clock_hz = 800'000;
  game.cycles = 4;
  game.grids = 7;
  game.share = 7;
  game.width = 410;
  game.height = 715;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{150, 60, 36},
                        {"COMPUTER BASKETBALL", {205, 539}, 16},
                        kHalfCourtBasketballScale,
                        kHalfCourtBasketballPrints});
  };
  add_lamps(game.lights, kHalfCourtBasketballLamps, kHalfCourtBasketballScale);
  game.buttons = {
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 0, 8, 96, 565, 62, 44, "^"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 1, 8, 96, 657, 62, 44, "V"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 2, 8, 30, 611, 62, 44, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 3, 8, 162, 611, 62, 44, ">"),
      round_key("Shoot", "Space, Pad1 A", 4, 8, 296, 585, 82, "Shoot", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 5, 0}, {"2", 5, 4}}, 304, 691, 70, 16),
  };
  made.chip = devices::Pic165xModel::Pic1655;
  made.label = "69-11557";
  made.sha1 = "1933f87f82c4c53f953534dba7757c9afc52d5bc";
  made.counts = Counts::PortB0;
  made.wire = wire_half_court_basketball;
  made.read = read_half_court_basketball;
  return made;
}

// ---- Dr. Dunk ----

constexpr Print kDrDunkPrints[] = {
    {P::Box, 3.25, -2.6, 18.5, 24.5, {4, 4, 6}},
    {P::Box, 3.25, 5, 18.5, 16.9, {204, 204, 204}},
    {P::Box, 3.5, 5.5, 18, 16.4, {0, 0, 0}},
    {P::Box, 10, 5.25, 5, 7.25, {204, 204, 204}},
    {P::Box, 9, 7.5, 7, 0.25, {204, 204, 204}},
    {P::Box, 9, 8.75, 7, 0.25, {204, 204, 204}},
    {P::Box, 9, 10, 7, 0.25, {204, 204, 204}},
    {P::Box, 10.25, 5.5, 4.5, 7.25, {0, 0, 0}},
    {P::Disc, 10, 10, 5, 5, {204, 204, 204}},
    {P::Disc, 10.25, 10.25, 4.5, 4.5, {0, 0, 0}},
    {P::Box, 10.85, 9.5, 0.35, 3, {0, 0, 0}},
    {P::Box, 12.25, 9.5, 0.5, 3, {0, 0, 0}},
    {P::Box, 13.8, 9.5, 0.35, 3, {0, 0, 0}},
    {P::Box, 10.1, 12.25, 4.8, 0.25, {204, 204, 204}},
    {P::Box, 9, 1, 7, 0.25, {204, 204, 204}},
    {P::Disc, 10.75, 2, 3.5, 2, {204, 204, 204}},
    {P::Disc, 11, 2.25, 3, 1.5, {0, 0, 0}},
    {P::Text, 4, -1.6, 6, 1, {216, 216, 216}, "HOME"},
    {P::Text, 15, -1.6, 6, 1, {216, 216, 216}, "VISITOR"},
};
constexpr Lamp kDrDunkLamps[] = {
    {5, 0, L::Digit, 11, -2, 1.5, 2.25}, {4, 0, L::Digit, 12.5, -2, 1.5, 2.25}, {0, 5, L::Disc, 12, 2.5, 1, 1},
    {3, 0, L::Disc, 4, 6, 1, 1},         {3, 1, L::Disc, 8, 6, 1, 1},           {3, 2, L::Disc, 12, 6, 1, 1},
    {3, 3, L::Disc, 16, 6, 1, 1},        {3, 4, L::Disc, 20, 6, 1, 1},          {2, 0, L::Disc, 4, 10.75, 1, 1},
    {2, 1, L::Disc, 8, 10.75, 1, 1},     {2, 2, L::Disc, 12, 10.75, 1, 1},      {2, 3, L::Disc, 16, 10.75, 1, 1},
    {2, 4, L::Disc, 20, 10.75, 1, 1},    {1, 0, L::Disc, 4, 15.5, 1, 1},        {1, 1, L::Disc, 8, 15.5, 1, 1},
    {1, 2, L::Disc, 12, 15.5, 1, 1},     {1, 3, L::Disc, 16, 15.5, 1, 1},       {1, 4, L::Disc, 20, 15.5, 1, 1},
    {0, 0, L::Disc, 4, 20.25, 1, 1},     {0, 1, L::Disc, 8, 20.25, 1, 1},       {0, 2, L::Disc, 12, 20.25, 1, 1},
    {0, 3, L::Disc, 16, 20.25, 1, 1},    {0, 4, L::Disc, 20, 20.25, 1, 1},
};
constexpr Scale kDrDunkScale{20, -45, 68};

Outputs wire_dr_dunk(const Pins& pins) { return {pins.b & 0x3Fu, ~pins.c & 0x7Fu, 0, loud((pins.c & 0x80) != 0)}; }
std::uint32_t read_dr_dunk(Port port, const Pins& pins, const Lines& lines) {
  return port == Port::A ? (closed_on(lines, pins.b, 5) & 8) | (lines[5] & 4) : 0;
}

PicGame make_dr_dunk() {
  PicGame made;
  Game& game = made.game;
  game.id = "drdunk";
  game.name = "Dr. Dunk";
  game.maker = "Kmart";
  game.clock_hz = 800'000;
  game.cycles = 4;
  game.grids = 7;
  game.share = 7;
  game.width = 410;
  game.height = 706;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{30, 72, 140}, {"DR. DUNK", {205, 530}, 16}, kDrDunkScale, kDrDunkPrints});
  };
  add_lamps(game.lights, kDrDunkLamps, kDrDunkScale);
  game.buttons = {
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 0, 8, 96, 556, 62, 44, "^"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 1, 8, 96, 648, 62, 44, "V"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 2, 8, 30, 602, 62, 44, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 3, 8, 162, 602, 62, 44, ">"),
      round_key("Shoot", "Space, Pad1 A", 4, 8, 296, 576, 82, "Shoot", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 5, 0}, {"2", 5, 4}}, 304, 682, 70, 16),
  };
  made.chip = devices::Pic165xModel::Pic1655;
  made.label = "pic_1655a-051";
  made.sha1 = "7055e32846c913e68f7d35f279cd537f6325f4f2";
  made.counts = Counts::PortB0;
  made.wire = wire_dr_dunk;
  made.read = read_dr_dunk;
  return made;
}

// ---- Football (1655A-033) ----

constexpr Print kFootballPrints[] = {
    {P::Box, 0, -2, 183, 111, {26, 128, 51}},
    {P::Box, 2, 0, 179, 48, {204, 204, 204}},
    {P::Box, 4, 11, 175, 26, {0, 0, 0}},
    {P::Box, 58, 1, 2, 46, {204, 204, 204}},
    {P::Box, 123, 1, 2, 46, {204, 204, 204}},
    {P::Text, 6, 1, 50, 9, {178, 51, 76}, "DOWN"},
    {P::Text, 59.5, 1, 64, 9, {178, 51, 76}, "FIELD POSITION"},
    {P::Text, 127.5, 1, 48, 9, {178, 51, 76}, "YARDS TO GO"},
    {P::Text, 6, 38, 50, 9, {178, 51, 76}, "HOME"},
    {P::Text, 56.5, 38, 70, 9, {178, 51, 76}, "TIME REMAINING"},
    {P::Text, 126.5, 38, 50, 9, {178, 51, 76}, "VISITOR"},
    {P::Box, 0, 53, 183, 54, {204, 204, 204}},
    {P::Box, 2, 55, 19, 50, {0, 0, 0}},
    {P::Box, 22, 55, 19, 50, {0, 0, 0}},
    {P::Box, 42, 55, 19, 50, {0, 0, 0}},
    {P::Box, 62, 55, 19, 50, {0, 0, 0}},
    {P::Box, 82, 55, 19, 50, {0, 0, 0}},
    {P::Box, 102, 55, 19, 50, {0, 0, 0}},
    {P::Box, 122, 55, 19, 50, {0, 0, 0}},
    {P::Box, 142, 55, 19, 50, {0, 0, 0}},
    {P::Box, 162, 55, 19, 50, {0, 0, 0}},
    {P::Box, 0, 71, 183, 1, {204, 204, 204}},
    {P::Box, 0, 88, 183, 1, {204, 204, 204}},
    {P::Box, 3.5, 56, 16, 48, {0, 0, 0}},
    {P::Box, 23.5, 56, 16, 48, {0, 0, 0}},
    {P::Box, 43.5, 56, 16, 48, {0, 0, 0}},
    {P::Box, 63.5, 56, 16, 48, {0, 0, 0}},
    {P::Box, 83.5, 56, 16, 48, {0, 0, 0}},
    {P::Box, 103.5, 56, 16, 48, {0, 0, 0}},
    {P::Box, 123.5, 56, 16, 48, {0, 0, 0}},
    {P::Box, 143.5, 56, 16, 48, {0, 0, 0}},
    {P::Box, 163.5, 56, 16, 48, {0, 0, 0}},
};
constexpr Lamp kFootballLamps[] = {
    {7, 0, L::DigitAndPoint, 21, 16, 12, 16},  {6, 0, L::DigitAndPoint, 37, 16, 12, 16},
    {5, 0, L::DigitAndPoint, 69, 16, 12, 16},  {4, 0, L::DigitAndPoint, 85, 16, 12, 16},
    {3, 0, L::DigitAndPoint, 101, 16, 12, 16}, {1, 0, L::DigitAndPoint, 133, 16, 12, 16},
    {0, 0, L::DigitAndPoint, 149, 16, 12, 16}, {8, 8, L::Box, 7, 61.4, 9, 3.2},
    {8, 9, L::Box, 7, 78.4, 9, 3.2},           {8, 10, L::Box, 7, 95.4, 9, 3.2},
    {7, 8, L::Box, 27, 61.4, 9, 3.2},          {7, 9, L::Box, 27, 78.4, 9, 3.2},
    {7, 10, L::Box, 27, 95.4, 9, 3.2},         {6, 8, L::Box, 47, 61.4, 9, 3.2},
    {6, 9, L::Box, 47, 78.4, 9, 3.2},          {6, 10, L::Box, 47, 95.4, 9, 3.2},
    {5, 8, L::Box, 67, 61.4, 9, 3.2},          {5, 9, L::Box, 67, 78.4, 9, 3.2},
    {5, 10, L::Box, 67, 95.4, 9, 3.2},         {4, 8, L::Box, 87, 61.4, 9, 3.2},
    {4, 9, L::Box, 87, 78.4, 9, 3.2},          {4, 10, L::Box, 87, 95.4, 9, 3.2},
    {3, 8, L::Box, 107, 61.4, 9, 3.2},         {3, 9, L::Box, 107, 78.4, 9, 3.2},
    {3, 10, L::Box, 107, 95.4, 9, 3.2},        {2, 8, L::Box, 127, 61.4, 9, 3.2},
    {2, 9, L::Box, 127, 78.4, 9, 3.2},         {2, 10, L::Box, 127, 95.4, 9, 3.2},
    {1, 8, L::Box, 147, 61.4, 9, 3.2},         {1, 9, L::Box, 147, 78.4, 9, 3.2},
    {1, 10, L::Box, 147, 95.4, 9, 3.2},        {0, 8, L::Box, 167, 61.4, 9, 3.2},
    {0, 9, L::Box, 167, 78.4, 9, 3.2},         {0, 10, L::Box, 167, 95.4, 9, 3.2},
};
constexpr Scale kFootballScale{4.05, 20, 24};

Outputs wire_football(const Pins& pins) {
  return {pins.b | ((std::uint32_t{pins.c} << 1) & 0x100u), football_lights(pins.c), 0,
          loud((pins.c & 0x40) != 0 && pins.tone)};
}
std::uint32_t read_football(Port port, const Pins& pins, const Lines& lines) {
  return port == Port::A ? football_buttons(pins, lines) : 0;
}

PicGame make_football() {
  PicGame made;
  Game& game = made.game;
  game.id = "ttfball";
  game.name = "Football (1655A-033)";
  game.maker = "Toytronic";
  game.clock_hz = 550'000;
  game.cycles = 4;
  game.grids = 9;
  game.share = 9;
  game.width = 780;
  game.height = 690;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{34, 40, 34}, {"FOOTBALL", {390, 486}, 20}, kFootballScale, kFootballPrints});
  };
  add_lamps(game.lights, kFootballLamps, kFootballScale);
  game.buttons = {
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 1, 8, 110, 508, 66, 48, "^"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 0, 8, 110, 612, 66, 48, "V"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 2, 8, 40, 560, 66, 48, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 3, 8, 180, 560, 66, 48, ">"),
      round_key("Kick", "Space, Pad1 A", 4, 8, 640, 530, 86, "Kick", {198, 44, 38}, kWhite),
      key("Status", "S, Pad1 Back", 5, 1, 300, 540, 84, 48, "Status", {226, 190, 52}),
      key("Score", "C, Pad1 Start", 5, 2, 398, 540, 84, 48, "Score", {226, 190, 52}),
  };
  game.switches = {
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 5, 0}, {"2", 5, 4}}, 356, 640, 80, 16),
  };
  made.chip = devices::Pic165xModel::Pic1655;
  made.label = "pic_1655a-033";
  made.sha1 = "f7fe464663c56e2181a31a1dc5f1f5239df57bed";
  made.counts = Counts::PortB0;
  made.sound = Sound::Gated;
  made.wire = wire_football;
  made.read = read_football;
  return made;
}

// ---- Football (1655-024) ----

constexpr Scale kFootballFirstScale{4.05, 20, 24};

Outputs wire_football_first(const Pins& pins) {
  return {pins.b | ((std::uint32_t{pins.c} << 1) & 0x100u), football_lights(pins.c), 0, loud((pins.c & 0x40) != 0)};
}
std::uint32_t read_football_first(Port port, const Pins& pins, const Lines& lines) {
  return port == Port::A ? football_buttons(pins, lines) : 0;
}

PicGame make_football_first() {
  PicGame made;
  Game& game = made.game;
  game.id = "ttfballa";
  game.name = "Football (1655-024)";
  game.maker = "Toytronic";
  game.clock_hz = 500'000;
  game.cycles = 4;
  game.grids = 9;
  game.share = 9;
  game.width = 780;
  game.height = 690;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{34, 40, 34}, {"FOOTBALL", {390, 486}, 20}, kFootballFirstScale, kFootballPrints});
  };
  add_lamps(game.lights, kFootballLamps, kFootballFirstScale);
  game.buttons = {
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 3, 8, 40, 516, 80, 56, "^"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 2, 8, 40, 592, 80, 56, "V"),
      key("Forward", "F, Pad1 Right, Pad1 LStickRight, Pad1 B", 1, 8, 600, 530, 130, 52, "Forward"),
      key("Kick", "Space, Pad1 A", 0, 8, 600, 600, 130, 52, "Kick", {198, 44, 38}, kWhite),
      key("Status", "S, Pad1 Back", 5, 1, 300, 540, 84, 48, "Status", {226, 190, 52}),
      key("Score", "C, Pad1 Start", 5, 2, 398, 540, 84, 48, "Score", {226, 190, 52}),
  };
  game.switches = {
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"1", 5, 0}, {"2", 5, 4}}, 356, 640, 80, 16),
  };
  made.chip = devices::Pic165xModel::Pic1655;
  made.label = "pic_1655-024";
  made.sha1 = "ef72759f20b5a99e0366863caad1e26be114263f";
  made.counts = Counts::PortB0;
  made.wire = wire_football_first;
  made.read = read_football_first;
  return made;
}

// ---- Electronic 2-Player Football ----

constexpr Print kTwoPlayerFootballPrints[] = {
    {P::Box, -9, -125, 358, 45, {26, 51, 128}},
    {P::Text, -8, -124, 120, 19, {230, 230, 230}, "DOWN"},
    {P::Text, 110, -124, 120, 19, {230, 230, 230}, "FIELD POS."},
    {P::Text, 228, -124, 120, 19, {230, 230, 230}, "YARDS TO GO"},
    {P::Text, -8, -101, 120, 19, {230, 230, 230}, "HOME"},
    {P::Text, 110, -101, 120, 19, {230, 230, 230}, "TIME LEFT"},
    {P::Text, 228, -101, 120, 19, {230, 230, 230}, "VISITOR"},
    {P::Box, -9, -104, 358, 2, {204, 204, 204}},
    {P::Box, -9, -76, 358, 24, {51, 153, 76}},
    {P::Text, -9, -75.9, 10, 14, {230, 230, 230}, "H"},
    {P::Text, 339, -75.9, 10, 14, {230, 230, 230}, "V"},
    {P::Text, -8, -63, 16, 6, {230, 230, 230}, "PLAY"},
    {P::Text, 332, -63, 16, 6, {230, 230, 230}, "PLAY"},
    {P::Text, 27, -75.5, 60, 19, {230, 230, 230}, "50 >"},
    {P::Text, 253, -75.5, 60, 19, {230, 230, 230}, "< 50"},
    {P::Disc, 7, -73, 15, 15, {0, 0, 0}},
    {P::Disc, 318, -73, 15, 15, {0, 0, 0}},
    {P::Box, -9, 111, 358, 24, {51, 153, 76}},
    {P::Text, -5, 114.5, 100, 19, {230, 230, 230}, "OFFENSE"},
    {P::Text, 245, 114.5, 100, 19, {230, 230, 230}, "DEFENSE"},
    {P::Box, -9, -55, 358, 4, {204, 204, 204}},
    {P::Box, -9, 110, 358, 4, {204, 204, 204}},
    {P::Box, -9, -52, 4, 163, {204, 204, 204}},
    {P::Box, 37, -52, 2, 163, {204, 204, 204}},
    {P::Box, 81, -52, 2, 163, {204, 204, 204}},
    {P::Box, 125, -52, 2, 163, {204, 204, 204}},
    {P::Box, 169, -52, 2, 163, {204, 204, 204}},
    {P::Box, 213, -52, 2, 163, {204, 204, 204}},
    {P::Box, 257, -52, 2, 163, {204, 204, 204}},
    {P::Box, 301, -52, 2, 163, {204, 204, 204}},
    {P::Box, 345, -52, 4, 163, {204, 204, 204}},
    {P::Box, -8, 2, 4, 1, {204, 204, 204}},
    {P::Box, -8, 29, 4, 1, {204, 204, 204}},
    {P::Box, -8, 56, 4, 1, {204, 204, 204}},
    {P::Box, 36, 2, 4, 1, {204, 204, 204}},
    {P::Box, 36, 29, 4, 1, {204, 204, 204}},
    {P::Box, 36, 56, 4, 1, {204, 204, 204}},
    {P::Box, 80, 2, 4, 1, {204, 204, 204}},
    {P::Box, 80, 29, 4, 1, {204, 204, 204}},
    {P::Box, 80, 56, 4, 1, {204, 204, 204}},
    {P::Box, 124, 2, 4, 1, {204, 204, 204}},
    {P::Box, 124, 29, 4, 1, {204, 204, 204}},
    {P::Box, 124, 56, 4, 1, {204, 204, 204}},
    {P::Box, 168, 2, 4, 1, {204, 204, 204}},
    {P::Box, 168, 29, 4, 1, {204, 204, 204}},
    {P::Box, 168, 56, 4, 1, {204, 204, 204}},
    {P::Box, 212, 2, 4, 1, {204, 204, 204}},
    {P::Box, 212, 29, 4, 1, {204, 204, 204}},
    {P::Box, 212, 56, 4, 1, {204, 204, 204}},
    {P::Box, 256, 2, 4, 1, {204, 204, 204}},
    {P::Box, 256, 29, 4, 1, {204, 204, 204}},
    {P::Box, 256, 56, 4, 1, {204, 204, 204}},
    {P::Box, 300, 2, 4, 1, {204, 204, 204}},
    {P::Box, 300, 29, 4, 1, {204, 204, 204}},
    {P::Box, 300, 56, 4, 1, {204, 204, 204}},
    {P::Box, 344, 2, 4, 1, {204, 204, 204}},
    {P::Box, 344, 29, 4, 1, {204, 204, 204}},
    {P::Box, 344, 56, 4, 1, {204, 204, 204}},
};
constexpr Lamp kTwoPlayerFootballLamps[] = {
    {8, 8, L::Disc, 8.2, -71.8, 12.6, 12.6}, {9, 8, L::Disc, 319.2, -71.8, 12.6, 12.6},
    {0, 0, L::Digit, -5, 0, 42, 59},         {1, 0, L::Digit, 39, 0, 42, 59},
    {2, 0, L::Digit, 83, 0, 42, 59},         {3, 0, L::Digit, 127, 0, 42, 59},
    {4, 0, L::Digit, 171, 0, 42, 59},        {5, 0, L::Digit, 215, 0, 42, 59},
    {6, 0, L::Digit, 259, 0, 42, 59},        {7, 0, L::Digit, 303, 0, 42, 59},
};
constexpr Scale kTwoPlayerFootballScale{2.1, 38.9, 278.5};

Outputs wire_two_player_football(const Pins& pins) {
  return {(~pins.d & 0xFFu) | ((std::uint32_t{pins.a} << 6) & 0x300u), (pins.c & 0x7Fu) | 0x100, 0,
          loud((pins.c & 0x80) != 0)};
}
std::uint32_t read_two_player_football(Port port, const Pins& pins, const Lines& lines) {
  constexpr std::uint32_t kButtons = 3;
  constexpr std::uint32_t kSwitches = 0xF0;
  if (port == Port::A) {
    return (closed_on(lines, ~std::uint32_t{pins.b}, 4) & kButtons) | (lines[4] & kSwitches);
  }
  return port == Port::B ? lines[5] : 0;
}

PicGame make_two_player_football() {
  PicGame made;
  Game& game = made.game;
  game.id = "us2pfball";
  game.name = "Electronic 2-Player Football";
  game.maker = "U.S. Games";
  game.clock_hz = 800'000;
  game.cycles = 4;
  game.grids = 10;
  game.share = 9;
  game.width = 790;
  game.height = 718;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{24, 34, 70}, {}, kTwoPlayerFootballScale, kTwoPlayerFootballPrints});
  };
  add_lamps(game.lights, kTwoPlayerFootballLamps, kTwoPlayerFootballScale);
  game.buttons = {
      key("P2 Up", "W, Pad2 Up, Pad2 LStickUp", 2, 2, 92, 566.2, 58, 42, "^"),
      key("P2 Down", "S, Pad2 Down, Pad2 LStickDown", 1, 2, 92, 658.2, 58, 42, "V"),
      key("P2 Left", "A, Pad2 Left, Pad2 LStickLeft", 0, 2, 30, 612.2, 58, 42, "<"),
      key("P2 Right", "D, Pad2 Right, Pad2 LStickRight", 3, 2, 154, 612.2, 58, 42, ">"),
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 1, 1, 642, 566.2, 58, 42, "^"),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 2, 1, 642, 658.2, 58, 42, "V"),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 3, 1, 580, 612.2, 58, 42, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 1, 704, 612.2, 58, 42, ">"),
      key("Kick/Pass", "Space, Pad1 A", 4, 128, 470, 576.2, 92, 48, "K / P", {198, 44, 38}, kWhite),
      key("Status/Score", "C, Pad1 Start", 5, 128, 350, 576.2, 92, 48, "S", {226, 190, 52}),
  };
  game.switches = {
      slide("Players Switch", "3, Pad1 Back, Pad1 LB", "Players", {{"1", 4, 0}, {"2", 4, 16}}, 250, 676.2, 70, 16),
      slide("Skill Switch", "G, Pad1 LT", "Skill level", {{"College", 4, 0}, {"Pro", 4, 32}}, 362, 676.2, 90, 16),
      slide("Play Selector", "B, Pad1 X", "Play", {{"Run", 4, 0}, {"Pass", 4, 64}}, 490, 676.2, 70, 16),
  };
  made.chip = devices::Pic165xModel::Pic1650;
  made.label = "pic_1650a-144";
  made.sha1 = "33f89c79e7e090710681dffe09eddaf66b5cb794";
  made.counts = Counts::Cycles;
  made.wire = wire_two_player_football;
  made.read = read_two_player_football;
  return made;
}

} // namespace

std::vector<const PicGame*> sport_games() {
  static const PicGame kRocketPinball = make_rocket_pinball();
  static const PicGame kHalfCourtBasketball = make_half_court_basketball();
  static const PicGame kDrDunk = make_dr_dunk();
  static const PicGame kFootball = make_football();
  static const PicGame kFootballFirst = make_football_first();
  static const PicGame kTwoPlayerFootball = make_two_player_football();
  return {&kRocketPinball, &kHalfCourtBasketball, &kDrDunk, &kFootball, &kFootballFirst, &kTwoPlayerFootball};
}

} // namespace vitrine::cores::pic165x
