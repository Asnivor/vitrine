// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_tms1k.cpp (how the lights, buttons and loudspeakers are wired;
// BSD-3-Clause) and MAME @ db241df3f0 src/mame/layout/*.lay (where the lights and the print lie; CC0-1.0), of matchnum,
// eleciq, phpball, strobe, starwlb, pbmastm, astro, monkeysee, subwars, ebknight, zodiac, esbattle, blastit, qfire,
// gpoker.
//
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for Vitrine's own machine, with
// the buttons laid out anew.

// Games of quick hands and of thought, pinball, and machines that know the stars.

#include "cores/handhelds/faces.h"
#include "cores/handhelds/shapes.h"
#include "cores/tms1000/games/games.h"

#include <bit>
#include <cstdint>
#include <vector>

namespace vitrine::cores::tms1000 {
namespace {

using namespace handhelds;
using Model = devices::Tms1000Model;
using P = Print::Shape;
using L = Lamp::Shape;
using Power = Button::Power;

// The line of the buttons that are wired to the supply: the program sees them whatever it asks for.
constexpr int kAlwaysRead = 19;

// A button that also switches the game on or off.
[[nodiscard]] Button with_power(Button button, Power power) {
  button.power = power;
  return button;
}

// ---- Match Number ----

constexpr Print kMatchNumberPrints[] = {
    {P::Box, -0.4, 16.6, 41.8, 13.4, {230, 230, 230}},
    {P::Box, 1, 18, 39, 11, {0, 0, 0}},
    {P::Text, 15.25, 20, 10.5, 3, {230, 102, 26}, "MATCH"},
    {P::Text, 15.25, 23, 10.5, 3, {230, 102, 26}, "NUMBER"},
    {P::Text, 0.25, 35, 10.5, 2, {204, 204, 204}, "ERROR"},
    {P::Text, 15.25, 35, 10.5, 2, {204, 204, 204}, "CHANGE"},
    {P::Text, 30.25, 35, 10.5, 2, {204, 204, 204}, "4 REMAINING"},
};
constexpr Lamp kMatchNumberLamps[] = {
    {1, 0, L::Digit, 2, 19, 6, 9},   {0, 0, L::Digit, 8, 19, 6, 9},  {3, 0, L::Digit, 27, 19, 6, 9},
    {2, 0, L::Digit, 33, 19, 6, 9},  {1, 7, L::Disc, 4.5, 32, 2, 2}, {3, 7, L::Disc, 19.5, 32, 2, 2},
    {2, 7, L::Disc, 34.5, 32, 2, 2},
};
constexpr Scale kMatchNumberScale{10.78, 19.1, -168.9};

Game::Outputs wire_match_number(std::uint32_t r, std::uint32_t o) {
  return {r & 0x0F, o & 0xFF, ((r >> 3) & 7) | ((r >> 5) & 0x38), two_pin_speaker((r & 0x40) != 0, (r & 0x80) != 0)};
}

TiGame make_match_number() {
  TiGame made;
  Game& game = made.game;
  game.id = "matchnum";
  game.name = "Match Number";
  game.maker = "A-One";
  game.clock_hz = 325'000;
  game.cycles = kPeriods;
  game.grids = 4;
  game.share = 6;
  game.width = 480;
  game.height = 900;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) { draw_face(surface, {{224, 110, 30}, {}, kMatchNumberScale, kMatchNumberPrints}); };
  add_lamps(game.lights, kMatchNumberLamps, kMatchNumberScale);
  game.buttons = {
      key("Square 1", "1, Pad1 X", 5, 8, 19, 290, 103, 92, "1"),
      key("Square 2", "2, Pad1 Y", 5, 4, 132, 290, 103, 92, "2"),
      key("Square 3", "3, Pad1 B", 5, 2, 245, 290, 103, 92, "3"),
      key("Square 4", "4, Pad1 A", 5, 1, 358, 290, 103, 92, "4"),
      key("Square 5", "Q, Pad1 LB", 4, 8, 19, 390, 103, 92, "5"),
      key("Square 6", "W, Pad1 RB", 4, 4, 132, 390, 103, 92, "6"),
      key("Square 7", "E, Pad1 LT", 4, 2, 245, 390, 103, 92, "7"),
      key("Square 8", "R, Pad1 RT", 4, 1, 358, 390, 103, 92, "8"),
      key("Square 9", "A, Pad1 Left", 3, 8, 19, 490, 103, 92, "9"),
      key("Square 10", "S, Pad1 Up", 3, 4, 132, 490, 103, 92, "10"),
      key("Square 11", "D, Pad1 Down", 3, 2, 245, 490, 103, 92, "11"),
      key("Square 12", "F, Pad1 Right", 3, 1, 358, 490, 103, 92, "12"),
      key("Square 13", "Z, Pad1 LStick", 0, 8, 19, 590, 103, 92, "13"),
      key("Square 14", "X, Pad1 RStick", 0, 4, 132, 590, 103, 92, "14"),
      key("Square 15", "C, Pad1 RStickLeft", 0, 2, 245, 590, 103, 92, "15"),
      key("Square 16", "V, Pad1 RStickUp", 0, 1, 358, 590, 103, 92, "16"),
      key("Square 17", "T, Pad1 RStickRight", 1, 8, 19, 690, 103, 92, "17"),
      key("Square 18", "Y, Pad1 RStickDown", 1, 4, 132, 690, 103, 92, "18"),
      key("Square 19", "U, Pad1 Start", 1, 2, 245, 690, 103, 92, "19"),
      key("Square 20", "I, Pad1 Back", 1, 1, 358, 690, 103, 92, "20"),
      key("Change Players", "Space, Return", 2, 4, 330, 816, 120, 60, "Change", {60, 150, 72}, kWhite),
  };
  game.switches = {
      slide("Players", "P", "Players", {{"1", 2, 8}, {"2", 2, 0}}, 50, 846, 90, 16),
  };
  made.chip = Model::Tms1000;
  made.program = {"mp0163", 1024, "b1d4d8ea563e97ef378b42c44cb3ea4eb6abe0d2"};
  made.output_array = {"tms1000_matchnum_output.pla", 365, "bcec28bf25dc8c81d08851ad8a3f4e89f413017a"};
  made.wire = wire_match_number;
  return made;
}

// ---- Electronic I.Q. ----

constexpr Print kElectronicIqPrints[] = {
    {P::Text, 17.5, 2.75, 6, 1.5, {217, 217, 217}, "TIME"},
    {P::Box, 11, 1.25, 7, 4.5, {204, 204, 204}},
    {P::Box, 11.25, 1.5, 6.5, 4, {0, 0, 0}},
    {P::Box, 1.4, 6.25, 26.6, 16.55, {204, 204, 204}},
    {P::Box, 1.4, 6.5, 26.35, 16.25, {0, 0, 0}},
    {P::Text, 3, 6.75, 3, 1.5, {217, 217, 217}, "A"},
    {P::Text, 7, 6.75, 3, 1.5, {217, 217, 217}, "B"},
    {P::Text, 11, 6.75, 3, 1.5, {217, 217, 217}, "C"},
    {P::Text, 15, 6.75, 3, 1.5, {217, 217, 217}, "D"},
    {P::Text, 19, 6.75, 3, 1.5, {217, 217, 217}, "E"},
    {P::Text, 23, 6.75, 3, 1.5, {217, 217, 217}, "F"},
    {P::Text, 1, 8.7, 3, 1.5, {217, 217, 217}, "1"},
    {P::Text, 1, 11.7, 3, 1.5, {217, 217, 217}, "2"},
    {P::Text, 1, 14.7, 3, 1.5, {217, 217, 217}, "3"},
    {P::Text, 1, 17.7, 3, 1.5, {217, 217, 217}, "4"},
    {P::Text, 1, 20.7, 3, 1.5, {217, 217, 217}, "5"},
    {P::Text, 25, 8.7, 3, 1.5, {217, 217, 217}, "1"},
    {P::Text, 25, 11.7, 3, 1.5, {217, 217, 217}, "2"},
    {P::Text, 25, 14.7, 3, 1.5, {217, 217, 217}, "3"},
    {P::Text, 25, 17.7, 3, 1.5, {217, 217, 217}, "4"},
    {P::Text, 25, 20.7, 3, 1.5, {217, 217, 217}, "5"},
};
constexpr Lamp kElectronicIqLamps[] = {
    {8, 0, L::Digit, 12.5, 2, 2, 3},       {7, 0, L::Digit, 14.5, 2, 2, 3},       {1, 6, L::Disc, 3.9, 8.9, 1.2, 1.2},
    {2, 6, L::Disc, 7.9, 8.9, 1.2, 1.2},   {3, 6, L::Disc, 11.9, 8.9, 1.2, 1.2},  {4, 6, L::Disc, 15.9, 8.9, 1.2, 1.2},
    {5, 6, L::Disc, 19.9, 8.9, 1.2, 1.2},  {6, 6, L::Disc, 23.9, 8.9, 1.2, 1.2},  {1, 5, L::Disc, 3.9, 11.9, 1.2, 1.2},
    {2, 5, L::Disc, 7.9, 11.9, 1.2, 1.2},  {3, 5, L::Disc, 11.9, 11.9, 1.2, 1.2}, {4, 5, L::Disc, 15.9, 11.9, 1.2, 1.2},
    {5, 5, L::Disc, 19.9, 11.9, 1.2, 1.2}, {6, 5, L::Disc, 23.9, 11.9, 1.2, 1.2}, {1, 4, L::Disc, 3.9, 14.9, 1.2, 1.2},
    {2, 4, L::Disc, 7.9, 14.9, 1.2, 1.2},  {3, 4, L::Disc, 11.9, 14.9, 1.2, 1.2}, {4, 4, L::Disc, 15.9, 14.9, 1.2, 1.2},
    {5, 4, L::Disc, 19.9, 14.9, 1.2, 1.2}, {6, 4, L::Disc, 23.9, 14.9, 1.2, 1.2}, {1, 1, L::Disc, 3.9, 17.9, 1.2, 1.2},
    {2, 1, L::Disc, 7.9, 17.9, 1.2, 1.2},  {3, 1, L::Disc, 11.9, 17.9, 1.2, 1.2}, {4, 1, L::Disc, 15.9, 17.9, 1.2, 1.2},
    {5, 1, L::Disc, 19.9, 17.9, 1.2, 1.2}, {6, 1, L::Disc, 23.9, 17.9, 1.2, 1.2}, {1, 0, L::Disc, 3.9, 20.9, 1.2, 1.2},
    {2, 0, L::Disc, 7.9, 20.9, 1.2, 1.2},  {3, 0, L::Disc, 11.9, 20.9, 1.2, 1.2}, {4, 0, L::Disc, 15.9, 20.9, 1.2, 1.2},
    {5, 0, L::Disc, 19.9, 20.9, 1.2, 1.2}, {6, 0, L::Disc, 23.9, 20.9, 1.2, 1.2},
};
constexpr Scale kElectronicIqScale{16.89, -8.3, -0.1};

Game::Outputs wire_electronic_iq(std::uint32_t r, std::uint32_t o) {
  return {r & 0x1FE, o & 0x7F, ((r >> 1) & 0x3F) | ((r >> 3) & 0x40), binary_speaker(r & 0x1)};
}

TiGame make_electronic_iq() {
  TiGame made;
  Game& game = made.game;
  game.id = "eleciq";
  game.name = "Electronic I.Q.";
  game.maker = "Conic";
  game.clock_hz = 325'000;
  game.cycles = kPeriods;
  game.grids = 9;
  game.share = 11;
  game.width = 480;
  game.height = 800;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{44, 40, 70}, {"ELECTRONIC I.Q.", {240, 408}, 18}, kElectronicIqScale, kElectronicIqPrints});
  };
  add_lamps(game.lights, kElectronicIqLamps, kElectronicIqScale);
  game.buttons = {
      key("Column A", "A, Pad1 X", 0, 1, 19, 436, 65.3, 60, "A", {224, 118, 40}),
      key("Column B", "B, Pad1 Y", 1, 1, 94.3, 436, 65.3, 60, "B", {224, 118, 40}),
      key("Column C", "C, Pad1 B", 2, 1, 169.7, 436, 65.3, 60, "C", {224, 118, 40}),
      key("Column D", "D, Pad1 A", 3, 1, 245, 436, 65.3, 60, "D", {224, 118, 40}),
      key("Column E", "E, Pad1 LB", 4, 1, 320.3, 436, 65.3, 60, "E", {224, 118, 40}),
      key("Column F", "F, Pad1 RB", 5, 1, 395.7, 436, 65.3, 60, "F", {224, 118, 40}),
      key("Row 1", "1, Pad1 LT", 0, 2, 19, 504, 65.3, 60, "1"),
      key("Row 2", "2, Pad1 RT", 1, 2, 94.3, 504, 65.3, 60, "2"),
      key("Row 3", "3, Pad1 LStick", 2, 2, 169.7, 504, 65.3, 60, "3"),
      key("Row 4", "4, Pad1 RStick", 3, 2, 245, 504, 65.3, 60, "4"),
      key("Row 5", "5, Pad1 Back", 4, 2, 320.3, 504, 65.3, 60, "5"),
      key("Jump Up-Left", "Keypad 7, Pad1 RStickLeft", 0, 4, 94.3, 572, 65.3, 60, "\\", {226, 190, 52}),
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 0, 8, 169.7, 572, 65.3, 60, "^"),
      key("Jump Up-Right", "Keypad 9, Pad1 RStickUp", 1, 4, 245, 572, 65.3, 60, "/", {226, 190, 52}),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 2, 8, 94.3, 640, 65.3, 60, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 3, 8, 245, 640, 65.3, 60, ">"),
      key("Jump Down-Left", "Keypad 1, Pad1 RStickDown", 2, 4, 94.3, 708, 65.3, 60, "/", {226, 190, 52}),
      key("P1 Down", "Down, Pad1 Down, Pad1 LStickDown", 1, 8, 169.7, 708, 65.3, 60, "V"),
      key("Jump Down-Right", "Keypad 3, Pad1 RStickRight", 3, 4, 245, 708, 65.3, 60, "\\", {226, 190, 52}),
      with_power(
          key("Restart Game", "Return, Pad1 Start", kAlwaysRead, 0, 372, 716, 94, 54, "Reset", {198, 44, 38}, kWhite),
          Power::Restart),
  };
  game.switches = {
      slide("Skill Dial", "0", "Skill level", {{"Am", 6, 0}, {"Pro", 6, 1}}, 386, 650, 70, 16),
  };
  made.chip = Model::Tms1000;
  made.program = {"mp0908", 1024, "c9a6bcba208969560495ad9f8775f53de16a69c3"};
  made.output_array = {"tms1000_eleciq_output.pla", 365, "22eed6d9b1fb1e5c9974ea3df16cda71a39aad57"};
  made.wire = wire_electronic_iq;
  return made;
}

// ---- Power House Pinball ----

constexpr Print kPowerHousePinballPrints[] = {
    {P::Box, 24, 2.6, 34, 17.6, {8, 8, 10}},
    {P::Box, 1, 22, 84, 152, {20, 16, 40}},
    {P::Box, 87, 76, 10, 70, {20, 16, 40}},
};
constexpr Lamp kPowerHousePinballLamps[] = {
    {2, 0, L::Digit, 26, 4, 10, 15},
    {1, 0, L::Digit, 36, 4, 10, 15},
    {0, 0, L::Digit, 46, 4, 10, 15},
    {3, 3, L::Disc, 32.27, 39.27, 4.95, 4.95},
    {3, 1, L::Disc, 41.27, 39.27, 4.95, 4.95},
    {3, 2, L::Disc, 50.27, 39.27, 4.95, 4.95},
    {4, 0, L::Disc, 41.27, 50.77, 4.95, 4.95},
    {4, 1, L::Disc, 56.27, 59.77, 4.95, 4.95},
    {4, 2, L::Disc, 56.27, 77.78, 4.95, 4.95},
    {4, 3, L::Disc, 41.27, 86.78, 4.95, 4.95},
    {4, 4, L::Disc, 26.27, 77.78, 4.95, 4.95},
    {4, 5, L::Disc, 26.27, 59.77, 4.95, 4.95},
    {5, 0, L::Disc, 80.78, 46.27, 4.95, 4.95},
    {5, 5, L::Disc, 70.28, 69.28, 4.95, 4.95},
    {5, 1, L::Disc, 80.78, 91.78, 4.95, 4.95},
    {5, 2, L::Disc, 41.27, 104.78, 4.95, 4.95},
    {5, 3, L::Disc, 2.27, 91.78, 4.95, 4.95},
    {6, 0, L::Disc, 12.28, 69.28, 4.95, 4.95},
    {5, 4, L::Disc, 6.28, 46.27, 4.95, 4.95},
    {6, 1, L::Disc, 41.27, 122.78, 4.95, 4.95},
    {6, 2, L::Disc, 23.77, 132.78, 4.95, 4.95},
    {6, 3, L::Disc, 58.27, 132.78, 4.95, 4.95},
    {6, 4, L::Disc, 41.27, 140.78, 4.95, 4.95},
    {6, 5, L::Disc, 12.28, 148.78, 4.95, 4.95},
    {7, 0, L::Disc, 70.28, 148.78, 4.95, 4.95},
    {7, 1, L::Disc, 41.27, 170.78, 4.95, 4.95},
    {7, 2, L::Disc, 92.78, 136.28, 4.95, 4.95},
    {7, 3, L::Disc, 92.78, 114.78, 4.95, 4.95},
    {7, 4, L::Disc, 92.78, 86.28, 4.95, 4.95},
    {3, 0, L::Disc, 41.27, 69.28, 4.95, 4.95},
    {3, 4, L::Disc, 20.27, 104.78, 4.95, 4.95},
    {3, 5, L::Disc, 62.27, 104.78, 4.95, 4.95},
    {8, 0, L::Disc, 6.78, 114.78, 4.95, 4.95},
    {8, 1, L::Disc, 75.78, 114.78, 4.95, 4.95},
    {8, 2, L::Disc, 35.27, 155.78, 4.95, 4.95},
    {8, 3, L::Disc, 46.77, 155.78, 4.95, 4.95},
    {10, 8, L::Box, 5.4, 120.85, 7.7, 3.3},
    {9, 8, L::Box, 74.4, 120.85, 7.7, 3.3},
    {10, 8, L::Box, 33.9, 161.85, 7.7, 3.3},
    {9, 8, L::Box, 45.4, 161.85, 7.7, 3.3},
};
constexpr Scale kPowerHousePinballScale{5.16, 12, -0.3};

Game::Outputs wire_power_house_pinball(std::uint32_t r, std::uint32_t o) {
  constexpr std::uint32_t kAlways = 1u << kAlwaysRead;
  return {r & 0x1FF, (o & 0x7F) | 0x100, ((r >> 9) & 1) | kAlways, binary_speaker(r & 0x400)};
}

TiGame make_power_house_pinball() {
  TiGame made;
  Game& game = made.game;
  game.id = "phpball";
  game.name = "Power House Pinball";
  game.maker = "Tomy";
  game.clock_hz = 375'000;
  game.cycles = kPeriods;
  game.grids = 11;
  game.share = 13;
  game.width = 540;
  game.height = 1050;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(
        surface,
        {{40, 44, 120}, {"POWER HOUSE PINBALL", {270, 960}, 16}, kPowerHousePinballScale, kPowerHousePinballPrints});
  };
  add_lamps(game.lights, kPowerHousePinballLamps, kPowerHousePinballScale);
  game.buttons = {
      key("Left Flipper", "Left, Z, Pad1 LB, Pad1 Left", kAlwaysRead, 8, 34.3, 984, 130, 50, "Left"),
      key("Shoot", "Space, Down, Pad1 A", 0, 2, 205, 984, 130, 50, "Shoot", {198, 44, 38}, kWhite),
      key("Right Flipper", "Right, M, Pad1 RB, Pad1 Right", kAlwaysRead, 4, 375.7, 984, 130, 50, "Right"),
  };
  made.chip = Model::Tms1100;
  made.program = {"mp1180_tomy_pinb", 2048, "bc53d1911e88b4e89d951c6f769703105c13389c"};
  made.output_array = {"tms1100_phpball_output.pla", 365, "ebc7bae1352f39173f1bf0dc10cdc6f635dedab4"};
  made.extra = Extra::Flippers;
  made.wire = wire_power_house_pinball;
  return made;
}

// ---- Strobe ----

constexpr Print kStrobePrints[] = {
    {P::Box, 45, 45, 110, 110, {217, 153, 26}},    {P::Disc, 88, 143, 24, 24, {217, 153, 26}},
    {P::Disc, 33, 88, 24, 24, {217, 153, 26}},     {P::Disc, 88, 33, 24, 24, {217, 153, 26}},
    {P::Disc, 143, 88, 24, 24, {217, 153, 26}},    {P::Box, 87.5, 85, 25, 18, {0, 0, 0}},
    {P::Box, 87.5, 85, 25, 18, {217, 153, 26}},    {P::Disc, 88, 88, 24, 24, {0, 38, 89}},
    {P::Box, 99.5, 112.5, 1, 1, {255, 255, 255}},  {P::Disc, 26, 26, 64, 64, {24, 24, 28}},
    {P::Disc, 26, 110, 64, 64, {24, 24, 28}},      {P::Disc, 110, 26, 64, 64, {24, 24, 28}},
    {P::Disc, 110, 110, 64, 64, {24, 24, 28}},     {P::Disc, 88, 143, 24, 24, {217, 153, 26}},
    {P::Disc, 33, 88, 24, 24, {217, 153, 26}},     {P::Disc, 88, 33, 24, 24, {217, 153, 26}},
    {P::Disc, 143, 88, 24, 24, {217, 153, 26}},    {P::Text, 94, 122, 12, 12, {60, 40, 10}, "1"},
    {P::Text, 66, 94, 12, 12, {60, 40, 10}, "2"},  {P::Text, 94, 66, 12, 12, {60, 40, 10}, "3"},
    {P::Text, 122, 94, 12, 12, {60, 40, 10}, "4"}, {P::Disc, 86, 86, 28, 28, {20, 40, 90}},
};
constexpr Lamp kStrobeLamps[] = {
    {0, 0, L::Disc, 90, 145, 20, 20},
    {0, 1, L::Disc, 35, 90, 20, 20},
    {0, 2, L::Disc, 90, 35, 20, 20},
    {0, 3, L::Disc, 145, 90, 20, 20},
};
constexpr Scale kStrobeScale{4.03, -92.7, -92.7};

Game::Outputs wire_strobe(std::uint32_t r, std::uint32_t o) {
  constexpr std::uint32_t kAlways = 1u << kAlwaysRead;
  return {1, o & 0x0F, ((r >> 1) & 0x7F) | ((r >> 2) & 0x80) | kAlways, binary_speaker(r & 0x100)};
}

TiGame make_strobe() {
  TiGame made;
  Game& game = made.game;
  game.id = "strobe";
  game.name = "Strobe";
  game.maker = "Lakeside";
  game.clock_hz = 500'000;
  game.cycles = kPeriods;
  game.grids = 1;
  game.share = 1;
  game.width = 620;
  game.height = 800;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{24, 24, 28}, {"PLAYERS 1 TO 4", {310, 690}, 14}, kStrobeScale, kStrobePrints});
  };
  add_lamps(game.lights, kStrobeLamps, kStrobeScale, {255, 90, 60});
  game.buttons = {
      round_key("Start", "Return, Pad1 Start", kAlwaysRead, 8, 269.73, 269.73, 80.54, "Set", {198, 44, 38}, kWhite),
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 4, 12, 706, 44, 56, "<", {198, 44, 38}, kWhite),
      key("P1 Up", "Up, Pad1 Up, Pad1 LStickUp", 0, 2, 60, 706, 44, 56, "^", {198, 44, 38}, kWhite),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 1, 108, 706, 44, 56, ">", {198, 44, 38}, kWhite),
      key("P2 Left", "A, Pad2 Left, Pad2 LStickLeft", 1, 4, 164, 706, 44, 56, "<", {52, 98, 186}, kWhite),
      key("P2 Up", "W, Pad2 Up, Pad2 LStickUp", 1, 2, 212, 706, 44, 56, "^", {52, 98, 186}, kWhite),
      key("P2 Right", "D, Pad2 Right, Pad2 LStickRight", 1, 1, 260, 706, 44, 56, ">", {52, 98, 186}, kWhite),
      key("P3 Left", "J, Pad3 Left, Pad3 LStickLeft", 2, 4, 316, 706, 44, 56, "<", {226, 190, 52}),
      key("P3 Up", "I, Pad3 Up, Pad3 LStickUp", 2, 2, 364, 706, 44, 56, "^", {226, 190, 52}),
      key("P3 Right", "L, Pad3 Right, Pad3 LStickRight", 2, 1, 412, 706, 44, 56, ">", {226, 190, 52}),
      key("P4 Left", "F, Pad4 Left, Pad4 LStickLeft", 3, 4, 468, 706, 44, 56, "<", {60, 150, 72}, kWhite),
      key("P4 Up", "T, Pad4 Up, Pad4 LStickUp", 3, 2, 516, 706, 44, 56, "^", {60, 150, 72}, kWhite),
      key("P4 Right", "H, Pad4 Right, Pad4 LStickRight", 3, 1, 564, 706, 44, 56, ">", {60, 150, 72}, kWhite),
  };
  game.switches = {
      slide("Game Switch", "1, Pad1 Back", "Game", {{"1", 4, 0}, {"2", 4, 1}, {"3", 4, 4}}, 40, 646, 110, 16),
      slide("Players Dial", "P, Pad1 RStick", "Players", {{"1", 5, 0}, {"2", 5, 1}, {"3", 5, 2}, {"4", 5, 4}}, 230, 646,
            150, 16),
      slide("Speed Switch", "3, Pad1 LStick", "Speed", {{"1", 6, 0}, {"2", 6, 2}, {"3", 6, 4}}, 470, 646, 110, 16),
  };
  made.chip = Model::Tms1100;
  made.program = {"mp3487", 2048, "69bba74bafc60573ed29451c3939c479851fe867"};
  made.output_array = {"tms1100_strobe_output.pla", 365, "1360e9f05bac922a27379058de16c92aca3df663"};
  made.wire = wire_strobe;
  return made;
}

// ---- Star Wars Electronic Laser Battle Game ----

constexpr Print kLaserBattlePrints[] = {
    {P::Box, 7.5, -2, 5, 60, {33, 33, 33}},     {P::Disc, -3.5, 14, 27, 27, {33, 33, 33}},
    {P::Disc, 0, -18.75, 20, 20, {33, 33, 33}}, {P::Disc, 0, 53.75, 20, 20, {33, 33, 33}},
    {P::Text, 9, -8, 2, 2, {0, 0, 0}, "2"},     {P::Text, 9, 61, 2, 2, {0, 0, 0}, "1"},
};
constexpr Lamp kLaserBattleLamps[] = {
    {0, 0, L::Disc, 9.03, 54.02, 1.95, 1.95},  {0, 1, L::Disc, 9.03, 51.02, 1.95, 1.95},
    {0, 2, L::Disc, 9.03, 48.02, 1.95, 1.95},  {0, 3, L::Disc, 9.03, 45.02, 1.95, 1.95},
    {0, 4, L::Disc, 9.03, 42.02, 1.95, 1.95},  {0, 5, L::Disc, 9.03, 39.02, 1.95, 1.95},
    {0, 11, L::Disc, 9.03, 14.03, 1.95, 1.95}, {0, 10, L::Disc, 9.03, 11.03, 1.95, 1.95},
    {0, 9, L::Disc, 9.03, 8.03, 1.95, 1.95},   {0, 8, L::Disc, 9.03, 5.03, 1.95, 1.95},
    {0, 7, L::Disc, 9.03, 2.02, 1.95, 1.95},   {0, 6, L::Disc, 9.03, -0.98, 1.95, 1.95},
};
constexpr Lamp kLaserBattleOthers[] = {
    {0, 12, L::Disc, 0, 17.5, 20, 20},
};
constexpr Scale kLaserBattleScale{10.49, 115.1, 148.3};

Game::Outputs wire_laser_battle(std::uint32_t r, std::uint32_t o) {
  const int level = std::popcount((o >> 3) & 0x0F) * Game::kSpeakerFull / 4;
  return {1, (r & 0x7FF) | ((o << 4) & 0x800) | ((o << 10) & 0x1000), o & 3, level};
}

TiGame make_laser_battle() {
  TiGame made;
  Game& game = made.game;
  game.id = "starwlb";
  game.name = "Star Wars Electronic Laser Battle Game";
  game.maker = "Kenner";
  game.clock_hz = 350'000;
  game.cycles = kPeriods;
  game.grids = 1;
  game.share = 3;
  game.width = 440;
  game.height = 890;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) { draw_face(surface, {{66, 70, 80}, {}, kLaserBattleScale, kLaserBattlePrints}); };
  add_lamps(game.lights, kLaserBattleLamps, kLaserBattleScale);
  add_lamps(game.lights, kLaserBattleOthers, kLaserBattleScale, {255, 250, 230});
  game.buttons = {
      key("P1 Button F", "Space, Pad1 A", 0, 8, 152.86, 752.41, 60.83, 60.83, "F", {224, 118, 40}),
      key("P1 Button B", "B, Pad1 B", 0, 4, 226.27, 752.41, 60.83, 60.83, "B", {226, 190, 52}),
      key("P2 Button B", "E, Pad2 B", 1, 1, 152.86, 70.69, 60.83, 60.83, "B", {226, 190, 52}),
      key("P2 Button F", "Q, Pad2 A", 1, 2, 226.27, 70.69, 60.83, 60.83, "F", {224, 118, 40}),
  };
  made.chip = Model::Tms1000;
  made.program = {"mp3209", 1024, "5db191462521c4ae0b6955b31d5e8c6de65dd6a0"};
  made.output_array = {"tms1000_starwlb_output.pla", 365, "8c74ca6af5d76425ff451bb5140a8dd2cfde850a"};
  made.wire = wire_laser_battle;
  return made;
}

// ---- Electronic Master Mind ----

constexpr Print kElectronicMasterMindPrints[] = {
    {P::Text, 0, 1.2, 1.2, 1.1, {178, 178, 178}, "1"},  {P::Text, 2, 1.2, 1.2, 1.1, {178, 178, 178}, "2"},
    {P::Text, 4, 1.2, 1.2, 1.1, {178, 178, 178}, "3"},  {P::Text, 6, 1.2, 1.2, 1.1, {178, 178, 178}, "4"},
    {P::Text, 8, 1.2, 1.2, 1.1, {178, 178, 178}, "5"},  {P::Text, 0, 3.57, 1.2, 1.1, {178, 178, 178}, "A"},
    {P::Text, 2, 3.57, 1.2, 1.1, {178, 178, 178}, "B"}, {P::Text, 4, 3.57, 1.2, 1.1, {178, 178, 178}, "C"},
    {P::Text, 6, 3.57, 1.2, 1.1, {178, 178, 178}, "D"},
};
constexpr Lamp kElectronicMasterMindLamps[] = {
    {0, 0, L::Disc, 0.06, 0.06, 1.08, 1.08}, {0, 1, L::Disc, 2.06, 0.06, 1.08, 1.08},
    {0, 2, L::Disc, 4.06, 0.06, 1.08, 1.08}, {0, 3, L::Disc, 6.06, 0.06, 1.08, 1.08},
    {0, 4, L::Disc, 8.06, 0.06, 1.08, 1.08},
};
constexpr Lamp kElectronicMasterMindOthers[] = {
    {0, 5, L::Disc, 0.06, 2.43, 1.08, 1.08}, {0, 6, L::Disc, 2.06, 2.43, 1.08, 1.08},
    {0, 7, L::Disc, 4.06, 2.43, 1.08, 1.08}, {0, 8, L::Disc, 6.06, 2.43, 1.08, 1.08},
    {0, 9, L::Disc, 8.06, 2.43, 1.08, 1.08},
};
constexpr Scale kElectronicMasterMindScale{52.55, 38.3, 31};

Game::Outputs wire_electronic_master_mind(std::uint32_t r, std::uint32_t o) {
  return {1, (r >> 1) & 0x3FF, o & 0x3F, 0};
}

TiGame make_electronic_master_mind() {
  TiGame made;
  Game& game = made.game;
  game.id = "pbmastm";
  game.name = "Electronic Master Mind";
  game.maker = "Parker Brothers";
  game.clock_hz = 300'000;
  game.cycles = kPeriods;
  game.grids = 1;
  game.share = 1;
  game.width = 560;
  game.height = 820;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{30, 32, 60},
                        {"ELECTRONIC MASTER MIND", {280, 316}, 18},
                        kElectronicMasterMindScale,
                        kElectronicMasterMindPrints});
  };
  add_lamps(game.lights, kElectronicMasterMindLamps, kElectronicMasterMindScale);
  add_lamps(game.lights, kElectronicMasterMindOthers, kElectronicMasterMindScale, {60, 240, 80});
  game.buttons = {
      key("Key 1", "1, Keypad 1, Pad1 LT", 0, 1, 19, 340, 123, 70, "1"),
      key("Key 2", "2, Keypad 2, Pad1 Down", 0, 2, 152, 340, 123, 70, "2"),
      key("Key 3", "3, Keypad 3, Pad1 RT", 0, 4, 285, 340, 123, 70, "3"),
      key("Key 4", "4, Keypad 4, Pad1 Left", 0, 8, 418, 340, 123, 70, "4"),
      key("Letter A", "A", 1, 1, 19, 418, 123, 70, "A"),
      key("Letter B", "B", 1, 2, 152, 418, 123, 70, "B"),
      key("Letter C", "C", 1, 4, 285, 418, 123, 70, "C"),
      key("Letter D", "D", 1, 8, 418, 418, 123, 70, "D"),
      key("Red Peg", "R, Pad1 X", 2, 1, 19, 496, 123, 70, "", {198, 44, 38}, kWhite),
      key("Blue Peg", "L, Pad1 RT", 2, 2, 152, 496, 123, 70, "", {52, 98, 186}, kWhite),
      key("Brown Peg", "N, Pad1 RStickLeft", 2, 4, 285, 496, 123, 70, "", {120, 74, 40}),
      key("Black Peg", "K, Pad1 RStickUp", 2, 8, 418, 496, 123, 70, "", {40, 40, 44}, kWhite),
      key("Yellow Peg", "Y, Pad1 Y", 3, 1, 19, 574, 123, 70, "", {226, 190, 52}),
      key("White Peg", "W, Pad1 RStickRight", 3, 2, 152, 574, 123, 70, ""),
      key("Pink Peg", "P, Pad1 RStickDown", 3, 4, 285, 574, 123, 70, "", {236, 140, 170}),
      key("Gray Peg", "G, Pad1 LStick", 3, 8, 418, 574, 123, 70, "", {150, 152, 156}),
      key("Green Peg", "E, Pad1 LT", 4, 1, 19, 652, 123, 70, "", {60, 150, 72}, kWhite),
      key("Orange Peg", "O, Pad1 RStick", 4, 2, 152, 652, 123, 70, "", {224, 118, 40}),
      key("No Peg", "Space", 4, 4, 285, 652, 123, 70, "Blank"),
      key("Delete Peg", "Delete, Pad1 B", 4, 8, 418, 652, 123, 70, "Delete", {150, 152, 156}),
      key("Battery Test", "T", 5, 1, 19, 730, 123, 70, "Battery\nTest", {150, 152, 156}),
      key("Code", "Return, Pad1 Start", 5, 2, 152, 730, 123, 70, "Code", {224, 118, 40}),
      key("Check Pegs", "H, Pad1 Back", 5, 4, 418, 730, 123, 70, "Check", {60, 150, 72}, kWhite),
  };
  made.chip = Model::Tms1000;
  made.program = {"mp3200", 1024, "20e3f6aeecce167371bda914f263daf53c50c839"};
  made.output_array = {"tms1000_pbmastm_output.pla", 365, "43cc971a4feacfddfe810c8983c65d9eef3ed57b"};
  made.wire = wire_electronic_master_mind;
  return made;
}

// ---- Astro ----

constexpr Print kAstroPrints[] = {
    {P::Box, -1, -2, 92, 37, {8, 8, 10}},
    {P::Text, 7.5, 21, 15, 3, {168, 168, 178}, "SUN"},
    {P::Text, 27.5, 21, 15, 3, {168, 168, 178}, "MERCURY"},
    {P::Text, 47.5, 21, 15, 3, {168, 168, 178}, "VENUS"},
    {P::Text, 67.5, 21, 15, 3, {168, 168, 178}, "MARS"},
    {P::Text, 7.5, 30, 15, 3, {168, 168, 178}, "PURPOSE"},
    {P::Text, 27.5, 30, 15, 3, {168, 168, 178}, "MIND"},
    {P::Text, 47.5, 30, 15, 3, {168, 168, 178}, "LOVE"},
    {P::Text, 67.5, 30, 15, 3, {168, 168, 178}, "STYLE"},
};
constexpr Lamp kAstroLamps[] = {
    {0, 0, L::DigitAndPoint, 0, 0, 10, 15},  {1, 0, L::DigitAndPoint, 10, 0, 10, 15},
    {2, 0, L::DigitAndPoint, 20, 0, 10, 15}, {3, 0, L::DigitAndPoint, 30, 0, 10, 15},
    {4, 0, L::DigitAndPoint, 40, 0, 10, 15}, {5, 0, L::DigitAndPoint, 50, 0, 10, 15},
    {6, 0, L::DigitAndPoint, 60, 0, 10, 15}, {7, 0, L::DigitAndPoint, 70, 0, 10, 15},
    {8, 0, L::DigitAndPoint, 80, 0, 10, 15}, {9, 0, L::Disc, 10, 25, 4, 4},
    {9, 1, L::Disc, 15, 25, 4, 4},           {9, 2, L::Disc, 30, 25, 4, 4},
    {9, 3, L::Disc, 35, 25, 4, 4},           {9, 4, L::Disc, 50, 25, 4, 4},
    {9, 5, L::Disc, 55, 25, 4, 4},           {9, 6, L::Disc, 70, 25, 4, 4},
    {9, 7, L::Disc, 75, 25, 4, 4},
};
constexpr Scale kAstroScale{5.39, 17.4, 20.8};

Game::Outputs wire_astro(std::uint32_t r, std::uint32_t o) { return {r & 0x3FF, o & 0xFF, r & 0xFF, 0}; }

TiGame make_astro() {
  TiGame made;
  Game& game = made.game;
  game.id = "astro";
  game.name = "Astro";
  game.maker = "Kosmos";
  game.clock_hz = 450'000;
  game.cycles = kPeriods;
  game.grids = 10;
  game.share = 12;
  game.width = 520;
  game.height = 720;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{96, 88, 76}, {"ASTRO", {260, 264}, 22}, kAstroScale, kAstroPrints});
  };
  add_lamps(game.lights, kAstroLamps, kAstroScale, {110, 250, 90}, {90, 255, 220});
  game.buttons = {
      key("B1", "B, Pad1 X", 5, 1, 19, 300, 113, 68, "B1"),
      key("B2", "N, Pad1 LStick", 5, 2, 142, 300, 113, 68, "B2"),
      key("Point", "., Keypad .", 5, 4, 265, 300, 113, 68, "."),
      key("Clear", "C, Delete, Pad1 B", 6, 1, 388, 300, 113, 68, "Clear", {198, 44, 38}, kWhite),
      key("Key 7", "7, Keypad 7, Pad1 LB", 2, 2, 19, 376, 113, 68, "7"),
      key("Key 8", "8, Keypad 8, Pad1 Up", 3, 2, 142, 376, 113, 68, "8"),
      key("Key 9", "9, Keypad 9, Pad1 RB", 4, 2, 265, 376, 113, 68, "9"),
      key("Divide", "/, Keypad /", 0, 4, 388, 376, 113, 68, "Sun\n/", {224, 118, 40}),
      key("Key 4", "4, Keypad 4, Pad1 Left", 4, 1, 19, 452, 113, 68, "4"),
      key("Key 5", "5, Keypad 5, Pad1 A", 0, 2, 142, 452, 113, 68, "5"),
      key("Key 6", "6, Keypad 6, Pad1 Right", 1, 2, 265, 452, 113, 68, "6"),
      key("Times", "X, Keypad *", 1, 4, 388, 452, 113, 68, "Merc\nX", {224, 118, 40}),
      key("Key 1", "1, Keypad 1, Pad1 LT", 1, 1, 19, 528, 113, 68, "1"),
      key("Key 2", "2, Keypad 2, Pad1 Down", 2, 1, 142, 528, 113, 68, "2"),
      key("Key 3", "3, Keypad 3, Pad1 RT", 3, 1, 265, 528, 113, 68, "3"),
      key("Minus", "-, Keypad -", 2, 4, 388, 528, 113, 68, "Venus\n-", {224, 118, 40}),
      key("Key 0", "0, Keypad 0, Pad1 Y", 0, 1, 19, 604, 113, 68, "0"),
      key("Enter", "Return, E, Keypad Enter, Pad1 Start", 4, 4, 142, 604, 113, 68, "Astro\n=", {198, 44, 38}, kWhite),
      key("Plus", "=, Keypad Plus", 3, 4, 388, 604, 113, 68, "Mars\n+", {224, 118, 40}),
  };
  game.switches = {
      slide("Mode Switch", "M, Pad1 Back", "Mode", {{"Astro", 7, 8}, {"Calc", 7, 0}}, 190, 692, 140, 16),
  };
  made.chip = Model::Tms1400;
  made.program = {"mp1133", 4096, "05a433cce587d5c0c2d28b5fda5f0853ea6726bf"};
  made.output_array = {"tms1400_astro_output.pla", 557, "62ae0d13a1eaafb34f1b27d7df51441b400ccd56"};
  made.wire = wire_astro;
  return made;
}

// ---- Monkey See ----

constexpr Print kMonkeySeePrints[] = {
    {P::Box, 0.6, 3.1, 14.8, 5.3, {230, 230, 102}},           {P::Box, 1, 3.5, 14, 4.5, {230, 102, 13}},
    {P::Text, 1.25, 3.75, 5, 0.75, {8, 8, 8}, "YOU'RE"},      {P::Text, 1.25, 4.5, 5, 1, {8, 8, 8}, "RIGHT"},
    {P::Text, 9.75, 3.75, 5, 0.75, {8, 8, 8}, "YOU'RE"},      {P::Text, 9.75, 4.5, 5, 1, {8, 8, 8}, "WRONG"},
    {P::Text, 3.5, 5.5, 9, 1.75, {115, 51, 6}, "MONKEY SEE"}, {P::Disc, 1.75, 5.75, 1.5, 1.5, {230, 230, 76}},
    {P::Disc, 12.75, 5.75, 1.5, 1.5, {230, 230, 76}},
};
constexpr Lamp kMonkeySeeLamps[] = {
    {0, 0, L::Disc, 13, 6, 1, 1},
};
constexpr Lamp kMonkeySeeOthers[] = {
    {0, 1, L::Disc, 2, 6, 1, 1},
};
constexpr Scale kMonkeySeeScale{30.81, -6.5, -85.5};

Game::Outputs wire_monkey_see(std::uint32_t r, std::uint32_t o) {
  return {1, (o >> 6) & 3, r & 0x1F, binary_speaker(r & 0x20)};
}

TiGame make_monkey_see() {
  TiGame made;
  Game& game = made.game;
  game.id = "monkeysee";
  game.name = "Monkey See";
  game.maker = "Tandy";
  game.clock_hz = 250'000;
  game.cycles = kPeriods;
  game.grids = 1;
  game.share = 1;
  game.width = 480;
  game.height = 620;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) { draw_face(surface, {{226, 190, 52}, {}, kMonkeySeeScale, kMonkeySeePrints}); };
  add_lamps(game.lights, kMonkeySeeLamps, kMonkeySeeScale);
  add_lamps(game.lights, kMonkeySeeOthers, kMonkeySeeScale, {60, 240, 80});
  game.buttons = {
      key("Clear", "C, Delete, Pad1 B", 4, 4, 19, 200, 103, 72, "C", {198, 44, 38}, kWhite),
      key("Ask", "Return, Keypad Enter, Pad1 Start", 4, 2, 358, 200, 103, 72, "?", {198, 44, 38}, kWhite),
      key("Key 7", "7, Keypad 7, Pad1 LB", 1, 4, 19, 280, 103, 72, "7"),
      key("Key 8", "8, Keypad 8, Pad1 Up", 2, 1, 132, 280, 103, 72, "8"),
      key("Key 9", "9, Keypad 9, Pad1 RB", 2, 2, 245, 280, 103, 72, "9"),
      key("Divide", "/, Keypad /", 3, 1, 358, 280, 103, 72, "/", {224, 118, 40}),
      key("Key 4", "4, Keypad 4, Pad1 Left", 1, 1, 19, 360, 103, 72, "4"),
      key("Key 5", "5, Keypad 5, Pad1 A", 1, 2, 132, 360, 103, 72, "5"),
      key("Key 6", "6, Keypad 6, Pad1 Right", 1, 8, 245, 360, 103, 72, "6"),
      key("Times", "X, Keypad *", 3, 2, 358, 360, 103, 72, "X", {224, 118, 40}),
      key("Key 1", "1, Keypad 1, Pad1 LT", 0, 2, 19, 440, 103, 72, "1"),
      key("Key 2", "2, Keypad 2, Pad1 Down", 0, 8, 132, 440, 103, 72, "2"),
      key("Key 3", "3, Keypad 3, Pad1 RT", 0, 4, 245, 440, 103, 72, "3"),
      key("Minus", "-, Keypad -", 3, 8, 358, 440, 103, 72, "-", {224, 118, 40}),
      key("Key 0", "0, Keypad 0, Pad1 Y", 0, 1, 19, 520, 103, 72, "0"),
      key("Point", "., Keypad .", 4, 8, 132, 520, 103, 72, "."),
      key("Equals", "E, Pad1 LStick", 4, 1, 245, 520, 103, 72, "=", {224, 118, 40}),
      key("Plus", "=, Keypad Plus", 3, 4, 358, 520, 103, 72, "+", {224, 118, 40}),
  };
  made.chip = Model::Tms1000;
  made.program = {"mp0271", 1024, "226f7688caf4a94a88241d3b61ddc4254e4a918c"};
  made.output_array = {"tms1000_monkeysee_output.pla", 365, "3ffbabc5d6c9b34cc06d290817d15b2be42d8b17"};
  made.wire = wire_monkey_see;
  return made;
}

// ---- Sub Wars ----

constexpr Print kSubWarsPrints[] = {
    {P::Box, 23.5, 46.4, 116.4, 0.6, {76, 76, 79}},
    {P::Box, 23.5, 62.4, 116.4, 0.6, {76, 76, 79}},
    {P::Box, 23.5, 78.4, 116.4, 0.6, {76, 76, 79}},
    {P::Box, 23.5, 94.4, 116.4, 0.6, {76, 76, 79}},
    {P::Box, 23.5, 105.4, 116.4, 0.6, {76, 76, 79}},
    {P::Box, 23.5, 116.4, 116.4, 0.6, {76, 76, 79}},
    {P::Box, 27.4, 30, 0.6, 100, {76, 76, 79}},
    {P::Box, 45.4, 30, 0.6, 100, {76, 76, 79}},
    {P::Box, 63.4, 30, 0.6, 100, {76, 76, 79}},
    {P::Box, 81.4, 30, 0.6, 100, {76, 76, 79}},
    {P::Box, 99.4, 30, 0.6, 100, {76, 76, 79}},
    {P::Box, 117.4, 30, 0.6, 100, {76, 76, 79}},
    {P::Box, 135.4, 30, 0.6, 100, {76, 76, 79}},
    {P::Box, 27.4, 76.7, 0.6, 4, {199, 199, 204}},
    {P::Box, 39.4, 76.7, 0.6, 4, {199, 199, 204}},
    {P::Box, 51.4, 76.7, 0.6, 4, {199, 199, 204}},
    {P::Box, 63.4, 76.7, 0.6, 4, {199, 199, 204}},
    {P::Box, 75.4, 76.7, 0.6, 4, {199, 199, 204}},
    {P::Box, 87.4, 76.7, 0.6, 4, {199, 199, 204}},
    {P::Box, 99.4, 76.7, 0.6, 4, {199, 199, 204}},
    {P::Box, 111.4, 76.7, 0.6, 4, {199, 199, 204}},
    {P::Box, 123.4, 76.7, 0.6, 4, {199, 199, 204}},
    {P::Box, 135.4, 76.7, 0.6, 4, {199, 199, 204}},
    {P::Box, 33.4, 77.7, 0.6, 2, {199, 199, 204}},
    {P::Box, 45.4, 77.7, 0.6, 2, {199, 199, 204}},
    {P::Box, 57.4, 77.7, 0.6, 2, {199, 199, 204}},
    {P::Box, 69.4, 77.7, 0.6, 2, {199, 199, 204}},
    {P::Box, 93.4, 77.7, 0.6, 2, {199, 199, 204}},
    {P::Box, 105.4, 77.7, 0.6, 2, {199, 199, 204}},
    {P::Box, 117.4, 77.7, 0.6, 2, {199, 199, 204}},
    {P::Box, 129.4, 77.7, 0.6, 2, {199, 199, 204}},
    {P::Box, 79.7, 36.4, 4, 0.6, {199, 199, 204}},
    {P::Box, 79.7, 48.4, 4, 0.6, {199, 199, 204}},
    {P::Box, 79.7, 60.4, 4, 0.6, {199, 199, 204}},
    {P::Box, 79.7, 72.4, 4, 0.6, {199, 199, 204}},
    {P::Box, 79.7, 84.4, 4, 0.6, {199, 199, 204}},
    {P::Box, 79.7, 96.4, 4, 0.6, {199, 199, 204}},
    {P::Box, 79.7, 108.4, 4, 0.6, {199, 199, 204}},
    {P::Box, 79.7, 120.4, 4, 0.6, {199, 199, 204}},
    {P::Box, 80.7, 42.4, 2, 0.6, {199, 199, 204}},
    {P::Box, 80.7, 54.4, 2, 0.6, {199, 199, 204}},
    {P::Box, 80.7, 66.4, 2, 0.6, {199, 199, 204}},
    {P::Box, 80.7, 90.4, 2, 0.6, {199, 199, 204}},
    {P::Box, 80.7, 102.4, 2, 0.6, {199, 199, 204}},
    {P::Box, 80.7, 114.4, 2, 0.6, {199, 199, 204}},
    {P::Text, 75.7, 44, 12, 3.4, {199, 199, 204}, "3000"},
    {P::Text, 75.7, 56, 12, 3.4, {199, 199, 204}, "2000"},
    {P::Text, 75.7, 68, 12, 3.4, {199, 199, 204}, "1000"},
    {P::Box, 23.5, 120, 116.4, 13.3, {76, 76, 79}},
    {P::Disc, 32.2, 122.2, 9, 9, {0, 0, 0}},
    {P::Disc, 50.2, 122.2, 9, 9, {0, 0, 0}},
    {P::Disc, 68.2, 122.2, 9, 9, {0, 0, 0}},
    {P::Disc, 86.2, 122.2, 9, 9, {0, 0, 0}},
    {P::Disc, 104.2, 122.2, 9, 9, {0, 0, 0}},
    {P::Disc, 122.2, 122.2, 9, 9, {0, 0, 0}},
    {P::Box, 23.5, 18.5, 116.4, 24.9, {76, 76, 79}},
    {P::Text, 35.4, 37.8, 20, 5, {3, 3, 3}, "RELOAD"},
    {P::Text, 57, 37.8, 17, 5, {3, 3, 3}, "TIME"},
    {P::Text, 90, 37.8, 20, 5, {3, 3, 3}, "SCORE"},
    {P::Disc, 37.2, 25.2, 9, 9, {0, 0, 0}},
    {P::Box, 50, 22.7, 70, 14, {0, 0, 0}},
};
constexpr Lamp kSubWarsLamps[] = {
    {3, 0, L::Digit, 62, 25.7, 6, 8},
    {2, 0, L::Digit, 80, 25.7, 6, 8},
    {1, 0, L::Digit, 90, 25.7, 6, 8},
    {0, 0, L::Digit, 100, 25.7, 6, 8},
    {4, 6, L::Disc, 40.86, 28.86, 1.68, 1.68},
    {10, 0, L::Box, 35.02, 48.1, 3.36, 1.2},
    {10, 1, L::Box, 53.02, 48.1, 3.36, 1.2},
    {10, 2, L::Box, 71.02, 48.1, 3.36, 1.2},
    {10, 3, L::Box, 89.02, 48.1, 3.36, 1.2},
    {10, 4, L::Box, 107.02, 48.1, 3.36, 1.2},
    {10, 5, L::Box, 125.02, 48.1, 3.36, 1.2},
    {9, 0, L::Disc, 35.86, 55.86, 1.68, 1.68},
    {9, 1, L::Disc, 53.86, 55.86, 1.68, 1.68},
    {9, 2, L::Disc, 71.86, 55.86, 1.68, 1.68},
    {9, 3, L::Disc, 89.86, 55.86, 1.68, 1.68},
    {9, 4, L::Disc, 107.86, 55.86, 1.68, 1.68},
    {9, 5, L::Disc, 125.86, 55.86, 1.68, 1.68},
    {11, 0, L::Box, 35.02, 64.1, 3.36, 1.2},
    {11, 1, L::Box, 53.02, 64.1, 3.36, 1.2},
    {11, 2, L::Box, 71.02, 64.1, 3.36, 1.2},
    {11, 3, L::Box, 89.02, 64.1, 3.36, 1.2},
    {11, 4, L::Box, 107.02, 64.1, 3.36, 1.2},
    {11, 5, L::Box, 125.02, 64.1, 3.36, 1.2},
    {8, 0, L::Disc, 35.86, 71.86, 1.68, 1.68},
    {8, 1, L::Disc, 53.86, 71.86, 1.68, 1.68},
    {8, 2, L::Disc, 71.86, 71.86, 1.68, 1.68},
    {8, 3, L::Disc, 89.86, 71.86, 1.68, 1.68},
    {8, 4, L::Disc, 107.86, 71.86, 1.68, 1.68},
    {8, 5, L::Disc, 125.86, 71.86, 1.68, 1.68},
    {12, 0, L::Box, 35.02, 80.1, 3.36, 1.2},
    {12, 1, L::Box, 53.02, 80.1, 3.36, 1.2},
    {12, 2, L::Box, 71.02, 80.1, 3.36, 1.2},
    {12, 3, L::Box, 89.02, 80.1, 3.36, 1.2},
    {12, 4, L::Box, 107.02, 80.1, 3.36, 1.2},
    {12, 5, L::Box, 125.02, 80.1, 3.36, 1.2},
    {7, 0, L::Disc, 35.86, 87.86, 1.68, 1.68},
    {7, 1, L::Disc, 53.86, 87.86, 1.68, 1.68},
    {7, 2, L::Disc, 71.86, 87.86, 1.68, 1.68},
    {7, 3, L::Disc, 89.86, 87.86, 1.68, 1.68},
    {7, 4, L::Disc, 107.86, 87.86, 1.68, 1.68},
    {7, 5, L::Disc, 125.86, 87.86, 1.68, 1.68},
    {6, 0, L::Disc, 35.86, 98.86, 1.68, 1.68},
    {6, 1, L::Disc, 53.86, 98.86, 1.68, 1.68},
    {6, 2, L::Disc, 71.86, 98.86, 1.68, 1.68},
    {6, 3, L::Disc, 89.86, 98.86, 1.68, 1.68},
    {6, 4, L::Disc, 107.86, 98.86, 1.68, 1.68},
    {6, 5, L::Disc, 125.86, 98.86, 1.68, 1.68},
    {5, 0, L::Disc, 35.86, 109.86, 1.68, 1.68},
    {5, 1, L::Disc, 53.86, 109.86, 1.68, 1.68},
    {5, 2, L::Disc, 71.86, 109.86, 1.68, 1.68},
    {5, 3, L::Disc, 89.86, 109.86, 1.68, 1.68},
    {5, 4, L::Disc, 107.86, 109.86, 1.68, 1.68},
    {5, 5, L::Disc, 125.86, 109.86, 1.68, 1.68},
    {4, 0, L::Disc, 35.86, 125.86, 1.68, 1.68},
    {4, 1, L::Disc, 53.86, 125.86, 1.68, 1.68},
    {4, 2, L::Disc, 71.86, 125.86, 1.68, 1.68},
    {4, 3, L::Disc, 89.86, 125.86, 1.68, 1.68},
    {4, 4, L::Disc, 107.86, 125.86, 1.68, 1.68},
    {4, 5, L::Disc, 125.86, 125.86, 1.68, 1.68},
};
constexpr Scale kSubWarsScale{5.46, -116.4, -91.1};

Game::Outputs wire_sub_wars(std::uint32_t r, std::uint32_t o) {
  constexpr std::uint32_t kAlways = 1u << kAlwaysRead;
  return {r & 0x1FFF, o & 0x7F, kAlways, binary_speaker(o & 0x80)};
}

TiGame make_sub_wars() {
  TiGame made;
  Game& game = made.game;
  game.id = "subwars";
  game.name = "Sub Wars";
  game.maker = "Tiger";
  game.clock_hz = 550'000;
  game.cycles = kPeriods;
  game.grids = 13;
  game.share = 15;
  game.width = 660;
  game.height = 770;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) { draw_face(surface, {{48, 50, 54}, {}, kSubWarsScale, kSubWarsPrints}); };
  add_lamps(game.lights, kSubWarsLamps, kSubWarsScale);
  game.buttons = {
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", kAlwaysRead, 2, 28, 680, 130, 62, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", kAlwaysRead, 1, 186, 680, 130, 62, ">"),
      key("P1 Fire", "Space, Pad1 A", kAlwaysRead, 4, 502, 680, 130, 62, "Fire", {198, 44, 38}, kWhite),
  };
  made.chip = Model::Tms1200;
  made.program = {"mp3352", 1024, "65ef77b063c94ff4b6c83dace54ea2f75bd3d6a9"};
  made.output_array = {"tms1000_subwars_output.pla", 365, "06a875e114b7757c6f4f1727416d1739ebe60931"};
  made.wire = wire_sub_wars;
  return made;
}

// ---- Black Knight Pinball ----

constexpr Print kBlackKnightPrints[] = {
    {P::Box, 74, 61, 148, 250, {18, 12, 34}},
    {P::Box, 118, 315, 48, 25, {8, 8, 10}},
};
constexpr Lamp kBlackKnightLamps[] = {
    {2, 0, L::Digit, 121, 318, 13, 20},      {1, 0, L::Digit, 134, 318, 13, 20},
    {0, 0, L::Digit, 147, 318, 13, 20},      {4, 1, L::Disc, 135.4, 64.4, 7.2, 7.2},
    {4, 0, L::Disc, 171.4, 71.4, 7.2, 7.2},  {4, 2, L::Disc, 92.4, 80.4, 7.2, 7.2},
    {4, 5, L::Disc, 136.4, 87.4, 7.2, 7.2},  {3, 4, L::Disc, 197.4, 90.4, 7.2, 7.2},
    {7, 3, L::Disc, 148.4, 100.4, 7.2, 7.2}, {4, 4, L::Disc, 117.4, 100.4, 7.2, 7.2},
    {7, 2, L::Disc, 75.4, 113.4, 7.2, 7.2},  {4, 3, L::Disc, 108.4, 118.4, 7.2, 7.2},
    {5, 2, L::Disc, 99.4, 129.4, 7.2, 7.2},  {7, 4, L::Disc, 151.4, 132.4, 7.2, 7.2},
    {5, 0, L::Disc, 123.4, 149.4, 7.2, 7.2}, {6, 1, L::Disc, 173.4, 162.4, 7.2, 7.2},
    {3, 3, L::Disc, 216.4, 193.4, 7.2, 7.2}, {5, 1, L::Disc, 137.4, 206.4, 7.2, 7.2},
    {5, 3, L::Disc, 156.4, 206.4, 7.2, 7.2}, {3, 2, L::Disc, 216.4, 206.4, 7.2, 7.2},
    {5, 4, L::Disc, 115.4, 216.4, 7.2, 7.2}, {3, 1, L::Disc, 216.4, 219.4, 7.2, 7.2},
    {6, 4, L::Disc, 84.4, 227.4, 7.2, 7.2},  {6, 2, L::Disc, 196.4, 232.4, 7.2, 7.2},
    {3, 0, L::Disc, 216.4, 232.4, 7.2, 7.2}, {6, 0, L::Disc, 95.4, 237.4, 7.2, 7.2},
    {6, 3, L::Disc, 179.4, 237.4, 7.2, 7.2}, {8, 4, L::Disc, 114.4, 249.4, 7.2, 7.2},
    {9, 4, L::Disc, 164.4, 249.4, 7.2, 7.2}, {8, 0, L::Disc, 121.4, 257.4, 7.2, 7.2},
    {9, 1, L::Disc, 157.4, 257.4, 7.2, 7.2}, {8, 1, L::Disc, 111.4, 263.4, 7.2, 7.2},
    {9, 0, L::Disc, 167.4, 263.4, 7.2, 7.2}, {7, 0, L::Disc, 101.4, 269.4, 7.2, 7.2},
    {8, 5, L::Disc, 121.4, 270.4, 7.2, 7.2}, {9, 5, L::Disc, 157.4, 270.4, 7.2, 7.2},
    {7, 1, L::Disc, 177.4, 269.4, 7.2, 7.2}, {8, 2, L::Disc, 111.4, 275.4, 7.2, 7.2},
    {9, 3, L::Disc, 167.4, 275.4, 7.2, 7.2}, {8, 3, L::Disc, 121.4, 281.4, 7.2, 7.2},
    {9, 2, L::Disc, 157.4, 281.4, 7.2, 7.2}, {6, 5, L::Disc, 139.4, 292.4, 7.2, 7.2},
};
constexpr Scale kBlackKnightScale{2.99, -198.3, -169.3};

Game::Outputs wire_black_knight(std::uint32_t r, std::uint32_t o) {
  return {r & 0x3FF, o & 0x7F, r & 3, binary_speaker(r & 0x400)};
}

TiGame make_black_knight() {
  TiGame made;
  Game& game = made.game;
  game.id = "ebknight";
  game.name = "Black Knight Pinball";
  game.maker = "Entex";
  game.clock_hz = 5'950'000;
  game.cycles = 102;
  game.grids = 10;
  game.share = 12;
  game.width = 500;
  game.height = 1000;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{26, 26, 60}, {"BLACK KNIGHT", {250, 868}, 18}, kBlackKnightScale, kBlackKnightPrints});
  };
  add_lamps(game.lights, kBlackKnightLamps, kBlackKnightScale);
  game.buttons = {
      key("Left Flipper", "Left, Z, Pad1 LB, Pad1 Left", 0, 2, 27.7, 890, 130, 58, "Left"),
      key("Shoot", "Space, Down, Pad1 A", 0, 1, 185, 890, 130, 58, "Shoot", {198, 44, 38}, kWhite),
      key("Right Flipper", "Right, M, Pad1 RB, Pad1 Right", 0, 4, 342.3, 890, 130, 58, "Right"),
  };
  game.switches = {
      slide("Skill Switch", "2, Pad1 LT", "Skill level",
            {{"1", 1, 0, 102}, {"2", 1, 0, 84}, {"3", 1, 1, 84}, {"4", 1, 1, 77}}, 190, 976, 120, 16),
  };
  made.chip = Model::Tms1100;
  made.program = {"mp1296", 2048, "f60843779f49a8bd28291df3390086e54b9e3f40"};
  made.output_array = {"tms1100_ebknight_output.pla", 365, "6eae12503364cfb1f863df0e57970d3e766ec165"};
  made.wire = wire_black_knight;
  return made;
}

// ---- Zodiac: The Astrology Computer ----

constexpr Print kZodiacPrints[] = {
    {P::Text, 19, 144, 15, 4, {196, 196, 196}, "ARIES"},      {P::Text, 44, 159, 15, 4, {196, 196, 196}, "TAURUS"},
    {P::Text, 84, 159, 15, 4, {196, 196, 196}, "GEMINI"},     {P::Text, 109, 144, 10, 4, {196, 196, 196}, "CANCER"},
    {P::Text, 124, 119, 10, 4, {196, 196, 196}, "LEO"},       {P::Text, 124, 79, 10, 4, {196, 196, 196}, "VIRGO"},
    {P::Text, 109, 54, 10, 4, {196, 196, 196}, "LIBRA"},      {P::Text, 84, 39, 15, 4, {196, 196, 196}, "SCORPIO"},
    {P::Text, 44, 39, 20, 4, {196, 196, 196}, "SAGITTARIUS"}, {P::Text, 19, 54, 15, 4, {196, 196, 196}, "CAPRICORN"},
    {P::Text, 4, 79, 15, 4, {196, 196, 196}, "AQUARIUS"},     {P::Text, 4, 119, 15, 4, {196, 196, 196}, "PISCES"},
};
constexpr Lamp kZodiacLamps[] = {
    {7, 0, L::Digit, 20, 70, 10, 15},          {6, 0, L::Digit, 30, 70, 10, 15},
    {5, 0, L::Digit, 40, 70, 10, 15},          {4, 0, L::Digit, 50, 70, 10, 15},
    {3, 0, L::Digit, 60, 70, 10, 15},          {2, 0, L::Digit, 70, 70, 10, 15},
    {1, 0, L::Digit, 80, 70, 10, 15},          {0, 0, L::Digit, 90, 70, 10, 15},
    {9, 7, L::Disc, 14.55, 144.55, 3.9, 3.9},  {9, 2, L::Disc, 39.55, 159.55, 3.9, 3.9},
    {9, 4, L::Disc, 79.55, 159.55, 3.9, 3.9},  {9, 5, L::Disc, 104.55, 144.55, 3.9, 3.9},
    {9, 1, L::Disc, 119.55, 119.55, 3.9, 3.9}, {9, 3, L::Disc, 119.55, 79.55, 3.9, 3.9},
    {8, 7, L::Disc, 104.55, 54.55, 3.9, 3.9},  {8, 2, L::Disc, 79.55, 39.55, 3.9, 3.9},
    {8, 4, L::Disc, 39.55, 39.55, 3.9, 3.9},   {8, 5, L::Disc, 14.55, 54.55, 3.9, 3.9},
    {8, 1, L::Disc, -0.45, 79.55, 3.9, 3.9},   {8, 3, L::Disc, -0.45, 119.55, 3.9, 3.9},
};
constexpr Scale kZodiacScale{4, 68, -122};

Game::Outputs wire_zodiac(std::uint32_t r, std::uint32_t o) {
  const std::uint32_t lamps = ((o >> 1) & 0x7F) | ((o & 1) << 7);
  return {r & 0x3FF, lamps, (r & 0x1F) | ((r >> 3) & 0x20), binary_speaker(r & 0x400)};
}

TiGame make_zodiac() {
  TiGame made;
  Game& game = made.game;
  game.id = "zodiac";
  game.name = "Zodiac: The Astrology Computer";
  game.maker = "Coleco";
  game.clock_hz = 500'000;
  game.cycles = kPeriods;
  game.grids = 10;
  game.share = 12;
  game.width = 640;
  game.height = 1010;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{44, 8, 20}, {"ZODIAC", {320, 650}, 22}, kZodiacScale, kZodiacPrints});
  };
  add_lamps(game.lights, kZodiacLamps, kZodiacScale);
  game.buttons = {
      key("Letter P", "P, Pad1 X", 3, 1, 19, 690, 112.4, 64, "P", {52, 98, 186}, kWhite),
      key("Key 1", "1, Keypad 1, Pad1 LT", 0, 4, 141.4, 690, 112.4, 64, "1"),
      key("Key 2", "2, Keypad 2, Pad1 Down", 0, 2, 263.8, 690, 112.4, 64, "2"),
      key("Key 3", "3, Keypad 3, Pad1 RT", 0, 1, 386.2, 690, 112.4, 64, "3"),
      key("Letter A", "A", 2, 2, 508.6, 690, 112.4, 64, "A", {52, 98, 186}, kWhite),
      key("Letter L", "L", 3, 2, 19, 762, 112.4, 64, "L", {52, 98, 186}, kWhite),
      key("Key 4", "4, Keypad 4, Pad1 Left", 1, 8, 141.4, 762, 112.4, 64, "4"),
      key("Key 5", "5, Keypad 5, Pad1 A", 1, 4, 263.8, 762, 112.4, 64, "5"),
      key("Key 6", "6, Keypad 6, Pad1 Right", 1, 2, 386.2, 762, 112.4, 64, "6"),
      key("Letter D", "D", 2, 1, 508.6, 762, 112.4, 64, "D", {52, 98, 186}, kWhite),
      key("Letter J", "J, Pad1 LStick", 3, 4, 19, 834, 112.4, 64, "J", {52, 98, 186}, kWhite),
      key("Key 7", "7, Keypad 7, Pad1 LB", 1, 1, 141.4, 834, 112.4, 64, "7"),
      key("Key 8", "8, Keypad 8, Pad1 Up", 2, 8, 263.8, 834, 112.4, 64, "8"),
      key("Key 9", "9, Keypad 9, Pad1 RB", 2, 4, 386.2, 834, 112.4, 64, "9"),
      key("Letter E", "E, Pad1 RStick", 3, 8, 508.6, 834, 112.4, 64, "E", {52, 98, 186}, kWhite),
      key("Key 0", "0, Keypad 0, Pad1 Y", 0, 8, 141.4, 906, 112.4, 64, "0"),
      key("Clear Entry", "Delete, Backspace, Pad1 B", 4, 8, 263.8, 906, 112.4, 64, "Clear", {198, 44, 38}, kWhite),
      key("Enter Date", "Return, Keypad Enter, Pad1 Start", 4, 1, 386.2, 906, 112.4, 64, "Enter", {60, 150, 72},
          kWhite),
  };
  game.switches = {
      slide("Mode Switch", "M, Pad1 Back", "Mode", {{"Horoscope", 5, 1}, {"Preview", 5, 2}, {"Answer", 5, 0}}, 210, 984,
            220, 16),
  };
  made.chip = Model::Tms1100;
  made.program = {"mp3435", 2048, "a7e82d66314a039fcffeddf99919d9f9ad42d61d"};
  made.output_array = {"tms1100_zodiac_output.bin", 32, "315e7ca9a18a06ff7dc0b95c6f119e093b15a41f"};
  made.wire = wire_zodiac;
  return made;
}

// ---- Space Battle ----

constexpr Print kSpaceBattlePrints[] = {
    {P::Box, 476, -38, 1248, 2218, {204, 204, 204}},  {P::Box, 486, -18, 1238, 2178, {0, 0, 0}},
    {P::Disc, 1534, 2020, 110, 110, {204, 204, 204}}, {P::Disc, 566, 12, 110, 110, {204, 204, 204}},
    {P::Box, 840, -400, 500, 320, {8, 8, 10}},
};
constexpr Lamp kSpaceBattleLamps[] = {
    {0, 0, L::Disc, 1366.5, 1679.5, 77, 77}, {0, 1, L::Disc, 1377.5, 1515.5, 77, 77},
    {0, 2, L::Disc, 1224.5, 1603.5, 77, 77}, {0, 3, L::Disc, 1310.5, 1389.5, 77, 77},
    {0, 4, L::Disc, 1160.5, 1462.5, 77, 77}, {0, 5, L::Disc, 1245.5, 1259.5, 77, 77},
    {0, 6, L::Disc, 1091.5, 1323.5, 77, 77}, {0, 7, L::Disc, 1187.5, 1122.5, 77, 77},
    {1, 0, L::Disc, 1033.5, 1207.5, 77, 77}, {1, 1, L::Disc, 1116.5, 993.5, 77, 77},
    {1, 2, L::Disc, 966.5, 1085.5, 77, 77},  {1, 3, L::Disc, 1046.5, 856.5, 77, 77},
    {1, 4, L::Disc, 892.5, 941.5, 77, 77},   {1, 5, L::Disc, 974.5, 710.5, 77, 77},
    {1, 6, L::Disc, 815.5, 785.5, 77, 77},   {1, 7, L::Disc, 910.5, 592.5, 77, 77},
    {2, 0, L::Disc, 745.5, 655.5, 77, 77},   {2, 1, L::Disc, 853.5, 459.5, 77, 77},
    {2, 2, L::Disc, 681.5, 538.5, 77, 77},   {2, 3, L::Disc, 720.5, 390.5, 77, 77},
    {3, 0, L::Disc, 592.5, 1668.5, 77, 77},  {3, 1, L::Disc, 647.5, 1444.5, 77, 77},
    {3, 2, L::Disc, 702.5, 1241.5, 77, 77},  {3, 3, L::Disc, 749.5, 1033.5, 77, 77},
    {4, 0, L::Disc, 680.5, 1811.5, 77, 77},  {4, 1, L::Disc, 818.5, 1649.5, 77, 77},
    {4, 2, L::Disc, 977.5, 1475.5, 77, 77},  {5, 0, L::Disc, 1476.5, 333.5, 77, 77},
    {5, 1, L::Disc, 1424.5, 562.5, 77, 77},  {5, 2, L::Disc, 1366.5, 791.5, 77, 77},
    {5, 3, L::Disc, 1305.5, 1024.5, 77, 77}, {6, 0, L::Disc, 1344.5, 284.5, 77, 77},
    {6, 1, L::Disc, 1221.5, 441.5, 77, 77},  {6, 2, L::Disc, 1114.5, 575.5, 77, 77},
    {7, 0, L::Disc, 1550.5, 2036.5, 77, 77}, {7, 1, L::Disc, 582.5, 28.5, 77, 77},
    {9, 0, L::Digit, 880, -380, 180, 280},   {8, 0, L::Digit, 1120, -380, 180, 280},
};
constexpr Scale kSpaceBattleScale{0.34, -86.9, 151.1};

Game::Outputs wire_space_battle(std::uint32_t r, std::uint32_t o) {
  return {r & 0x3FF, o & 0xFF, r & 3, binary_speaker(r & 0x400)};
}

TiGame make_space_battle() {
  TiGame made;
  Game& game = made.game;
  game.id = "esbattle";
  game.name = "Space Battle";
  game.maker = "Entex";
  game.clock_hz = 450'000;
  game.cycles = kPeriods;
  game.grids = 10;
  game.share = 12;
  game.width = 560;
  game.height = 1080;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{40, 50, 92}, {"SPACE BATTLE", {280, 910}, 18}, kSpaceBattleScale, kSpaceBattlePrints});
  };
  add_lamps(game.lights, kSpaceBattleLamps, kSpaceBattleScale);
  game.buttons = {
      key("P1 Fire 1", "Space, Pad1 A", 0, 1, 19, 970, 66, 56, "Fire 1", {198, 44, 38}, kWhite),
      key("P1 Fire 2", "N, Pad1 B", 0, 2, 95, 970, 66, 56, "Fire 2", {198, 44, 38}, kWhite),
      key("P1 Launch", "M, Pad1 X", 0, 4, 171, 970, 66, 56, "Launch", {226, 190, 52}),
      key("P2 Fire 1", "Q, Pad2 A", 1, 1, 323, 970, 66, 56, "Fire 1", {198, 44, 38}, kWhite),
      key("P2 Fire 2", "E, Pad2 B", 1, 2, 399, 970, 66, 56, "Fire 2", {198, 44, 38}, kWhite),
      key("P2 Launch", "R, Pad2 X", 1, 4, 475, 970, 66, 56, "Launch", {226, 190, 52}),
  };
  game.switches = {
      slide("Players Switch", "3, Pad1 Back", "Players", {{"1", 1, 8}, {"2", 1, 0}}, 245, 950, 70, 16),
  };
  made.chip = Model::Tms1000;
  made.program = {"en-6004_mp0920", 1024, "be855054b4a98b05b34fd931d5c247c5c0f9b036"};
  made.output_array = {"tms1000_esbattle_output.pla", 365, "a5a9dc9bef8adb761845ad548058b55e970517d3"};
  made.wire = wire_space_battle;
  return made;
}

// ---- Blast It ----

constexpr Print kBlastItPrints[] = {
    {P::Box, 24.5, 9, 27.5, 13, {204, 204, 204}},
    {P::Box, 25, 9.5, 26.5, 12, {0, 0, 0}},
    {P::Text, 3.5, 12.75, 20, 5.5, {204, 204, 204}, "SCORE"},
    {P::Box, 5, 50, 66, 20, {0, 0, 0}},
};
constexpr Lamp kBlastItLamps[] = {
    {7, 0, L::Digit, 32, 11, 6, 9},     {8, 0, L::Digit, 38, 11, 6, 9},     {9, 0, L::Digit, 44, 11, 6, 9},
    {0, 6, L::Box, 10, 30, 5, 1.7},     {1, 6, L::Box, 18.5, 30, 5, 1.7},   {2, 6, L::Box, 27, 30, 5, 1.7},
    {3, 6, L::Box, 35.5, 30, 5, 1.7},   {4, 6, L::Box, 44, 30, 5, 1.7},     {5, 6, L::Box, 52.5, 30, 5, 1.7},
    {6, 6, L::Box, 61, 30, 5, 1.7},     {0, 5, L::Box, 10, 37.3, 5, 1.7},   {1, 5, L::Box, 18.5, 37.3, 5, 1.7},
    {2, 5, L::Box, 27, 37.3, 5, 1.7},   {3, 5, L::Box, 35.5, 37.3, 5, 1.7}, {4, 5, L::Box, 44, 37.3, 5, 1.7},
    {5, 5, L::Box, 52.5, 37.3, 5, 1.7}, {6, 5, L::Box, 61, 37.3, 5, 1.7},   {0, 4, L::Box, 10, 44.6, 5, 1.7},
    {1, 4, L::Box, 18.5, 44.6, 5, 1.7}, {2, 4, L::Box, 27, 44.6, 5, 1.7},   {3, 4, L::Box, 35.5, 44.6, 5, 1.7},
    {4, 4, L::Box, 44, 44.6, 5, 1.7},   {5, 4, L::Box, 52.5, 44.6, 5, 1.7}, {6, 4, L::Box, 61, 44.6, 5, 1.7},
    {0, 0, L::Box, 10, 73.8, 5, 1.7},   {1, 0, L::Box, 18.5, 73.8, 5, 1.7}, {2, 0, L::Box, 27, 73.8, 5, 1.7},
    {3, 0, L::Box, 35.5, 73.8, 5, 1.7}, {4, 0, L::Box, 44, 73.8, 5, 1.7},   {5, 0, L::Box, 52.5, 73.8, 5, 1.7},
    {6, 0, L::Box, 61, 73.8, 5, 1.7},   {0, 3, L::Box, 11.5, 51.9, 2, 2},   {1, 3, L::Box, 20, 51.9, 2, 2},
    {2, 3, L::Box, 28.5, 51.9, 2, 2},   {3, 3, L::Box, 37, 51.9, 2, 2},     {4, 3, L::Box, 45.5, 51.9, 2, 2},
    {5, 3, L::Box, 54, 51.9, 2, 2},     {6, 3, L::Box, 62.5, 51.9, 2, 2},   {0, 2, L::Box, 11.5, 59.2, 2, 2},
    {1, 2, L::Box, 20, 59.2, 2, 2},     {2, 2, L::Box, 28.5, 59.2, 2, 2},   {3, 2, L::Box, 37, 59.2, 2, 2},
    {4, 2, L::Box, 45.5, 59.2, 2, 2},   {5, 2, L::Box, 54, 59.2, 2, 2},     {6, 2, L::Box, 62.5, 59.2, 2, 2},
    {0, 1, L::Box, 11.5, 66.5, 2, 2},   {1, 1, L::Box, 20, 66.5, 2, 2},     {2, 1, L::Box, 28.5, 66.5, 2, 2},
    {3, 1, L::Box, 37, 66.5, 2, 2},     {4, 1, L::Box, 45.5, 66.5, 2, 2},   {5, 1, L::Box, 54, 66.5, 2, 2},
    {6, 1, L::Box, 62.5, 66.5, 2, 2},
};
constexpr Scale kBlastItScale{8.68, -19.9, -59.4};

Game::Outputs wire_blast_it(std::uint32_t r, std::uint32_t o) {
  return {(r >> 1) & 0x3FF, o & 0x7F, (r >> 3) & 1, binary_speaker(r & 0x1)};
}

TiGame make_blast_it() {
  TiGame made;
  Game& game = made.game;
  game.id = "blastit";
  game.name = "Blast It";
  game.maker = "Entex";
  game.clock_hz = 425'000;
  game.cycles = kPeriods;
  game.grids = 10;
  game.share = 12;
  game.width = 620;
  game.height = 770;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{46, 30, 70}, {"BLAST IT", {310, 652}, 18}, kBlastItScale, kBlastItPrints});
  };
  add_lamps(game.lights, kBlastItLamps, kBlastItScale);
  game.buttons = {
      key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 2, 23, 680, 130, 64, "<"),
      key("P1 Right", "Right, Pad1 Right, Pad1 LStickRight", 0, 1, 171, 680, 130, 64, ">"),
      key("Serve", "Space, Up, Pad1 A, Pad1 Up", 0, 4, 467, 680, 130, 64, "Serve", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"Am", 0, 8}, {"Pro", 0, 0}}, 320, 720, 70, 16),
  };
  made.chip = Model::Tms1000;
  made.program = {"mp0230", 1024, "76cd8c0e04368aa2150d428018643e1d0b9adda0"};
  made.output_array = {"tms1000_blastit_output.pla", 365, "99706d5ad58a76d47446576fac18964e602171c8"};
  made.wire = wire_blast_it;
  return made;
}

// ---- Quickfire ----

constexpr Print kQuickfirePrints[] = {
    {P::Box, 7, 9, 10, 6, {8, 8, 10}},
    {P::Disc, 1, 1, 6, 6, {40, 12, 10}},
    {P::Disc, 9, 1, 6, 6, {40, 12, 10}},
    {P::Disc, 17, 1, 6, 6, {40, 12, 10}},
};
constexpr Lamp kQuickfireLamps[] = {
    {0, 0, L::Digit, 12, 9.4, 3.6, 5.2},  {0, 7, L::Box, 10.6, 9.7, 0.5, 2.1},   {0, 7, L::Box, 10.6, 12.2, 0.5, 2.1},
    {0, 8, L::Disc, 3.4, 11.4, 1.4, 1.4}, {0, 9, L::Disc, 19.2, 11.4, 1.4, 1.4}, {0, 10, L::Disc, 1.7, 1.7, 4.6, 4.6},
    {0, 11, L::Disc, 9.7, 1.7, 4.6, 4.6}, {0, 12, L::Disc, 17.7, 1.7, 4.6, 4.6},
};
constexpr Scale kQuickfireScale{20, 40, 20};

Game::Outputs wire_quickfire(std::uint32_t r, std::uint32_t o) {
  const std::uint32_t digits = ((o >> 1) & 0x7F) | ((o & 1) << 7);
  const std::uint32_t lamps = ((r >> 3) & 3) | ((r >> 4) & 0x1C);
  return {1, digits | (lamps << 8), ((r >> 1) & 3) | ((r >> 3) & 4), binary_speaker(r & 0x200)};
}

TiGame make_quickfire() {
  TiGame made;
  Game& game = made.game;
  game.id = "qfire";
  game.name = "Quickfire";
  game.maker = "Electroplay";
  game.clock_hz = 375'000;
  game.cycles = kPeriods;
  game.grids = 1;
  game.share = 1;
  game.width = 560;
  game.height = 640;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{116, 30, 28}, {"QUICKFIRE", {280, 340}, 22}, kQuickfireScale, kQuickfirePrints});
  };
  add_lamps(game.lights, kQuickfireLamps, kQuickfireScale, {255, 120, 60});
  game.buttons = {
      key("Target 1", "Left, Pad1 X, Pad1 Left", 2, 9, 27.7, 380, 150, 84, "Target 1", {224, 118, 40}),
      key("Target 2", "Up, Pad1 Y, Pad1 Up", 2, 10, 205, 380, 150, 84, "Target 2", {224, 118, 40}),
      key("Target 3", "Right, Pad1 B, Pad1 Right", 2, 12, 382.3, 380, 150, 84, "Target 3", {224, 118, 40}),
      key("Trigger", "Space, Pad1 A", 2, 8, 200, 476, 160, 60, "Trigger", {198, 44, 38}, kWhite),
  };
  game.switches = {
      slide("Game Switch", "1, Pad1 Back", "Game",
            {{"1", 0, 0}, {"2", 0, 8}, {"3", 0, 4}, {"4", 0, 2}, {"5", 0, 1}, {"6", 0, 6}}, 60, 590, 220, 16),
      slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"A", 1, 4}, {"B", 1, 2}, {"C", 1, 1}}, 380, 590, 110, 16),
  };
  made.chip = Model::Tms1000;
  made.program = {"mp3260", 1024, "6129584c55a1629b458694cdc97edccb77ab00ba"};
  made.output_array = {"tms1000_qfire_output.pla", 365, "c8faeff0f88bfea8f032ce5bc583f049e8930c11"};
  made.wire = wire_quickfire;
  return made;
}

// ---- Poker ----

constexpr Print kPokerPrints[] = {
    {P::Box, 0, 0.5, 114, 32.5, {0, 0, 0}},
    {P::Box, 0, 6, 54, 0.5, {217, 217, 217}},
    {P::Box, 0, 32.5, 54, 0.5, {217, 217, 217}},
    {P::Box, 0, 6.25, 0.5, 26.5, {217, 217, 217}},
    {P::Box, 53.5, 6.25, 0.5, 26.5, {217, 217, 217}},
    {P::Box, 60, 6, 54, 0.5, {217, 217, 217}},
    {P::Box, 60, 32.5, 54, 0.5, {217, 217, 217}},
    {P::Box, 60, 6.25, 0.5, 26.5, {217, 217, 217}},
    {P::Box, 113.5, 6.25, 0.5, 26.5, {217, 217, 217}},
    {P::Text, 2, 1, 50, 4, {230, 230, 230}, "DEALER"},
    {P::Text, 62, 1, 10, 4, {230, 230, 230}, "5"},
    {P::Text, 72, 1, 10, 4, {230, 230, 230}, "4"},
    {P::Text, 82, 1, 10, 4, {230, 230, 230}, "3"},
    {P::Text, 92, 1, 10, 4, {230, 230, 230}, "2"},
    {P::Text, 102, 1, 10, 4, {230, 230, 230}, "1"},
};
constexpr Lamp kPokerLamps[] = {
    {9, 0, L::Digit, 2, 12, 10, 15},       {9, 13, L::Falling, 7, 19.6, 3, 4.6},
    {8, 0, L::Digit, 12, 12, 10, 15},      {8, 13, L::Falling, 17, 19.6, 3, 4.6},
    {7, 0, L::Digit, 22, 12, 10, 15},      {7, 13, L::Falling, 27, 19.6, 3, 4.6},
    {6, 0, L::Digit, 32, 12, 10, 15},      {6, 13, L::Falling, 37, 19.6, 3, 4.6},
    {5, 0, L::Digit, 42, 12, 10, 15},      {5, 13, L::Falling, 47, 19.6, 3, 4.6},
    {10, 0, L::Digit, 52, 12, 10, 15},     {10, 13, L::Falling, 57, 19.6, 3, 4.6},
    {4, 0, L::Digit, 62, 12, 10, 15},      {4, 13, L::Falling, 67, 19.6, 3, 4.6},
    {3, 0, L::Digit, 72, 12, 10, 15},      {3, 13, L::Falling, 77, 19.6, 3, 4.6},
    {2, 0, L::Digit, 82, 12, 10, 15},      {2, 13, L::Falling, 87, 19.6, 3, 4.6},
    {1, 0, L::Digit, 92, 12, 10, 15},      {1, 13, L::Falling, 97, 19.6, 3, 4.6},
    {0, 0, L::Digit, 102, 12, 10, 15},     {0, 13, L::Falling, 107, 19.6, 3, 4.6},
    {9, 10, L::Diamond, 3.5, 7.5, 4, 4},   {9, 8, L::Heart, 7, 7.5, 4, 4},
    {9, 11, L::Club, 2.5, 27.5, 4, 4},     {9, 9, L::Spade, 6, 27.5, 4, 4},
    {8, 10, L::Diamond, 13.5, 7.5, 4, 4},  {8, 8, L::Heart, 17, 7.5, 4, 4},
    {8, 11, L::Club, 12.5, 27.5, 4, 4},    {8, 9, L::Spade, 16, 27.5, 4, 4},
    {7, 10, L::Diamond, 23.5, 7.5, 4, 4},  {7, 8, L::Heart, 27, 7.5, 4, 4},
    {7, 11, L::Club, 22.5, 27.5, 4, 4},    {7, 9, L::Spade, 26, 27.5, 4, 4},
    {6, 10, L::Diamond, 33.5, 7.5, 4, 4},  {6, 8, L::Heart, 37, 7.5, 4, 4},
    {6, 11, L::Club, 32.5, 27.5, 4, 4},    {6, 9, L::Spade, 36, 27.5, 4, 4},
    {5, 10, L::Diamond, 43.5, 7.5, 4, 4},  {5, 8, L::Heart, 47, 7.5, 4, 4},
    {5, 11, L::Club, 42.5, 27.5, 4, 4},    {5, 9, L::Spade, 46, 27.5, 4, 4},
    {10, 10, L::Diamond, 53.5, 7.5, 4, 4}, {10, 8, L::Heart, 57, 7.5, 4, 4},
    {10, 11, L::Club, 52.5, 27.5, 4, 4},   {10, 9, L::Spade, 56, 27.5, 4, 4},
    {4, 10, L::Diamond, 63.5, 7.5, 4, 4},  {4, 8, L::Heart, 67, 7.5, 4, 4},
    {4, 11, L::Club, 62.5, 27.5, 4, 4},    {4, 9, L::Spade, 66, 27.5, 4, 4},
    {3, 10, L::Diamond, 73.5, 7.5, 4, 4},  {3, 8, L::Heart, 77, 7.5, 4, 4},
    {3, 11, L::Club, 72.5, 27.5, 4, 4},    {3, 9, L::Spade, 76, 27.5, 4, 4},
    {2, 10, L::Diamond, 83.5, 7.5, 4, 4},  {2, 8, L::Heart, 87, 7.5, 4, 4},
    {2, 11, L::Club, 82.5, 27.5, 4, 4},    {2, 9, L::Spade, 86, 27.5, 4, 4},
    {1, 10, L::Diamond, 93.5, 7.5, 4, 4},  {1, 8, L::Heart, 97, 7.5, 4, 4},
    {1, 11, L::Club, 92.5, 27.5, 4, 4},    {1, 9, L::Spade, 96, 27.5, 4, 4},
    {0, 10, L::Diamond, 103.5, 7.5, 4, 4}, {0, 8, L::Heart, 107, 7.5, 4, 4},
    {0, 11, L::Club, 102.5, 27.5, 4, 4},   {0, 9, L::Spade, 106, 27.5, 4, 4},
};
constexpr Scale kPokerScale{6.4, 15.2, 6.8};

Game::Outputs wire_poker(std::uint32_t r, std::uint32_t o) {
  const std::uint32_t cards = (o & 0x7F) | ((o << 6) & 0x2000) | ((r >> 3) & 0xF00);
  constexpr std::uint32_t kSwing = 1u << 16; // the oscillator's side
  return {r & 0x7FF, cards, r & 0x7F, binary_speaker((r & 0x8000) != 0 ? r & kSwing : 0)};
}

TiGame make_poker() {
  TiGame made;
  Game& game = made.game;
  game.id = "gpoker";
  game.name = "Poker";
  game.maker = "Gakken";
  game.clock_hz = 375'000;
  game.cycles = kPeriods;
  game.grids = 11;
  game.share = 13;
  game.width = 760;
  game.height = 620;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{30, 60, 44}, {"POKER", {380, 262}, 22}, kPokerScale, kPokerPrints});
  };
  add_lamps(game.lights, kPokerLamps, kPokerScale, {90, 255, 220}, {90, 255, 220});
  game.buttons = {
      key("Key 7", "7, Keypad 7, Pad1 LB", 1, 2, 22.2, 296, 130, 68, "7"),
      key("Key 8", "8, Keypad 8, Pad1 Up", 2, 2, 168.6, 296, 130, 68, "8"),
      key("Key 9", "9, Keypad 9, Pad1 RB", 3, 2, 315, 296, 130, 68, "9"),
      key("Deal", "D, Pad1 X", 3, 2, 461.4, 296, 130, 68, "Deal", {60, 150, 72}, kWhite),
      key("Key 4", "4, Keypad 4, Pad1 Left", 4, 1, 22.2, 372, 130, 68, "4"),
      key("Key 5", "5, Keypad 5, Pad1 A", 5, 1, 168.6, 372, 130, 68, "5"),
      key("Key 6", "6, Keypad 6, Pad1 Right", 0, 2, 315, 372, 130, 68, "6"),
      key("Bet", "B, Pad1 LStick", 6, 8, 461.4, 372, 130, 68, "Bet", {224, 118, 40}),
      key("Key 1", "1, Keypad 1, Pad1 LT", 1, 1, 22.2, 448, 130, 68, "1"),
      key("Key 2", "2, Keypad 2, Pad1 Down", 2, 1, 168.6, 448, 130, 68, "2"),
      key("Key 3", "3, Keypad 3, Pad1 RT", 3, 1, 315, 448, 130, 68, "3"),
      key("Call", "C, Pad1 RStick", 6, 1, 461.4, 448, 130, 68, "Call", {224, 118, 40}),
      key("Clear Entry", "Delete, Backspace, Pad1 B", 3, 8, 607.8, 448, 130, 68, "CE", {198, 44, 38}, kWhite),
      key("Key 0", "0, Keypad 0, Pad1 Y", 0, 1, 22.2, 524, 130, 68, "0"),
      key("Go", "Return, Pad1 Start, Keypad Enter", 0, 4, 315, 524, 130, 68, "Go", {60, 150, 72}, kWhite),
      key("Total", "T, Pad1 Back", 6, 2, 461.4, 524, 130, 68, "Total", {224, 118, 40}),
      key("Clear All", "End", 5, 8, 607.8, 524, 130, 68, "AC", {198, 44, 38}, kWhite),
  };
  made.chip = Model::Tms1370;
  made.program = {"mp2105", 2048, "d14f00ba9f57e437264d972baa14a14a28ff8719"};
  made.output_array = {"tms1100_gpoker_output.pla", 365, "cc3abd89afb1d2145dc47636553ccd0ba7de70d9"};
  made.extra = Extra::Beeper;
  made.wire = wire_poker;
  return made;
}

} // namespace

std::vector<const TiGame*> pastime_games() {
  static const TiGame kMatchNumber = make_match_number();
  static const TiGame kElectronicIq = make_electronic_iq();
  static const TiGame kPowerHousePinball = make_power_house_pinball();
  static const TiGame kStrobe = make_strobe();
  static const TiGame kLaserBattle = make_laser_battle();
  static const TiGame kElectronicMasterMind = make_electronic_master_mind();
  static const TiGame kAstro = make_astro();
  static const TiGame kMonkeySee = make_monkey_see();
  static const TiGame kSubWars = make_sub_wars();
  static const TiGame kBlackKnight = make_black_knight();
  static const TiGame kZodiac = make_zodiac();
  static const TiGame kSpaceBattle = make_space_battle();
  static const TiGame kBlastIt = make_blast_it();
  static const TiGame kQuickfire = make_quickfire();
  static const TiGame kPoker = make_poker();
  return {&kMatchNumber, &kElectronicIq, &kPowerHousePinball,
          &kStrobe,      &kLaserBattle,  &kElectronicMasterMind,
          &kAstro,       &kMonkeySee,    &kSubWars,
          &kBlackKnight, &kZodiac,       &kSpaceBattle,
          &kBlastIt,     &kQuickfire,    &kPoker};
}

} // namespace vitrine::cores::tms1000
