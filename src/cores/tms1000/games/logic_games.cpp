// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_tms1k.cpp (how the lights, buttons and loudspeakers are wired)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for Vitrine's own machine; the
// pictures of the cases are ours.

// The games of thinking: Comp IV and Amaze-A-Tron.

#include "cores/handhelds/shapes.h"
#include "cores/tms1000/games/games.h"

#include <array>
#include <cstdint>
#include <string>

namespace vitrine::cores::tms1000 {
namespace {

using namespace handhelds;
using Model = devices::Tms1000Model;

// ---- Comp IV ----

constexpr double kCompRow = 56;

void draw_comp_iv(Drawing& surface) {
  const Colour red{92, 20, 24};
  surface.box(6, 4, 468, 772, 30, kBlack);
  surface.box(10, 4, 460, 340, 28, red);
  surface.shaded_box(10, 336, 460, 432, 28, {58, 86, 160}, {40, 62, 124});
  surface.box(10, 334, 460, 8, 0, kWhite);
  constexpr std::array<const char*, 5> kRows = {"R 5", "4", "3", "2", "1"};
  double y = 40;
  for (const char* row : kRows) {
    surface.text(row, {240, y}, 26, kWhite, 0.15);
    y += kCompRow;
  }
  surface.text("NUMBER", {96, 314}, 14, kWhite);
  surface.text("SEQUENCE", {384, 314}, 14, kWhite);
  surface.text("COMP IV", {240, 314}, 20, kWhite, 0.17);
}

Game::Outputs wire_comp_iv(std::uint32_t r, std::uint32_t o) { return {o & 1, r & 0x7FF, (o >> 1) & 7, 0}; }

TiGame make_comp_iv() {
  TiGame made;
  Game& game = made.game;
  game.id = "comp4";
  game.name = "Comp IV";
  game.clock_hz = 250'000;
  game.cycles = kPeriods;
  game.share = 12;
  game.width = 480;
  game.height = 784;
  game.behind = {58, 60, 64};
  game.draw = draw_comp_iv;
  constexpr std::array<int, 5> kNumber = {4, 10, 2, 1, 0};
  constexpr std::array<int, 5> kSequence = {9, 8, 7, 6, 5};
  for (std::size_t row = 0; row < kNumber.size(); ++row) {
    const double y = 40 + static_cast<double>(row) * kCompRow;
    game.lights.push_back(disc(0, kNumber[row], 96, y, 34));
    game.lights.push_back(disc(0, kSequence[row], 384, y, 34));
  }
  struct Pad {
    const char* control;
    const char* host;
    const char* label;
  };
  // the gamepad's cross and its buttons stand for the digits as on Merlin
  constexpr std::array<std::array<Pad, 3>, 4> kPads = {{{{{"Key 7", "7, Keypad 7, Pad1 LB", "7"},
                                                          {"Key 8", "8, Keypad 8, Pad1 Up", "8"},
                                                          {"Key 9", "9, Keypad 9, Pad1 RB", "9"}}},
                                                        {{{"Key 4", "4, Keypad 4, Pad1 Left", "4"},
                                                          {"Key 5", "5, Keypad 5, Pad1 A", "5"},
                                                          {"Key 6", "6, Keypad 6, Pad1 Right", "6"}}},
                                                        {{{"Key 1", "1, Keypad 1, Pad1 LT", "1"},
                                                          {"Key 2", "2, Keypad 2, Pad1 Down", "2"},
                                                          {"Key 3", "3, Keypad 3, Pad1 RT", "3"}}},
                                                        {{{"Repeat", "R, Delete, Pad1 Back", "R"},
                                                          {"Key 0", "0, Keypad 0, Pad1 Y", "0"},
                                                          {"Enter", "Return, E, Keypad Enter, Pad1 Start", "E"}}}}};
  int bits = 8;
  double y = 362;
  for (const auto& row : kPads) {
    int line = 0;
    for (const Pad& pad : row) {
      game.buttons.push_back(
          key(pad.control, pad.host, line, bits, 56 + line * 132, y, 104, 78, pad.label, kWhite, {40, 62, 124}));
      ++line;
    }
    bits >>= 1;
    y += 98;
  }
  made.chip = Model::Tms0970;
  game.maker = "Milton Bradley";
  made.program = {"tmc0904nl_cp0904a", 1024, "738e109b38c97804b4ec52bed80b00a8634ad453"};
  made.output_array = {"tms0980_comp4_output.pla", 352, "459b92ad62421932df61b7e3965f1821f9636a2c"};
  made.instruction_array = {"tms0970_common2_instr.pla", 782, "dfc280f6d0a5828d1bb14fcd59ac29caf2c2d981"};
  made.micro_array = {"tms0970_comp4_micro.pla", 860, "25484e18f6a07f7cdb21a07220e2f2a82fadfe7b"};
  made.segment_array = {"tms0980_comp4_segment.pla", 157, "311be3f95a97936b6d1a4dcfa7746da26318ce54"};
  made.wire = wire_comp_iv;
  return made;
}

// ---- Amaze-A-Tron ----

constexpr int kSide = 5; // squares
constexpr double kSquarePitch = 90;
[[nodiscard]] constexpr double square_at(int index) { return 40 + index * kSquarePitch; }

void draw_amaze_a_tron(Drawing& surface) {
  surface.box(6, 4, 508, 852, 30, kBlack);
  surface.shaded_box(10, 4, 500, 844, 28, {236, 234, 226}, {212, 210, 202});
  surface.box(18, 14, 484, 496, 18, {46, 92, 164});
  for (int row = 0; row < kSide; ++row) {
    for (int column = 0; column < kSide; ++column) {
      const double x = square_at(column);
      const double y = square_at(row) - 6;
      surface.box(x, y, 80, 80, 6, {244, 242, 236});
      surface.text(std::to_string(row * kSide + column + 1), {x + 40, y + 40}, 26, {46, 92, 164}, 0.15);
    }
  }
  surface.text("AMAZE-A-TRON", {260, 540}, 24, {46, 92, 164}, 0.17);
  surface.box(40, 566, 440, 130, 10, kBlack);
}

Game::Outputs wire_amaze_a_tron(std::uint32_t r, std::uint32_t o) {
  return {(r >> 6) & 0x0F, o & 0x7F, r & 0x3F, binary_speaker(r & 0x400)};
}

TiGame make_amaze_a_tron() {
  TiGame made;
  Game& game = made.game;
  game.id = "amaztron";
  game.name = "Amaze-A-Tron";
  game.clock_hz = 300'000;
  game.cycles = kPeriods;
  game.grids = 4;
  game.share = 5;
  game.width = 520;
  game.height = 860;
  game.behind = {58, 60, 64};
  game.draw = draw_amaze_a_tron;
  // Each of the two pieces has one light, on every segment's output at once.
  for (int segment = 0; segment < 7; ++segment) {
    game.lights.push_back(disc(0, segment, 110, 631, 26, {255, 60, 48}));
    game.lights.push_back(disc(1, segment, 190, 631, 26, {70, 235, 90}));
  }
  add_digit(game.lights, {3, 0, {350, 631}, 68, kRedLight, false});
  add_digit(game.lights, {2, 0, {420, 631}, 68, kRedLight, false});
  constexpr std::array<const char*, 25> kKeys = {"1", "2", "3", "4", "5", "Q", "W", "E", "R", "T", "A", "S", "D",
                                                 "F", "G", "Z", "X", "C", "V", "B", "Y", "U", "I", "O", "P"};
  for (int row = 0; row < kSide; ++row) {
    for (int column = 0; column < kSide; ++column) {
      const int number = row * kSide + column;
      const int bits = row == kSide - 1 ? 0x0C : 1 << row; // the last row closes two contacts
      game.buttons.push_back(bare("Square " + std::to_string(number + 1), kKeys[static_cast<std::size_t>(number)],
                                  column, bits, square_at(column), square_at(row) - 6, 80, 80));
    }
  }
  game.buttons.push_back(
      key("Game Select", "\\, Pad1 Back", 5, 1, 270, 730, 130, 80, "Game Select", {70, 170, 90}, kWhite));
  game.buttons.push_back(
      key("Game Start", "Return, Pad1 Start", 5, 2, 110, 730, 130, 80, "Game Start", {46, 92, 164}, kWhite));
  made.chip = Model::Tms1100;
  game.maker = "Coleco";
  made.program = {"mp3405", 2048, "17772681271b59280687492f37fa0859998f041d"};
  made.output_array = {"tms1100_amaztron_output.pla", 365, "3c256a3db4f0aa9d93cf78124db39f4cbdc57e4a"};
  made.wire = wire_amaze_a_tron;
  return made;
}

} // namespace

const TiGame& comp_iv() {
  static const TiGame kGame = make_comp_iv();
  return kGame;
}
const TiGame& amaze_a_tron() {
  static const TiGame kGame = make_amaze_a_tron();
  return kGame;
}

} // namespace vitrine::cores::tms1000
