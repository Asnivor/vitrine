// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_rw5000.cpp (how the lights and buttons are wired)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for Vitrine's own machine; the
// pictures of the cases are ours.

#include "cores/b6000/games.h"

#include "cores/handhelds/shapes.h"

#include <array>
#include <cmath>
#include <cstddef>

namespace vitrine::cores::b6000 {
namespace {

using namespace handhelds;
using Model = devices::B6000Model;

constexpr const char* kLeftKeys = "Left, Pad1 Left, Pad1 LStickLeft";
constexpr const char* kRightKeys = "Right, Pad1 Right, Pad1 LStickRight";
constexpr const char* kUpKeys = "Up, Pad1 Up, Pad1 LStickUp";
constexpr const char* kDownKeys = "Down, Pad1 Down, Pad1 LStickDown";
constexpr Colour kButtonRed{198, 44, 38};
constexpr Colour kMattelBlue{34, 92, 172};
constexpr double kDigitHeight = 58;

// Nine strobes light the display in turn.
Game mattel(const char* id, const char* name, int clock_hz, int width, int height, void (*draw)(Drawing&)) {
  Game game;
  game.id = id;
  game.name = name;
  game.maker = "Mattel";
  game.clock_hz = clock_hz;
  game.cycles = kPeriods;
  game.grids = 9;
  game.share = 11;
  game.width = width;
  game.height = height;
  game.behind = {58, 60, 64};
  game.draw = draw;
  return game;
}

void draw_case(Drawing& surface, const Colour& body) {
  const double width = surface.width();
  const double height = surface.height();
  surface.box(6, 4, width - 12, height - 8, 40, kBlack);
  surface.shaded_box(10, 4, width - 20, height - 14, 38, boards::mix(body, kWhite, 0.12), body);
}

Game::Outputs wire_plainly(std::uint32_t strobes, std::uint32_t segments, std::uint32_t /*direct*/) {
  return {strobes, segments, 0, 0};
}

// ---- Auto Race and Missile Attack: three lanes of seven lights ----

constexpr std::array<int, 3> kLaneSegments = {2, 5, 6};
[[nodiscard]] constexpr double lane_x(int lane) { return 130 + lane * 90; }
[[nodiscard]] constexpr double lane_y(int row) { return 190 + row * 66; }

void add_lanes(Game& game) {
  constexpr int kRows = 7;
  for (int row = 0; row < kRows; ++row) {
    for (int lane = 0; lane < 3; ++lane) {
      game.lights.push_back(bar(kRows - 1 - row, kLaneSegments[static_cast<std::size_t>(lane)], lane_x(lane) - 16,
                                lane_y(row) - 9, 32, 18));
    }
  }
  add_digit(game.lights, {7, 0, {195, 96}, kDigitHeight, kRedLight, false});
  add_digit(game.lights, {8, 0, {245, 96}, kDigitHeight, kRedLight, false});
}

void draw_lanes(Drawing& surface, const Colour& body, const char* name, const Colour& ink) {
  draw_case(surface, body);
  surface.box(64, 40, 312, 612, 18, kBlack);
  surface.text(name, {220, 682}, 24, ink, 0.17);
}
void draw_auto_race(Drawing& surface) {
  draw_lanes(surface, {196, 190, 176}, "AUTO RACE", kButtonRed);
  for (const double x : {175.0, 265.0}) {
    for (int dash = 0; dash < 12; ++dash) {
      surface.box(x - 2, 162 + dash * 39, 4, 24, 1, {196, 194, 188});
    }
  }
}
void draw_missile_attack(Drawing& surface) {
  draw_lanes(surface, {42, 46, 58}, "MISSILE ATTACK", kWhite);
  const Colour line{150, 138, 52};
  for (int row = 0; row < 7; ++row) {
    surface.box(80, lane_y(row) + 32, 280, 2, 0, line);
  }
  surface.box(80, 146, 280, 2, 0, line);
}

MattelGame make_auto_race() {
  MattelGame made;
  made.game = mattel("autorace", "Auto Race", 160'000, 440, 880, draw_auto_race);
  Game& game = made.game;
  add_lanes(game);
  game.buttons = {key("P1 Left", kLeftKeys, kKeys, 2, 50, 730, 100, 84, "<"),
                  key("P1 Right", kRightKeys, kKeys, 1, 160, 730, 100, 84, ">")};
  game.switches = {slide("Gear Switch", "Up, 1, Pad1 A, Pad1 Up", "Gear",
                         {{"1", kKeys, 0x0C}, {"2", kKeys, 4}, {"3", kKeys, 0}, {"4", kKeys, 8}}, 286, 762, 108, 20,
                         kBlack)};
  made.chip = Model::B6000;
  made.label = "b6000ca";
  made.sha1 = "aa5d0b46a08e2460081d4148cf254dc5ec53817e";
  made.wire = wire_plainly;
  return made;
}

MattelGame make_missile_attack() {
  MattelGame made;
  made.game = mattel("misatk", "Missile Attack", 250'000, 440, 880, draw_missile_attack);
  Game& game = made.game;
  add_lanes(game);
  game.buttons = {key("P1 Left", kLeftKeys, kKeys, 2, 50, 730, 100, 84, "<"),
                  key("P1 Right", kRightKeys, kKeys, 1, 160, 730, 100, 84, ">"),
                  key("P1 Fire", "Space, Pad1 A", kKeys, 8, 286, 730, 108, 84, "Fire", kButtonRed, kWhite)};
  made.chip = Model::B6000;
  made.label = "b6001ea";
  made.sha1 = "6f33f57ea312cb2018fb59f72eaff3a9642e74a2";
  made.wire = wire_plainly;
  return made;
}

// ---- Football ----

constexpr int kYards = 9;
constexpr double kYardPitch = 80;

void draw_football(Drawing& surface) {
  draw_case(surface, {30, 110, 62});
  surface.box(34, 28, 732, 148, 8, kWhite);
  surface.box(42, 56, 716, 92, 3, kBlack);
  surface.box(238, 32, 6, 140, 0, kWhite);
  surface.box(556, 32, 6, 140, 0, kWhite);
  const auto title = [&](const char* text, double x, double y) { surface.text(text, {x, y}, 13, kMattelBlue); };
  title("DOWN", 140, 43);
  title("FIELD POSITION", 400, 43);
  title("YARDS TO GO", 660, 43);
  title("HOME", 140, 162);
  title("TIME REMAINING", 400, 162);
  title("VISITOR", 660, 162);
  surface.box(34, 208, 732, 248, 6, kWhite);
  for (int yard = 0; yard < kYards; ++yard) {
    surface.box(42 + yard * kYardPitch, 216, kYardPitch - 4, 232, 0, kBlack);
  }
  surface.box(36, 294, 728, 3, 0, kWhite);
  surface.box(36, 372, 728, 3, 0, kWhite);
  surface.text("FOOTBALL", {400, 490}, 26, kWhite, 0.17);
}

// The fourth digit's point is wired to the button Score.
Game::Outputs wire_football(std::uint32_t strobes, std::uint32_t segments, std::uint32_t direct) {
  constexpr std::uint32_t kScore = 2;
  const std::uint32_t point = (direct & kScore) != 0 ? 0x80 : 0;
  return {strobes, ((segments << 1) & 0x700) | point | (segments & 0x7F), 0, 0};
}

MattelGame make_football() {
  MattelGame made;
  made.game = mattel("mfootb", "Football", 280'000, 800, 700, draw_football);
  Game& game = made.game;
  constexpr std::array<double, 7> kDigits = {110, 170, 326, 400, 474, 630, 690};
  for (std::size_t digit = 0; digit < kDigits.size(); ++digit) {
    add_digit(game.lights, {static_cast<int>(digit), 0, {kDigits[digit], 102}, kDigitHeight, kRedLight, digit == 3});
  }
  for (int yard = 0; yard < kYards; ++yard) {
    for (int row = 0; row < 3; ++row) {
      game.lights.push_back(bar(yard, 10 - row, 60 + yard * kYardPitch, 250 + row * 78, 40, 9));
    }
  }
  game.buttons = {key("P1 Status", "Return, Pad1 Start", kDirect, 4, 40, 576, 90, 70, "ST"),
                  key("P1 Score", "Tab, Pad1 Back", kDirect, 2, 144, 576, 90, 70, "SC"),
                  key("P1 Kick", "Space, Pad1 A", kKeys, 8, 272, 576, 120, 70, "Kick", kButtonRed, kWhite),
                  key("P1 Up", kUpKeys, kKeys, 4, 520, 526, 90, 70, "^"),
                  key("P1 Down", kDownKeys, kKeys, 1, 520, 612, 90, 64, "V"),
                  key("P1 Right", kRightKeys, kKeys, 2, 636, 560, 120, 84, ">")};
  game.switches = {slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"Pro 1", kDirect, 1}, {"Pro 2", kDirect, 0}},
                         70, 538, 130, 16)};
  made.label = "b6100eb";
  made.sha1 = "667ff6cabced89ef4ad848b73d66a06526edc5e6";
  made.wire = wire_football;
  return made;
}

// ---- Baseball ----

constexpr double kDiamondScale = 22;
[[nodiscard]] constexpr double diamond_x(double x) { return 25 + (x - 5) * kDiamondScale; }
[[nodiscard]] constexpr double diamond_y(double y) { return 110 + (y - 2.4) * kDiamondScale; }

void draw_diamond(Drawing& surface, Point centre, double reach, const Colour& colour) {
  constexpr double kHalfRoot = 0.70710678118654752; // of two
  surface.fill(
      {centre.x - reach, centre.y - reach}, {centre.x + reach, centre.y + reach},
      [&](Point point) { return (std::abs(point.x - centre.x) + std::abs(point.y - centre.y) - reach) * kHalfRoot; },
      [&](Point /*point*/) { return colour; });
}

void draw_baseball(Drawing& surface) {
  draw_case(surface, {218, 214, 202});
  surface.box(20, 20, 560, 92, 6, kWhite);
  const Colour green{74, 160, 54};
  constexpr std::array<const char*, 4> kUpper = {"VISITORS", "", "HOME", ""};
  constexpr std::array<const char*, 4> kLower = {"INNINGS", "OUTS", "BALLS", "STRIKES"};
  for (std::size_t index = 0; index < kLower.size(); ++index) {
    const double x = 24 + static_cast<double>(index) * 139;
    surface.box(x, 38, 135, 56, 3, kBlack);
    surface.text(kUpper[index], {x + 137, 29}, 11, kMattelBlue);
    surface.text(kLower[index], {x + 67, 103}, 11, kMattelBlue);
  }
  surface.box(20, 118, 560, 618, 14, green);
  const Point middle{diamond_x(17.5), diamond_y(17.5)};
  draw_diamond(surface, middle, 10.4 * kDiamondScale, kBlack);
  draw_diamond(surface, middle, 7.4 * kDiamondScale, green);
  surface.box(diamond_x(15.9), diamond_y(14.4), 3.7 * kDiamondScale, 15.0 * kDiamondScale, 20, kBlack);
  for (const Point base : {Point{26.1, 17.5}, Point{17.5, 8.9}, Point{8.9, 17.5}}) {
    draw_diamond(surface, {diamond_x(base.x), diamond_y(base.y)}, 1.2 * kDiamondScale, kWhite);
    draw_diamond(surface, {diamond_x(base.x), diamond_y(base.y)}, 0.95 * kDiamondScale, kBlack);
  }
  surface.text("BASEBALL", {300, 760}, 22, kMattelBlue, 0.17);
}

Game::Outputs wire_baseball(std::uint32_t strobes, std::uint32_t segments, std::uint32_t /*direct*/) {
  const std::uint32_t turned = ((segments >> 2) & 0x80) | (segments & 0x100) | ((segments << 2) & 0x200);
  return {strobes, turned | (segments & 0x7F), 0, 0};
}

MattelGame make_baseball() {
  MattelGame made;
  made.game = mattel("mbaseb", "Baseball", 280'000, 600, 900, draw_baseball);
  Game& game = made.game;
  constexpr std::array<int, 4> kDigits = {5, 4, 6, 8};
  double x = 91;
  for (const int digit : kDigits) {
    add_digit(game.lights, {digit, 0, {x, 66}, 40, kRedLight, false});
    x += 139;
  }
  struct Lamp {
    int strobe;
    int segment;
    double x;
    double y;
  };
  constexpr std::array<Lamp, 28> kLamps = {{// the bases and the runs between them
                                            {5, 7, 17.0, 25.6},
                                            {0, 8, 19.866, 22.733},
                                            {0, 7, 22.733, 19.866},
                                            {0, 0, 25.6, 17.0},
                                            {1, 8, 22.733, 14.133},
                                            {1, 7, 19.866, 11.266},
                                            {1, 0, 17.0, 8.4},
                                            {2, 8, 14.133, 11.266},
                                            {2, 7, 11.266, 14.133},
                                            {2, 0, 8.4, 17.0},
                                            {3, 8, 11.266, 19.866},
                                            {3, 7, 14.133, 22.733},
                                            // the ball's way from the pitcher, straight and curved
                                            {7, 0, 17.0, 14.85},
                                            {7, 9, 17.0, 16.72},
                                            {7, 8, 17.0, 18.59},
                                            {7, 7, 17.0, 20.46},
                                            {5, 9, 17.0, 22.33},
                                            {5, 8, 17.0, 24.2},
                                            {6, 9, 18.05, 16.72},
                                            {6, 8, 18.35, 18.59},
                                            {6, 7, 18.05, 20.46},
                                            {4, 9, 17.0, 27.0},
                                            {4, 8, 17.0, 28.1},
                                            // the field
                                            {1, 9, 7.8, 13.26},
                                            {0, 9, 26.2, 13.26},
                                            {2, 9, 8.2, 6.33},
                                            {3, 9, 17.0, 3.4},
                                            {8, 9, 25.8, 6.33}}};
  for (const Lamp& lamp : kLamps) {
    game.lights.push_back(
        disc(lamp.strobe, lamp.segment, diamond_x(lamp.x + 0.5), diamond_y(lamp.y + 0.5), 0.85 * kDiamondScale));
  }
  game.buttons = {key("P1 Score", "Tab, Pad1 Back", kDirect, 2, 36, 806, 80, 62, "SC", kMattelBlue, kWhite),
                  key("P2 Pitch", "P, Pad1 X, Pad2 A", kKeys, 1, 132, 796, 120, 76, "Pitch", kMattelBlue, kWhite),
                  key("P1 Run", "R, Right, Pad1 B", kDirect, 4, 310, 796, 110, 76, "Run", kMattelBlue, kWhite),
                  key("P1 Hit", "Space, Pad1 A", kKeys, 8, 440, 796, 120, 76, "Hit", kButtonRed, kWhite)};
  game.switches = {slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"Pro 1", kDirect, 1}, {"Pro 2", kDirect, 0}},
                         40, 768, 110, 13, kMattelBlue)};
  made.label = "b6101-12";
  made.sha1 = "cd43126db7c6262f659f325aa58420e1a8a1a659";
  made.wire = wire_baseball;
  return made;
}

// ---- Gravity ----

[[nodiscard]] constexpr double gravity_x(int column) { return 135 + column * 85; }
[[nodiscard]] constexpr double gravity_y(int row) { return 166 + row * 60; }

void draw_gravity(Drawing& surface) {
  draw_case(surface, {60, 62, 72});
  surface.box(52, 30, 336, 650, 16, kBlack);
  surface.box(120, 40, 200, 84, 6, kWhite);
  surface.box(125, 45, 190, 74, 4, kBlack);
  const Colour red{112, 30, 18};
  surface.box(62, 670, 316, 4, 0, red);
  surface.box(66, 496, 308, 4, 0, red);
  for (int mark = 0; mark < 5; ++mark) {
    const double y = gravity_y(8) - mark * 120;
    surface.box(66 + mark * 4, y - 3, 18, 6, 0, kWhite);
    surface.box(356 - mark * 4, y - 3, 18, 6, 0, kWhite);
  }
  surface.text("GRAVITY", {220, 708}, 24, kWhite, 0.17);
}

MattelGame make_gravity() {
  MattelGame made;
  made.game = mattel("gravity", "Gravity", 250'000, 440, 880, draw_gravity);
  Game& game = made.game;
  constexpr int kRows = 9;
  for (int row = 0; row < kRows; ++row) {
    for (int column = 0; column < 3; ++column) {
      game.lights.push_back(disc(kRows - 1 - row, 9 - column, gravity_x(column), gravity_y(row), 28));
    }
  }
  for (int digit = 0; digit < 3; ++digit) {
    add_digit(game.lights, {6 + digit, 0, {170.0 + digit * 50, 82}, 46, kRedLight, false});
  }
  game.buttons = {key("P1 Left", kLeftKeys, kKeys, 4, 50, 750, 100, 84, "1"),
                  key("P1 Middle", "Down, Space, Pad1 A, Pad1 Down", kKeys, 2, 170, 750, 100, 84, "2"),
                  key("P1 Right", kRightKeys, kKeys, 1, 290, 750, 100, 84, "3")};
  made.label = "b6102-11";
  made.sha1 = "593224d3a2a5b6022f0d73b6e6fb9093d2d54f68";
  made.wire = wire_plainly;
  return made;
}

} // namespace

std::span<const MattelGame* const> games() {
  static const MattelGame kFootball = make_football();
  static const MattelGame kAutoRace = make_auto_race();
  static const MattelGame kMissileAttack = make_missile_attack();
  static const MattelGame kBaseball = make_baseball();
  static const MattelGame kGravity = make_gravity();
  static const std::array kGames = {&kFootball, &kAutoRace, &kMissileAttack, &kBaseball, &kGravity};
  return kGames;
}

} // namespace vitrine::cores::b6000
