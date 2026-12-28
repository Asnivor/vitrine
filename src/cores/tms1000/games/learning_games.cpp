// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME src/mame/handheld/hh_tms1k.cpp (how the lights, buttons and loudspeakers are wired; BSD-3-Clause)
// and MAME src/mame/layout/{ditto, lilprofo, lilprof, mathmagi}.lay (where the lights and the print lie; CC0-1.0)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for Vitrine's own machine, with
// the buttons laid out anew.

// The calculators that ask the questions, and Ditto.

#include "cores/handhelds/shapes.h"
#include "cores/tms1000/games/faces.h"
#include "cores/tms1000/games/games.h"

#include <array>
#include <cstddef>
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

// The bars a to g of a digit, from the outputs that light them.
[[nodiscard]] std::uint32_t bars(std::uint32_t outputs, const std::array<int, 7>& lines) {
  std::uint32_t segments = 0;
  for (std::size_t bar = 0; bar < lines.size(); ++bar) {
    segments |= ((outputs >> lines[bar]) & 1) << bar;
  }
  return segments;
}

// ---- Ditto ----

constexpr Print kDittoPrints[] = {
    {P::Text, 0.5, 0.1, 7, 0.7, {200, 200, 200}, "GAME 1"},
    {P::Text, 0.5, 15.3, 7, 0.7, {200, 200, 200}, "GAME 2"},
    {P::Text, 8.5, 0.1, 7, 0.7, {200, 200, 200}, "AGAIN"},
    {P::Text, 8.5, 15.3, 7, 0.7, {200, 200, 200}, "LAST"},
};
constexpr Lamp kDittoLamps[] = {
    {0, 0, L::Disc, 4.92, 4.92, 0.96, 0.96},
    {0, 1, L::Disc, 4.92, 10.12, 0.96, 0.96},
    {0, 2, L::Disc, 10.12, 4.92, 0.96, 0.96},
    {0, 3, L::Disc, 10.12, 10.12, 0.96, 0.96},
};
constexpr Scale kDittoScale{34, 8, 24};

Game::Outputs wire_ditto(std::uint32_t r, std::uint32_t o) {
  constexpr std::uint32_t kAlways = 1u << kAlwaysRead;
  // O5 and O6 drive the two ends of the loudspeaker
  const int level = (static_cast<int>((o >> 5) & 1) - static_cast<int>((o >> 6) & 1)) * Game::kSpeakerFull;
  return {1, r & 0x0F, kAlways, level};
}

TiGame make_ditto() {
  TiGame made;
  Game& game = made.game;
  game.id = "ditto";
  game.name = "Ditto";
  game.maker = "Tiger";
  game.clock_hz = 275'000;
  game.cycles = kPeriods;
  game.grids = 1;
  game.share = 1;
  game.width = 560;
  game.height = 590;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{34, 34, 38}, {"DITTO", {280, 296}, 20}, kDittoScale, kDittoPrints});
  };
  add_lamps(game.lights, kDittoLamps, kDittoScale);
  game.buttons = {
      round_key("Yellow Button", "1, Pad1 X", kAlwaysRead, 1, 42, 58, 204, "", {204, 204, 26}),
      round_key("Blue Button", "2, Pad1 A", kAlwaysRead, 2, 42, 330, 204, "", {51, 77, 204}),
      round_key("Red Button", "3, Pad1 Y", kAlwaysRead, 4, 314, 58, 204, "", {204, 26, 51}),
      round_key("Orange Button", "4, Pad1 B", kAlwaysRead, 8, 314, 330, 204, "", {204, 102, 26}),
  };
  made.chip = Model::Tms1700;
  made.program = {"mp1801", 512, "4ec334be6835688413637ff9d9d7a5f0d61eba27"};
  made.output_array = {"tms1000_ditto_output.pla", 365, "e95415e51ffbe5da3bde1484fcd20467dde9f09a"};
  made.wire = wire_ditto;
  return made;
}

// ---- Wiz-A-Tron ----

constexpr Print kWizatronPrints[] = {
    {P::Box, -2, -3, 94, 21, {26, 8, 10}},
};
constexpr Lamp kWizatronLamps[] = {
    {8, 0, L::Digit, 0, 0, 10, 15},        {7, 0, L::Digit, 10, 0, 10, 15},      {5, 0, L::Digit, 30, 0, 10, 15},
    {4, 0, L::Digit, 40, 0, 10, 15},       {2, 0, L::Digit, 60, 0, 10, 15},      {1, 0, L::Digit, 70, 0, 10, 15},
    {0, 0, L::Digit, 80, 0, 10, 15},       {3, 0, L::Box, 51, 3.6, 7.5, 1.3},    {3, 6, L::Box, 51, 9, 7.5, 1.3},
    {6, 6, L::Falling, 21, 0.5, 3.4, 6},   {6, 1, L::Rising, 25.6, 0.5, 3.4, 6}, {6, 4, L::Rising, 21, 8.5, 3.4, 6},
    {6, 2, L::Falling, 25.6, 8.5, 3.4, 6}, {6, 5, L::Box, 21, 7, 8, 1},          {6, 0, L::Disc, 24.1, 2.5, 1.8, 1.8},
    {6, 3, L::Disc, 24.1, 10.7, 1.8, 1.8},
};
constexpr Scale kWizatronScale{4.7, 28.5, 60};

Game::Outputs wire_wizatron(std::uint32_t r, std::uint32_t o) { return {r & 0x1FF, o & 0x7F, (o >> 1) & 0x0F, 0}; }

TiGame make_wizatron() {
  TiGame made;
  Game& game = made.game;
  game.id = "wizatron";
  game.name = "Wiz-A-Tron";
  game.maker = "Texas Instruments";
  game.clock_hz = 250'000;
  game.cycles = kPeriods;
  game.grids = 9;
  game.share = 10;
  game.width = 480;
  game.height = 600;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{38, 86, 150}, {"WIZ-A-TRON", {240, 206}, 26}, kWizatronScale, kWizatronPrints});
  };
  add_lamps(game.lights, kWizatronLamps, kWizatronScale);
  game.buttons = {
      key("Key 7", "7, Keypad 7, Pad1 LB", 3, 1, 26, 250, 96, 72, "7"),
      key("Key 8", "8, Keypad 8, Pad1 Up", 3, 2, 136, 250, 96, 72, "8"),
      key("Key 9", "9, Keypad 9, Pad1 RB", 3, 4, 246, 250, 96, 72, "9"),
      key("Divide", "Slash, Keypad Slash", 3, 8, 356, 250, 96, 72, "/", {224, 118, 40}),
      key("Key 4", "4, Keypad 4, Pad1 Left", 2, 1, 26, 334, 96, 72, "4"),
      key("Key 5", "5, Keypad 5, Pad1 A", 2, 2, 136, 334, 96, 72, "5"),
      key("Key 6", "6, Keypad 6, Pad1 Right", 2, 4, 246, 334, 96, 72, "6"),
      key("Times", "X, Keypad Asterisk", 2, 8, 356, 334, 96, 72, "X", {224, 118, 40}),
      key("Key 1", "1, Keypad 1, Pad1 LT", 1, 1, 26, 418, 96, 72, "1"),
      key("Key 2", "2, Keypad 2, Pad1 Down", 1, 2, 136, 418, 96, 72, "2"),
      key("Key 3", "3, Keypad 3, Pad1 RT", 1, 4, 246, 418, 96, 72, "3"),
      key("Minus", "Minus, Keypad Minus", 1, 8, 356, 418, 96, 72, "-", {224, 118, 40}),
      key("Clear", "C, Delete, Pad1 B", 0, 1, 26, 502, 96, 72, "C", {198, 44, 38}, kWhite),
      key("Key 0", "0, Keypad 0, Pad1 Y", 0, 2, 136, 502, 96, 72, "0"),
      key("Enter", "Return, E, Keypad Enter, Pad1 Start", 0, 4, 246, 502, 96, 72, "=", {198, 44, 38}, kWhite),
      key("Plus", "Equals, Keypad Plus", 0, 8, 356, 502, 96, 72, "+", {224, 118, 40}),
  };
  made.chip = Model::Tms0970;
  made.program = {"tmc0907nl_za0379_bsp", 1024, "b1f27e1f13f4db3b052dd50fb08dbf9c4d8db26e"};
  made.instruction_array = {"tms0970_common1_instr.pla", 782, "60a0a3c49ce330bce0c27f15f81d61461d0432ce"};
  made.micro_array = {"tms0970_common2_micro.pla", 860, "bff3be9af0e322986f6e545b567c97d70e135c93"};
  made.output_array = {"tms0980_wizatron_output.pla", 352, "e9fadcef688309adbe6c1c0545aac6883ce4a1ac"};
  made.segment_array = {"tms0980_common2_segment.pla", 157, "08bc4b597686a7aa8b2c9f43b85b62747ffd455b"};
  made.wire = wire_wizatron;
  return made;
}

// ---- Little Professor ----

constexpr Print kLittleProfessorPrints[] = {
    {P::Box, -2, -3, 94, 21, {26, 8, 10}},
};
constexpr Lamp kLittleProfessorLamps[] = {
    {8, 0, L::Digit, 0, 0, 10, 15},        {7, 0, L::Digit, 10, 0, 10, 15},      {5, 0, L::Digit, 30, 0, 10, 15},
    {4, 0, L::Digit, 40, 0, 10, 15},       {2, 0, L::Digit, 60, 0, 10, 15},      {1, 0, L::Digit, 70, 0, 10, 15},
    {0, 0, L::Digit, 80, 0, 10, 15},       {3, 7, L::Box, 51, 3.6, 7.5, 1.3},    {3, 7, L::Box, 51, 9, 7.5, 1.3},
    {6, 6, L::Falling, 21, 0.5, 3.4, 6},   {6, 5, L::Rising, 25.6, 0.5, 3.4, 6}, {6, 4, L::Rising, 21, 8.5, 3.4, 6},
    {6, 3, L::Falling, 25.6, 8.5, 3.4, 6}, {6, 1, L::Box, 21, 7, 8, 1},          {6, 0, L::Disc, 24.1, 2.5, 1.8, 1.8},
    {6, 2, L::Disc, 24.1, 10.7, 1.8, 1.8},
};
constexpr Scale kLittleProfessorScale{4.7, 28.5, 60};

Game::Outputs wire_little_professor(std::uint32_t r, std::uint32_t o) {
  const std::uint32_t digits = (r & 7) | ((r << 1) & 0x1F0);
  constexpr std::uint32_t kEquals = 1u << 3; // whose bars O7 lights with any of the digits
  const std::uint32_t asked = (o & 7) | ((o >> 1) & 0x18);
  return {digits | (digits != 0 ? kEquals : 0), bars(o, {5, 6, 0, 1, 2, 3, 4}) | (o & 0x80), asked, 0};
}

TiGame make_little_professor() {
  TiGame made;
  Game& game = made.game;
  game.id = "lilprof";
  game.name = "Little Professor";
  game.maker = "Texas Instruments";
  game.clock_hz = 250'000;
  game.cycles = kPeriods;
  game.grids = 9;
  game.share = 10;
  game.width = 480;
  game.height = 650;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface,
              {{214, 160, 46}, {"LITTLE PROFESSOR", {240, 200}, 24}, kLittleProfessorScale, kLittleProfessorPrints});
  };
  add_lamps(game.lights, kLittleProfessorLamps, kLittleProfessorScale);
  game.buttons = {
      key("Level", "L, Pad1 X", 3, 8, 356, 232, 96, 68, "Level", {226, 190, 52}),
      key("Key 7", "7, Keypad 7, Pad1 LB", 2, 1, 26, 312, 96, 68, "7"),
      key("Key 8", "8, Keypad 8, Pad1 Up", 2, 2, 136, 312, 96, 68, "8"),
      key("Key 9", "9, Keypad 9, Pad1 RB", 2, 4, 246, 312, 96, 68, "9"),
      key("Divide", "Slash, Keypad Slash", 2, 8, 356, 312, 96, 68, "/", {224, 118, 40}),
      key("Key 4", "4, Keypad 4, Pad1 Left", 1, 1, 26, 392, 96, 68, "4"),
      key("Key 5", "5, Keypad 5, Pad1 A", 1, 2, 136, 392, 96, 68, "5"),
      key("Key 6", "6, Keypad 6, Pad1 Right", 1, 4, 246, 392, 96, 68, "6"),
      key("Times", "X, Keypad Asterisk", 1, 8, 356, 392, 96, 68, "X", {224, 118, 40}),
      key("Key 1", "1, Keypad 1, Pad1 LT", 0, 1, 26, 472, 96, 68, "1"),
      key("Key 2", "2, Keypad 2, Pad1 Down", 0, 2, 136, 472, 96, 68, "2"),
      key("Key 3", "3, Keypad 3, Pad1 RT", 0, 4, 246, 472, 96, 68, "3"),
      key("Minus", "Minus, Keypad Minus", 0, 8, 356, 472, 96, 68, "-", {224, 118, 40}),
      key("Set", "S, Pad1 Back", 3, 4, 26, 552, 96, 68, "Set", {226, 190, 52}),
      key("Key 0", "0, Keypad 0, Pad1 Y", 4, 2, 136, 552, 96, 68, "0"),
      key("Go", "Return, Pad1 Start, Keypad Enter", 4, 4, 246, 552, 96, 68, "Go", {60, 150, 72}, kWhite),
      key("Plus", "Equals, Keypad Plus", 4, 8, 356, 552, 96, 68, "+", {224, 118, 40}),
  };
  made.chip = Model::Tms0970;
  made.program = {"tmc1993nl", 1024, "7e1542045d1e731cea81a639c9ac9e91bb233b15"};
  made.instruction_array = {"tms0970_common1_instr.pla", 782, "60a0a3c49ce330bce0c27f15f81d61461d0432ce"};
  made.micro_array = {"tms0970_common2_micro.pla", 860, "bff3be9af0e322986f6e545b567c97d70e135c93"};
  made.output_array = {"tms0980_lilprof_output.pla", 352, "57891ffeaf34aafe8a915086c6d2feb78f5113af"};
  made.segment_array = {"tms0980_common3_segment.pla", 157, "e0145c729695a4f962970aee0571d42cee6f5a9e"};
  made.wire = wire_little_professor;
  return made;
}

// ---- Mathemagician ----

// The output array has not been read: hap worked these words out from what the display must show.
constexpr std::array<std::uint16_t, 32> kMathemagicianOutputs = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F, 0x53, 0x50, 0x08, 0x79, 0x40, 0x00,
    0x00, 0x40, 0x08, 0x7C, 0x02, 0x42, 0x06, 0x6E, 0x01, 0x41, 0x09, 0,    0,    0x5C, 0,    0x3D};

constexpr Print kMathemagicianPrints[] = {
    {P::Box, -2, -1, 104, 29, {26, 8, 10}},
};
constexpr Lamp kMathemagicianLamps[] = {
    {0, 0, L::Digit, 0, 10, 10, 15},       {1, 0, L::Digit, 10, 10, 10, 15},
    {2, 0, L::Digit, 30, 10, 10, 15},      {3, 0, L::Digit, 40, 10, 10, 15},
    {4, 0, L::Digit, 60, 10, 10, 15},      {5, 0, L::Digit, 70, 10, 10, 15},
    {6, 0, L::Digit, 80, 10, 10, 15},      {7, 0, L::Digit, 90, 10, 10, 15},
    {8, 2, L::Falling, 21, 10.5, 3.4, 6},  {8, 1, L::Rising, 25.6, 10.5, 3.4, 6},
    {8, 1, L::Rising, 21, 18.5, 3.4, 6},   {8, 2, L::Falling, 25.6, 18.5, 3.4, 6},
    {8, 6, L::Box, 21, 17, 8, 1},          {8, 0, L::Disc, 24.1, 12.5, 1.8, 1.8},
    {8, 0, L::Disc, 24.1, 20.7, 1.8, 1.8}, {9, 0, L::Box, 51.5, 14.25, 7, 1},
    {9, 3, L::Box, 51.5, 19.75, 7, 1},     {10, 0, L::Disc, 1, 1, 4, 4},
    {10, 1, L::Disc, 26, 1, 4, 4},         {10, 3, L::Disc, 51, 1, 4, 4},
    {10, 6, L::Disc, 76, 1, 4, 4},
};
constexpr Scale kMathemagicianScale{4.4, 20, 26};

Game::Outputs wire_mathemagician(std::uint32_t r, std::uint32_t o) { return {r & 0x7FF, o & 0x7F, r & 0x6E8, 0}; }

TiGame make_mathemagician() {
  TiGame made;
  Game& game = made.game;
  game.id = "mathmagi";
  game.name = "Mathemagician";
  game.maker = "APF";
  game.clock_hz = 175'000;
  game.cycles = kPeriods;
  game.grids = 11;
  game.share = 10;
  game.width = 480;
  game.height = 680;
  game.behind = {58, 60, 64};
  game.draw = [](Drawing& surface) {
    draw_face(surface, {{178, 40, 42}, {"MATHEMAGICIAN", {240, 186}, 22}, kMathemagicianScale, kMathemagicianPrints});
  };
  add_lamps(game.lights, kMathemagicianLamps, kMathemagicianScale);
  game.buttons = {
      key("Select Sum", "S, Pad1 Back", 7, 1, 26, 236, 96, 72, "Sel", {226, 190, 52}),
      key("Next", "N, Pad1 LStick", 7, 2, 136, 236, 96, 72, "Nxt", {226, 190, 52}),
      key("Check", "C, Pad1 RStick", 7, 4, 246, 236, 96, 72, "?", {226, 190, 52}),
      key("Enter", "Return, E, Keypad Enter, Pad1 Start", 7, 8, 356, 236, 96, 72, "=", {198, 44, 38}, kWhite),
      key("Key 7", "7, Keypad 7, Pad1 LB", 9, 1, 26, 320, 96, 72, "7"),
      key("Key 8", "8, Keypad 8, Pad1 Up", 9, 2, 136, 320, 96, 72, "8"),
      key("Key 9", "9, Keypad 9, Pad1 RB", 9, 4, 246, 320, 96, 72, "9"),
      key("Divide", "Slash, Keypad Slash", 9, 8, 356, 320, 96, 72, "/", {224, 118, 40}),
      key("Key 4", "4, Keypad 4, Pad1 Left", 6, 1, 26, 404, 96, 72, "4"),
      key("Key 5", "5, Keypad 5, Pad1 A", 6, 2, 136, 404, 96, 72, "5"),
      key("Key 6", "6, Keypad 6, Pad1 Right", 6, 4, 246, 404, 96, 72, "6"),
      key("Times", "X, Keypad Asterisk", 6, 8, 356, 404, 96, 72, "X", {224, 118, 40}),
      key("Key 1", "1, Keypad 1, Pad1 LT", 3, 1, 26, 488, 96, 72, "1"),
      key("Key 2", "2, Keypad 2, Pad1 Down", 3, 2, 136, 488, 96, 72, "2"),
      key("Key 3", "3, Keypad 3, Pad1 RT", 3, 4, 246, 488, 96, 72, "3"),
      key("Minus", "Minus, Keypad Minus", 3, 8, 356, 488, 96, 72, "-", {224, 118, 40}),
      key("Key 0", "0, Keypad 0, Pad1 Y", 5, 1, 26, 572, 96, 72, "0"),
      key("Blank", "Space, Pad1 B", 5, 2, 136, 572, 96, 72, "_"),
      key("Remainder", "R, Pad1 X", 5, 4, 246, 572, 96, 72, "R"),
      key("Plus", "Equals, Keypad Plus", 5, 8, 356, 572, 96, 72, "+", {224, 118, 40}),
  };
  game.switches = {
      slide("Players", "P", "Players", {{"1", 10, 0}, {"2", 10, 1}}, 380, 206, 60, 16),
  };
  made.chip = Model::Tms1100;
  made.program = {"mp1030", 2048, "4756ce42f1ea28ce5fe6498312f8306f10370969"};
  made.known_outputs = kMathemagicianOutputs;
  made.wire = wire_mathemagician;
  return made;
}

} // namespace

std::vector<const TiGame*> learning_games() {
  static const TiGame kDitto = make_ditto();
  static const TiGame kWizatron = make_wizatron();
  static const TiGame kLittleProfessor = make_little_professor();
  static const TiGame kMathemagician = make_mathemagician();
  return {&kDitto, &kWizatron, &kLittleProfessor, &kMathemagician};
}

} // namespace vitrine::cores::tms1000
