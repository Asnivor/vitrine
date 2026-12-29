// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_tms1k.cpp (how the lights, buttons and loudspeakers are wired)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for Vitrine's own machine; the
// pictures of the cases are ours.

// Football, pool and the races with a square of Split Second.

#include "cores/handhelds/shapes.h"
#include "cores/tms1000/games/games.h"

#include <array>
#include <cstdint>
#include <string>

namespace vitrine::cores::tms1000 {
namespace {

using namespace handhelds;
using Model = devices::Tms1000Model;

// ---- Coleco's football games ----

constexpr int kYards = 9; // of the field that are seen
constexpr double kFieldScale = 1.9;
constexpr double kYardPitch = 44;
[[nodiscard]] constexpr double field_x(double x) { return 35 + x * kFieldScale; }
[[nodiscard]] constexpr double field_y(double y) { return 258 + y * kFieldScale; }

[[nodiscard]] Light field_bar(int grid, int segment, double x, double y, double width, double height) {
  return bar(grid, segment, field_x(x), field_y(y), width * kFieldScale, height * kFieldScale);
}

void draw_football(Drawing& surface, const Colour& body, const Colour& ink, const char* name) {
  surface.box(8, 10, 784, 762, 40, kBlack);
  surface.shaded_box(12, 10, 776, 754, 38, boards::mix(body, kWhite, 0.12), body);
  const auto title = [&](const char* text, double x, double y) { surface.text(text, {field_x(x), y}, 14, ink); };
  title("DOWN", 38, 44);
  title("YARDS TO GO", 192, 44);
  title("FIELD POSITION", 336, 44);
  title("HOME", 38, 84);
  title("TIME REMAINING", 192, 84);
  title("VISITOR", 346, 84);
  surface.box(field_x(-9), 62, 402 * kFieldScale, 5, 1, ink);
  surface.box(field_x(-9), 104, 402 * kFieldScale, 470 - 104, 6, kWhite);
  surface.box(field_x(-5), 118, 394 * kFieldScale, 338, 2, kBlack);
  const Colour line{196, 194, 188};
  for (int yard = 0; yard < kYards - 1; ++yard) {
    const double x = field_x(38 + yard * kYardPitch);
    surface.box(x - 2, 118, 4, 338, 0, line);
    for (int row = 0; row < 3; ++row) {
      surface.box(x - 8, field_y(2 + row * 27), 16, 3, 0, line);
    }
  }
  surface.text(name, {400, 500}, 24, ink, 0.17);
}
void draw_electronic_quarterback(Drawing& surface) {
  draw_football(surface, {222, 220, 210}, {30, 94, 52}, "ELECTRONIC QUARTERBACK");
}
void draw_head_to_head_football(Drawing& surface) {
  draw_football(surface, {40, 106, 62}, kWhite, "HEAD TO HEAD FOOTBALL");
}

constexpr const char* kRightKeys = "Right, Pad1 Right, Pad1 LStickRight";
constexpr const char* kUpKeys = "Up, Pad1 Up, Pad1 LStickUp";
constexpr const char* kDownKeys = "Down, Pad1 Down, Pad1 LStickDown";
constexpr Colour kButtonRed{198, 44, 38};

Game football(const char* id, const char* name, void (*draw)(Drawing&)) {
  Game game;
  game.id = id;
  game.name = name;
  game.clock_hz = 310'000;
  game.cycles = kPeriods;
  game.grids = kYards;
  game.share = kYards + 2;
  game.width = 800;
  game.height = 780;
  game.behind = {58, 60, 64};
  game.draw = draw;
  return game;
}

// R9 turns the segments b and c into two bars further down the field.
Game::Outputs wire_electronic_quarterback(std::uint32_t r, std::uint32_t o) {
  const bool lower = (r & 0x200) != 0;
  const std::uint32_t segments = lower ? ((o << 7) & 0x300) | (o & 0xF9) : o;
  return {r & 0x1FF, segments, r & 0x1F, binary_speaker(r & 0x400)};
}

TiGame make_electronic_quarterback() {
  TiGame made;
  made.game = football("cqback", "Electronic Quarterback", draw_electronic_quarterback);
  Game& game = made.game;
  for (int yard = 0; yard < kYards; ++yard) {
    const double left = yard * kYardPitch;
    add_digit(game.lights, {yard, 0, {field_x(left + 15), field_y(0.5)}, 28 * kFieldScale, kRedLight, false});
    game.lights.push_back(field_bar(yard, 8, left + 7, 42.5, 15, 3));
    game.lights.push_back(field_bar(yard, 9, left + 7, 71.5, 15, 3));
  }
  game.buttons = {key("P1 Display", "Return, Pad1 Start", 4, 1, 40, 640, 110, 70, "Display"),
                  key("P1 Kick/Pass", "Space, Pad1 A", 3, 1, 180, 640, 130, 70, "Kick Pass", kButtonRed, kWhite),
                  key("P1 Up", kUpKeys, 2, 1, 500, 570, 90, 76, "^"),
                  key("P1 Down", kDownKeys, 1, 1, 500, 664, 90, 76, "V"),
                  key("P1 Right", kRightKeys, 0, 1, 620, 612, 130, 84, "Forward")};
  const Colour ink{30, 94, 52};
  game.switches = {
      slide("Play Selector", "1, Pad1 X", "Play", {{"Run Kick", 1, 2}, {"Pass", 0, 2}}, 186, 590, 116, 16, ink),
      slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"1", 0, 4}, {"2", 1, 4}}, 64, 590, 60, 16, ink)};
  made.chip = Model::Tms1100;
  game.maker = "Coleco";
  made.program = {"mp3415.u4", 2048, "9b5cf5adaf9132ced87f611ae8c3148b9b62ba89"};
  made.output_array = {"tms1100_cqback_output.pla", 365, "593b6b7de981a28d1b4a33336b39df92d02ed4f4"};
  made.wire = wire_electronic_quarterback;
  return made;
}

Game::Outputs wire_head_to_head_football(std::uint32_t r, std::uint32_t o) {
  return {r & 0x1FF, (o & 0xFF) | ((r >> 1) & 0x100), r & 0x1FF, binary_speaker(r & 0x400)};
}

TiGame make_head_to_head_football() {
  TiGame made;
  made.game = football("h2hfootb", "Head to Head Football", draw_head_to_head_football);
  Game& game = made.game;
  struct Bar {
    double x;
    double y;
    double width;
    double height;
  };
  constexpr std::array<Bar, 9> kBars = {{{6, 0, 20, 5},
                                         {27, 0, 5, 20},
                                         {27, 21, 5, 20},
                                         {6, 36, 20, 5},
                                         {0, 21, 5, 20},
                                         {0, 0, 5, 20},
                                         {6, 18, 20, 5},
                                         {6, 54, 20, 5},
                                         {35.5, 18, 5, 5}}};
  for (int yard = 0; yard < kYards; ++yard) {
    int segment = 0;
    for (const Bar& place : kBars) {
      game.lights.push_back(field_bar(yard, segment, yard * kYardPitch + place.x, place.y, place.width, place.height));
      ++segment;
    }
  }
  game.buttons = {key("P1 Display", "Return, Pad1 Start", 4, 8, 350, 700, 100, 50, "Display"),
                  key("P1 Kick/Pass", "Space, Pad1 A", 3, 8, 430, 604, 100, 70, "Kick Pass", kButtonRed, kWhite),
                  key("P1 Up", kUpKeys, 2, 8, 556, 566, 90, 70, "^"),
                  key("P1 Down", kDownKeys, 1, 8, 556, 656, 90, 70, "V"),
                  key("P1 Right", kRightKeys, 0, 8, 666, 604, 100, 80, "Forward"),
                  key("P2 Left", "A, Pad2 Left, Pad2 LStickLeft", 8, 8, 34, 604, 90, 80, "<"),
                  key("P2 Up", "W, Pad2 Up, Pad2 LStickUp", 6, 8, 142, 566, 90, 70, "^"),
                  key("P2 Down", "S, Pad2 Down, Pad2 LStickDown", 5, 8, 142, 656, 90, 70, "V"),
                  key("P2 Right", "D, Pad2 Right, Pad2 LStickRight", 7, 8, 250, 604, 90, 80, ">")};
  game.switches = {slide("Play Selector", "1, Pad1 X", "Play", {{"Run Kick", 1, 2}, {"Pass", 0, 2}}, 426, 560, 108, 16),
                   slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"1", 0, 4}, {"2", 1, 4}}, 360, 640, 50, 14),
                   slide("Players Switch", "3, Pad1 Back", "Players", {{"1", 0, 1}, {"2", 1, 1}}, 360, 680, 50, 14)};
  made.chip = Model::Tms1100;
  game.maker = "Coleco";
  made.program = {"mp3460.u3", 2048, "5052e706f992c6c4bada1fa7769589eec3df6471"};
  made.output_array = {"tms1100_h2hfootb_output.pla", 365, "16bd6fc8e3cd16d5f8fd32d0c74e67de77f5487e"};
  made.wire = wire_head_to_head_football;
  return made;
}

// ---- Bank Shot ----

constexpr double kTableScale = 44;
[[nodiscard]] constexpr double table_x(double x) { return 26 + x * kTableScale; }
[[nodiscard]] constexpr double table_y(double y) { return 24 + y * kTableScale; }

void draw_bank_shot(Drawing& surface) {
  surface.box(8, 8, 784, 686, 34, kBlack);
  surface.shaded_box(10, 8, 780, 680, 32, {52, 50, 50}, {34, 33, 34});
  surface.box(table_x(0), table_y(0), 17 * kTableScale, 11 * kTableScale, 26, {216, 214, 206});
  surface.box(table_x(1), table_y(1), 15 * kTableScale, 9 * kTableScale, 4, {40, 12, 14});
  for (const double x : {1.0, 8.5, 16.0}) {
    for (const double y : {1.0, 10.0}) {
      surface.disc({table_x(x), table_y(y)}, 27, {30, 9, 11});
    }
  }
  for (const double x : {3.5, 5.5, 11.5, 13.5}) {
    surface.disc({table_x(x), table_y(0.5)}, 4, kBlack);
    surface.disc({table_x(x), table_y(10.5)}, 4, kBlack);
  }
  for (const double y : {3.5, 5.5, 7.5}) {
    surface.disc({table_x(0.5), table_y(y)}, 4, kBlack);
    surface.disc({table_x(16.5), table_y(y)}, 4, kBlack);
  }
  surface.text("BANK SHOT", {400, 534}, 22, kWhite, 0.17);
}

Game::Outputs wire_bank_shot(std::uint32_t r, std::uint32_t o) {
  return {(r >> 2) & 0x1FF, o, (r >> 2) & 3, binary_speaker(r & 1)};
}

TiGame make_bank_shot() {
  TiGame made;
  Game& game = made.game;
  game.id = "bankshot";
  game.name = "Bank Shot";
  game.clock_hz = 475'000;
  game.cycles = kPeriods;
  game.grids = 9;
  game.share = 11;
  game.width = 800;
  game.height = 700;
  game.behind = {58, 60, 64};
  game.draw = draw_bank_shot;
  const auto ball = [&](int line, int segment, int x, int y) {
    game.lights.push_back(disc(line - 2, segment, table_x(x + 0.5), table_y(y + 0.5), 28));
  };
  for (int row = 0; row < 5; ++row) { // the rows with a light at the cushion, and those between them
    for (int column = 0; column < 8; ++column) {
      ball(10 - row * 2, 7 - column, 1 + column * 2, 1 + row * 2);
    }
    for (int column = 0; row < 4 && column < 7; ++column) {
      ball(9 - row * 2, 6 - column, 2 + column * 2, 2 + row * 2);
    }
  }
  ball(9, 7, 8, 0); // the pockets in the middle
  ball(3, 7, 8, 10);
  game.buttons = {key("Select/Score", "Return, Pad1 Start", 1, 1, 36, 580, 110, 74, "Select Score"),
                  key("Ball Up", "Q, Pad1 LB", 1, 2, 160, 580, 110, 74, "Ball Up"),
                  key("Ball Over", "W, Pad1 RB", 1, 4, 284, 580, 110, 74, "Ball Over"),
                  key("Angle", "Left, Pad1 Left, Pad1 LStickLeft", 0, 1, 408, 580, 110, 74, "Angle"),
                  key("Aim", "Right, Pad1 Right, Pad1 LStickRight", 0, 2, 532, 580, 110, 74, "Aim"),
                  key("Cue Up/Shoot", "Space, Pad1 A", 0, 4, 656, 580, 110, 74, "Cue Up Shoot", kButtonRed, kWhite)};
  made.chip = Model::Tms1400;
  game.maker = "Parker Brothers";
  made.program = {"mp7313", 4096, "a8730dc8a282ffaa3d89e675f371d43eb39f39b4"};
  made.output_array = {"tms1400_bankshot_output.pla", 557, "f791fa98259fc10c393ff1961d4c93040f1a2932"};
  made.wire = wire_bank_shot;
  return made;
}

// ---- Split Second ----

constexpr double kMazeScale = 24;
[[nodiscard]] constexpr double maze_x(double x) { return 24 + x * kMazeScale; }
[[nodiscard]] constexpr double maze_y(double y) { return 18 + y * kMazeScale; }

void draw_split_second(Drawing& surface) {
  surface.box(6, 4, 468, 950, 40, kBlack);
  surface.shaded_box(10, 4, 460, 942, 38, {70, 74, 84}, {44, 47, 55});
  surface.box(maze_x(0.4), maze_y(0.4), 17.2 * kMazeScale, 27.2 * kMazeScale, 10, {20, 8, 9});
  surface.text("SPLIT SECOND", {240, 712}, 24, kWhite, 0.17);
}

Game::Outputs wire_split_second(std::uint32_t r, std::uint32_t o) {
  return {r & 0xFF, o & 0x7F, (r >> 9) & 3, binary_speaker(r & 0x100)};
}

TiGame make_split_second() {
  TiGame made;
  Game& game = made.game;
  game.id = "splitsec";
  game.name = "Split Second";
  game.clock_hz = 475'000;
  game.cycles = kPeriods;
  game.grids = 8;
  game.share = 10;
  game.width = 480;
  game.height = 960;
  game.behind = {58, 60, 64};
  game.draw = draw_split_second;
  // The lights of a tile, by its row: the output R of each kind, and O for its first column.
  struct Row {
    int top_line;
    int top_first;
    int side_line;
    int ball_line;
    int ball_first;
  };
  constexpr std::array<Row, 5> kRows = {
      {{0, 0, 1, 0, 1}, {1, 1, 2, 2, 1}, {3, 1, 3, 4, 1}, {5, 1, 4, 6, 1}, {7, 1, 5, 6, 0}}};
  const auto across = [&](int line, int segment, int column, int y) {
    game.lights.push_back(bar(line, segment, maze_x(2 + column * 5), maze_y(y), 4 * kMazeScale, kMazeScale));
  };
  int y = 1;
  for (const Row& row : kRows) {
    for (int column = 0; column < 3; ++column) {
      across(row.top_line, row.top_first + column * 2, column, y);
      game.lights.push_back(
          disc(row.ball_line, row.ball_first + column * 2, maze_x(4 + column * 5), maze_y(y + 3), 2 * kMazeScale));
    }
    for (int side = 0; side < 4; ++side) {
      game.lights.push_back(
          bar(row.side_line, side * 2, maze_x(1 + side * 5), maze_y(y + 1), kMazeScale, 4 * kMazeScale));
    }
    y += 5;
  }
  for (int column = 0; column < 3; ++column) {
    across(7, column * 2, column, y);
  }
  game.buttons = {key("P1 Up", kUpKeys, 0, 2, 300, 738, 72, 58, "^"),
                  key("P1 Left", "Left, Pad1 Left, Pad1 LStickLeft", 0, 4, 222, 804, 72, 58, "<"),
                  key("P1 Right", kRightKeys, 0, 1, 378, 804, 72, 58, ">"),
                  key("P1 Down", kDownKeys, 1, 1, 300, 870, 72, 58, "V"),
                  key("Select", "1, Pad1 Back", 1, 2, 40, 760, 120, 66, "Select"),
                  key("Start", "Return, Pad1 Start, Pad1 A", 1, 4, 40, 846, 120, 66, "Start", kButtonRed, kWhite)};
  made.chip = Model::Tms1400;
  game.maker = "Parker Brothers";
  made.program = {"mp7314", 4096, "f0fc1f56a829252185592a2508740354c50bedf8"};
  made.output_array = {"tms1400_splitsec_output.pla", 557, "f791fa98259fc10c393ff1961d4c93040f1a2932"};
  made.wire = wire_split_second;
  return made;
}

} // namespace

const TiGame& electronic_quarterback() {
  static const TiGame kGame = make_electronic_quarterback();
  return kGame;
}
const TiGame& head_to_head_football() {
  static const TiGame kGame = make_head_to_head_football();
  return kGame;
}
const TiGame& bank_shot() {
  static const TiGame kGame = make_bank_shot();
  return kGame;
}
const TiGame& split_second() {
  static const TiGame kGame = make_split_second();
  return kGame;
}

} // namespace vitrine::cores::tms1000
