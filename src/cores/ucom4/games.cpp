// SPDX-License-Identifier: BSD-3-Clause AND CC0-1.0 AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_ucom4.cpp (how the lights, buttons and loudspeakers are wired;
// BSD-3-Clause) and MAME @ db241df3f0 src/mame/layout/*.lay (where the lights and the print lie; CC0-1.0), of tactix,
// ctntune, grobot9, mvbfree and efball.
//
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for Vitrine's own machine; the
// pictures of the cases are ours.

#include "cores/ucom4/games.h"

#include "cores/handhelds/shapes.h"

#include <array>
#include <cstddef>
#include <string>

namespace vitrine::cores::ucom4 {
namespace {

using namespace handhelds;
using Model = devices::Ucom4Model;
using Power = Button::Power;

enum Port : std::size_t { kC = 2, kD, kE, kF, kG, kH, kI };

constexpr const char* kUpKeys = "Up, Pad1 Up, Pad1 LStickUp";
constexpr const char* kDownKeys = "Down, Pad1 Down, Pad1 LStickDown";
constexpr const char* kSecondUpKeys = "W, Pad2 Up, Pad2 LStickUp";
constexpr const char* kSecondDownKeys = "S, Pad2 Down, Pad2 LStickDown";
constexpr Colour kFluorescent{70, 245, 225};
constexpr Colour kRed{198, 44, 38};
constexpr Colour kYellow{226, 190, 52};
constexpr Colour kGreen{60, 150, 70};
constexpr Colour kBlue{34, 92, 172};

[[nodiscard]] int speaker(std::uint32_t line) { return line != 0 ? Game::kSpeakerFull : 0; }

Game game_of(const char* id, const char* name, const char* maker, int clock_hz, int width, int height) {
  Game game;
  game.id = id;
  game.name = name;
  game.maker = maker;
  game.clock_hz = clock_hz;
  game.cycles = devices::Ucom4<int>::kPeriods;
  game.width = width;
  game.height = height;
  game.behind = {58, 60, 64};
  return game;
}

void draw_case(Drawing& surface, const Colour& body) {
  const double width = surface.width();
  const double height = surface.height();
  surface.box(6, 4, width - 12, height - 8, 34, kBlack);
  surface.shaded_box(10, 4, width - 20, height - 14, 32, boards::mix(body, kWhite, 0.12), body);
}

[[nodiscard]] std::string numbered(const char* name, int number) { return name + (" " + std::to_string(number)); }

// ---- Game Robot 9 ----

constexpr std::array<int, 9> kRobotKeys = {1, 2, 3, 8, 9, 4, 7, 6, 5}; // as they lie on the case
[[nodiscard]] constexpr double robot_x(std::size_t place) { return 40 + static_cast<double>(place % 3) * 146; }
[[nodiscard]] constexpr double robot_y(std::size_t place) { return 116 + static_cast<double>(place / 3) * 158; }

void draw_game_robot(Drawing& surface) {
  draw_case(surface, {34, 36, 42});
  surface.text("GAME ROBOT 9", {300, 50}, 26, kWhite, 0.17);
  surface.text("1 ORGAN  2 MUSIC  3 MEMORY  4 MINDBENDER  5 SPACE", {300, 80}, 11, {214, 212, 170});
  surface.text("6 SUBMARINE  7 COMET  8 BASEBALL  9 ROULETTE", {300, 99}, 11, {214, 212, 170});
  for (std::size_t place = 0; place < kRobotKeys.size(); ++place) {
    surface.box(robot_x(place) - 4, robot_y(place) - 4, 134, 134, 12, kBlack);
    surface.text(std::to_string(kRobotKeys[place]), {robot_x(place) + 63, robot_y(place) + 142}, 15, kWhite, 0.16);
  }
}

Game::Outputs wire_game_robot(const Ports& ports) {
  const std::uint32_t lamps = ports[kD] | (ports[kF] << 4) | ((ports[kE] & 1) << 8);
  return {1, lamps, (ports[kC] & 7) | (ports[kE] & 8), speaker(ports[kE] & 2)};
}

NecGame make_game_robot() {
  NecGame made;
  Game& game = made.game;
  game = game_of("grobot9", "Game Robot 9", "Takatoku Toys", 160'000, 600, 740);
  game.draw = draw_game_robot;
  // On the pad the keys are where they are on the case.
  constexpr std::array<const char*, 9> kHosts = {
      "1, Keypad 7, Pad1 LB",   "2, Keypad 8, Pad1 Up",   "3, Keypad 9, Pad1 RB",
      "8, Keypad 4, Pad1 Left", "9, Keypad 5, Pad1 A",    "4, Keypad 6, Pad1 Right",
      "7, Keypad 1, Pad1 LT",   "6, Keypad 2, Pad1 Down", "5, Keypad 3, Pad1 RT"};
  for (std::size_t place = 0; place < kRobotKeys.size(); ++place) {
    const int lamp = kRobotKeys[place] - 1;
    constexpr double kSize = 126;
    game.lights.push_back(bar(0, lamp, robot_x(place), robot_y(place), kSize, kSize,
                              place % 2 == 0 ? Colour{255, 120, 50} : Colour{255, 210, 70}));
    game.buttons.push_back(bare(numbered("Key", lamp + 1), kHosts[place], lamp / 4, 1 << (lamp % 4), robot_x(place),
                                robot_y(place), kSize, kSize));
  }
  game.buttons.push_back(key("Repeat", "R, Pad1 Back", 3, 8, 482, 146, 88, 66, "Repeat", kYellow));
  game.buttons.push_back(key("Rest", "T, Pad1 X", 2, 2, 482, 304, 88, 66, "Rest", kYellow));
  game.buttons.push_back(key("Eighth Note", "Y, Pad1 Y", 2, 4, 482, 462, 88, 66, "8th\nNote", kYellow));
  constexpr int kStartLine = 4;
  game.buttons.push_back(
      key("Start/Pitch", "Return, Keypad Enter, Pad1 Start", kStartLine, 1, 40, 620, 126, 76, "Start", kRed, kWhite));
  game.buttons.push_back(key("Select", "S, Pad1 LStick", 3, 1, 186, 620, 126, 76, "Select"));
  game.buttons.push_back(key("Hit", "Space, H, Pad1 B", 3, 4, 332, 620, 126, 76, "Hit", kGreen, kWhite));
  made.interrupt_line = kStartLine;
  made.label = "ttgr-511";
  made.sha1 = "55ae7e23f6dd46cc6e1a65839327726678410c3a";
  made.wire = wire_game_robot;
  return made;
}

// ---- Tactix ----

constexpr int kTactixSide = 4;
[[nodiscard]] constexpr double tactix_x(int column) { return 176 + column * 96; }
[[nodiscard]] constexpr double tactix_y(int row) { return 158 + row * 104; }

void draw_tactix(Drawing& surface) {
  draw_case(surface, {226, 226, 230});
  surface.disc({320, 320}, 306, {164, 164, 168});
  surface.disc({320, 320}, 296, {18, 96, 214});
  for (int row = 0; row < kTactixSide; ++row) {
    for (int column = 0; column < kTactixSide; ++column) {
      surface.disc({tactix_x(column), tactix_y(row)}, 34, {12, 52, 120});
      surface.text(std::to_string(row * kTactixSide + column + 1), {tactix_x(column), tactix_y(row) + 47}, 13, kWhite,
                   0.16);
    }
  }
  surface.text("TACTIX", {320, 62}, 28, kWhite, 0.17);
}

Game::Outputs wire_tactix(const Ports& ports) {
  return {ports[kF], ports[kD], ports[kC] | ((ports[kE] & 1) << 4), speaker(ports[kG] & 1)};
}

NecGame make_tactix() {
  NecGame made;
  Game& game = made.game;
  game = game_of("tactix", "Tactix", "Castle Toy", 200'000, 640, 650);
  game.grids = 4;
  game.share = 4;
  game.draw = draw_tactix;
  constexpr std::array<const char*, 16> kHosts = {
      "1, Pad1 A",      "2, Pad1 B",      "3, Pad1 X",          "4, Pad1 Y",          "Q, Pad1 LB", "W, Pad1 RB",
      "E, Pad1 LT",     "R, Pad1 RT",     "A, Pad1 Left",       "S, Pad1 Right",      "D, Pad1 Up", "F, Pad1 Down",
      "Z, Pad1 LStick", "X, Pad1 RStick", "C, Pad1 RStickLeft", "V, Pad1 RStickRight"};
  for (int row = 0; row < kTactixSide; ++row) {
    for (int column = 0; column < kTactixSide; ++column) {
      const int number = row * kTactixSide + column;
      constexpr double kSize = 60;
      game.lights.push_back(disc(kTactixSide - 1 - row, column, tactix_x(column), tactix_y(row), kSize));
      game.buttons.push_back(bare(numbered("Square", number + 1), kHosts[static_cast<std::size_t>(number)], column,
                                  1 << row, tactix_x(column) - kSize / 2, tactix_y(row) - kSize / 2, kSize, kSize));
    }
  }
  game.buttons.push_back(round_key("Computer's Turn", "T, Pad1 Back", 4, 4, 46, 280, 80, "Comp\nTurn", kYellow));
  game.buttons.push_back(
      round_key("New Game", "Return, Keypad Enter, Pad1 Start", 4, 1, 514, 280, 80, "New\nGame", kYellow));
  made.label = "d557lc_512";
  made.sha1 = "15a5de28a3c03e6894d29c56b5b424983569ccf2";
  made.wire = wire_tactix;
  return made;
}

// ---- Name That Tune ----

constexpr int kNoughts = 9; // the segment of the two that are always there

[[nodiscard]] constexpr double bid_x(int bid) { return 42 + bid * 50; }

void draw_name_that_tune(Drawing& surface) {
  draw_case(surface, {198, 202, 214});
  for (double x = 26; x < 820; x += 20) {
    surface.box(x, 20, 6, 390, 2, {224, 228, 238});
  }
  surface.disc({156, 140}, 116, kWhite);
  surface.disc({684, 270}, 116, kWhite);
  surface.disc({468, 196}, 62, kWhite);
  surface.disc({468, 196}, 55, kBlack);
  surface.text("NAME THAT TUNE", {560, 58}, 26, kBlue, 0.17);
}

Game::Outputs wire_name_that_tune(const Ports& ports) {
  constexpr std::uint32_t kPower = 8;
  const std::uint32_t digit = ports[kE] | ((ports[kF] & 7) << 4);
  const std::uint32_t on = (ports[kD] & kPower) != 0 ? 1 : 0;
  return {on, digit | ((ports[kD] & 3) << 7) | (on << kNoughts), ports[kC] | ((ports[kD] << 2) & 0x30),
          speaker(ports[kG] & 1)};
}

NecGame make_name_that_tune() {
  NecGame made;
  Game& game = made.game;
  game = game_of("ctntune", "Name That Tune", "Castle Toy", 200'000, 840, 430);
  game.draw = draw_name_that_tune;
  constexpr Colour kYellowLamp{255, 214, 60};
  constexpr double kDigitHeight = 36;
  game.lights = {disc(0, 7, 156, 140, 220, kYellowLamp), disc(0, 8, 684, 270, 220)};
  add_digit(game.lights, {0, 0, {438, 196}, kDigitHeight, kRedLight, false});
  // The bids are hundreds of dollars: the noughts light up with the supply.
  std::vector<Light> noughts;
  add_digit(noughts, {0, 0, {468, 196}, kDigitHeight, kRedLight, false});
  add_digit(noughts, {0, 0, {498, 196}, kDigitHeight, kRedLight, false});
  for (Light& light : noughts) {
    constexpr int kMiddleBar = 6;
    if (light.segment != kMiddleBar) {
      light.segment = kNoughts;
      game.lights.push_back(light);
    }
  }
  constexpr std::array<const char*, 10> kHosts = {
      "1, Pad1 Left", "2, Pad1 Up", "3, Pad1 Right", "4, Pad1 Down",       "5, Pad1 LB",
      "6, Pad1 RB",   "7, Pad1 LT", "8, Pad1 RT",    "9, Pad1 RStickLeft", "0, Pad1 RStickRight"};
  for (int bid = 0; bid < static_cast<int>(kHosts.size()); ++bid) {
    game.buttons.push_back(round_key(numbered("Bid", bid + 1), kHosts[static_cast<std::size_t>(bid)], bid % 4,
                                     2 << (bid / 4), bid_x(bid), 330, 44, std::to_string(bid + 1), kWhite, kBlue));
  }
  game.buttons.push_back(bare("Yellow Button", "Y, Pad1 Y", 2, 8, 46, 30, 220, 220));
  game.buttons.push_back(bare("Red Button", "R, Pad1 B", 3, 8, 574, 160, 220, 220));
  game.buttons.push_back(round_key("Play", "Space, Pad1 A", 4, 8, 296, 44, 96, "Play", kGreen, kWhite));
  Button start = round_key("Start", "Return, Keypad Enter, Pad1 Start", 5, 1, 304, 170, 80, "Start", kBlue, kWhite);
  start.power = Power::On;
  game.buttons.push_back(start);
  made.off_line = 8;
  made.label = "d557lc_513";
  made.sha1 = "32b8fc8cb92fc1fd27da9148788a09d3bcd46a92";
  made.wire = wire_name_that_tune;
  return made;
}

// ---- Mini-Vid: Break Free ----

constexpr int kWallColumns = 14;
constexpr int kWallRows = 10;

void draw_break_free(Drawing& surface) {
  draw_case(surface, {52, 48, 46});
  surface.box(110, 30, 620, 420, 16, {150, 40, 34});
  surface.box(122, 42, 596, 396, 10, {6, 12, 14});
  surface.text("BREAK FREE", {420, 478}, 24, kWhite, 0.17);
}

Game::Outputs wire_break_free(const Ports& ports) {
  const std::uint32_t grids = (ports[kE] >> 2) | (ports[kF] << 2) | (ports[kG] << 6) | (ports[kH] << 10);
  return {grids, ports[kC] | (ports[kD] << 4) | ((ports[kE] & 3) << 8), 0, speaker(ports[kI] & 1)};
}

NecGame make_break_free() {
  NecGame made;
  Game& game = made.game;
  game = game_of("mvbfree", "Mini-Vid: Break Free", "Mego", 400'000, 840, 520);
  game.grids = kWallColumns;
  game.share = kWallColumns;
  game.draw = draw_break_free;
  for (int column = 0; column < kWallColumns; ++column) {
    for (int row = 0; row < kWallRows; ++row) {
      game.lights.push_back(bar(kWallColumns - 1 - column, kWallRows - 1 - row, 136 + column * 41.4, 54 + row * 37.8,
                                22, 30, kFluorescent));
    }
  }
  game.buttons = {key("P1 Up", kUpKeys, 0, 4, 742, 140, 74, 100, "^"),
                  key("P1 Down", kDownKeys, 0, 8, 742, 256, 74, 100, "V"),
                  key("P2 Up", kSecondUpKeys, 0, 2, 24, 140, 74, 100, "^"),
                  key("P2 Down", kSecondDownKeys, 0, 1, 24, 256, 74, 100, "V")};
  game.switches = {
      slide("Game Switch", "1, Pad1 Back", "Game", {{"1", 1, 4}, {"2", 1, 0}, {"3", 1, 8}}, 600, 484, 110, 14)};
  made.chip = Model::D553;
  made.label = "d553c_049";
  made.sha1 = "97887e486fa29b1fc4a5a40cacf3c960f67aacbf";
  made.wire = wire_break_free;
  made.multiplexed = false;
  return made;
}

// ---- Electronic Football ----

constexpr int kYards = 10;
constexpr double kYardPitch = 78;
[[nodiscard]] constexpr double yard_x(int yard) { return 40 + yard * kYardPitch; }

void draw_football(Drawing& surface) {
  constexpr Colour kGrass{14, 178, 58};
  constexpr Colour kPrint{42, 44, 42};
  draw_case(surface, {58, 60, 64});
  surface.box(22, 22, 816, 414, 6, kGrass);
  surface.box(22, 30, 816, 398, 0, kWhite);
  surface.box(30, 90, 800, 280, 0, kBlack);
  const auto title = [&](const char* text, double x, double y) { surface.text(text, {x, y}, 17, kPrint); };
  title("DOWN", 120, 56);
  title("FIELD POSITION", 430, 56);
  title("YARDS TO GO", 726, 56);
  title("HOME", 120, 404);
  title("TIME REMAINING", 430, 404);
  title("VISITOR", 726, 404);
  for (const double x : {222.0, 632.0}) {
    surface.box(x, 30, 6, 50, 0, kGrass);
    surface.box(x, 380, 6, 48, 0, kGrass);
  }
  constexpr std::array<const char*, 9> kLines = {"10", "20", "30", "40", "50", "40", "30", "20", "10"};
  double x = yard_x(1) - 1;
  for (const char* line : kLines) {
    surface.text(line, {x, 106}, 18, kWhite);
    surface.box(x - 1.5, 124, 3, 238, 0, kWhite);
    x += kYardPitch;
  }
  surface.box(30, 120, 800, 4, 0, kWhite);
  surface.text("ELECTRONIC FOOTBALL", {430, 462}, 22, kWhite, 0.17);
}

Game::Outputs wire_football(const Ports& ports) {
  const std::uint32_t grids = ports[kF] | (ports[kG] << 4) | ((ports[kH] & 3) << 8);
  return {grids, ports[kD] | (ports[kE] << 4) | (ports[kI] << 8), 0, speaker(ports[kH] & 4)};
}

NecGame make_football() {
  NecGame made;
  Game& game = made.game;
  game = game_of("efball", "Electronic Football", "Epoch", 400'000, 860, 640);
  game.grids = kYards;
  game.share = kYards;
  game.draw = draw_football;
  // A place on the field is a digit of thick bars, with a dot for a player in each row and a pointer above.
  struct Bar {
    int segment;
    double x;
    double y;
    double width;
    double height;
  };
  constexpr std::array<Bar, 13> kBars = {{{8, 0, 48, 50, 11},
                                          {9, 0, 108, 50, 11},
                                          {10, 0, 168, 50, 11},
                                          {3, 0, 63, 12, 42},
                                          {2, 0, 123, 12, 42},
                                          {0, 38, 63, 12, 42},
                                          {1, 38, 123, 12, 42},
                                          {4, 16, 40, 18, 8},
                                          {4, 16, 61, 18, 8},
                                          {5, 16, 100, 18, 8},
                                          {5, 16, 121, 18, 8},
                                          {6, 16, 160, 18, 8},
                                          {6, 16, 181, 18, 8}}};
  constexpr double kTop = 136;
  for (int yard = 0; yard < kYards; ++yard) {
    const double left = yard_x(yard) + 11;
    for (const Bar& piece : kBars) {
      game.lights.push_back(
          bar(yard, piece.segment, left + piece.x, kTop + piece.y, piece.width, piece.height, kFluorescent));
    }
    for (const double side : {-1.0, 1.0}) {
      Light stroke = disc(yard, 7, left + 25, kTop + 6, 5, kFluorescent);
      stroke.shape = Light::Shape::Stroke;
      stroke.to = {left + 25 + side * 13, kTop + 24};
      game.lights.push_back(stroke);
    }
  }
  game.buttons = {key("P1 Up", kUpKeys, 1, 1, 540, 492, 84, 60, "^"),
                  key("P1 Down", kDownKeys, 1, 2, 540, 562, 84, 60, "V"),
                  key("P1 Forward", "Right, Pad1 Right, Pad1 LStickRight", 1, 4, 634, 526, 84, 60, ">"),
                  key("P1 Pass", "Space, Pad1 A", 1, 8, 728, 492, 96, 60, "Pass", kRed, kWhite),
                  key("P1 Kick", "K, Pad1 B", 2, 8, 728, 562, 96, 60, "Kick", kYellow),
                  key("P2 Up", kSecondUpKeys, 2, 2, 40, 492, 84, 60, "^"),
                  key("P2 Down", kSecondDownKeys, 2, 1, 40, 562, 84, 60, "V"),
                  key("P2 Kick Return", "Q, Pad2 A", 2, 4, 134, 526, 96, 60, "Kick\nReturn", kRed, kWhite),
                  key("Down/Field", "Return, Pad1 Start", 0, 4, 270, 492, 110, 54, "Down\nField"),
                  key("Score/Time", "Tab, Pad1 Back", 0, 8, 400, 492, 110, 54, "Score\nTime")};
  game.switches = {slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"Ama", 0, 0}, {"Pro", 0, 1}}, 290, 590, 70, 14),
                   slide("Players Switch", "3, Pad1 LB", "Players", {{"1", 0, 2}, {"2", 0, 0}}, 420, 590, 70, 14)};
  made.chip = Model::D553;
  made.label = "d553c_080";
  made.sha1 = "6cc98074dae9361fa8c0ed6501b6a57ad325ccbd";
  made.wire = wire_football;
  made.multiplexed = false;
  return made;
}

} // namespace

std::span<const NecGame* const> games() {
  static const NecGame kGameRobot = make_game_robot();
  static const NecGame kTactix = make_tactix();
  static const NecGame kNameThatTune = make_name_that_tune();
  static const NecGame kBreakFree = make_break_free();
  static const NecGame kFootball = make_football();
  static const std::array<const NecGame*, 5> kGames = {&kGameRobot, &kTactix, &kNameThatTune, &kBreakFree, &kFootball};
  return kGames;
}

} // namespace vitrine::cores::ucom4
