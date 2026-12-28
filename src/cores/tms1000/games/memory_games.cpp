// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/hh_tms1k.cpp (how the lights, buttons and loudspeakers are wired)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Tables for Vitrine's own machine; the
// pictures of the cases are ours.

// The games that play a tune to be repeated, and Merlin.

#include "cores/handhelds/shapes.h"
#include "cores/tms1000/games/games.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vitrine::cores::tms1000 {
namespace {

using namespace handhelds;
using Model = devices::Tms1000Model;

constexpr int kFull = Game::kSpeakerFull;

// Three outputs together on the loudspeaker.
[[nodiscard]] int stepped_speaker(std::uint32_t lines) { return std::popcount(lines & 7) * kFull / 3; }

// ---- Simon ----

constexpr Point kSimonCentre{300, 300};

void draw_simon(Drawing& surface) {
  surface.disc({kSimonCentre.x, kSimonCentre.y + 4}, 292, {8, 8, 9});
  surface.disc(kSimonCentre, 290, {30, 30, 33});
  surface.disc(kSimonCentre, 282, {21, 21, 23});
  surface.disc(kSimonCentre, 119, {120, 122, 124});
  surface.disc(kSimonCentre, 116, {176, 178, 180});
  surface.box(kSimonCentre.x - 106, 288, 212, 3, 1, kBlack);
  surface.text("SIMON", {kSimonCentre.x, 246}, 38, kBlack, 0.17);
  surface.text("GAME", {244, 304}, 9, kBlack);
  surface.text("SKILL LEVEL", {356, 304}, 9, kBlack);
  surface.text("LAST", {238, 352}, 9, kBlack);
  surface.text("START", {300, 352}, 9, kBlack);
  surface.text("LONGEST", {362, 352}, 9, kBlack);
}

Light simon_lamp(int segment, double right, double down, const Colour& colour) {
  Light light = disc(0, segment, kSimonCentre.x, kSimonCentre.y, 552, colour);
  light.shape = Light::Shape::Sector;
  light.height = 262;
  light.corner = 12;
  light.to = {kSimonCentre.x + right, kSimonCentre.y + down};
  light.unlit = 0.5;
  return light;
}

Game::Outputs wire_simon(std::uint32_t r, std::uint32_t /*o*/) {
  return {1, (r >> 4) & 0x0F, (r & 7) | ((r >> 6) & 8), binary_speaker(r & 0x100)};
}

TiGame make_simon() {
  TiGame made;
  Game& game = made.game;
  game.id = "simon";
  game.name = "Simon";
  game.clock_hz = 325'000;
  game.cycles = kPeriods;
  game.width = 600;
  game.height = 600;
  game.behind = {58, 60, 64};
  game.draw = draw_simon;
  game.lights = {simon_lamp(0, -1, -1, {70, 235, 90}), simon_lamp(1, 1, -1, {255, 60, 48}),
                 simon_lamp(2, -1, 1, {255, 226, 60}), simon_lamp(3, 1, 1, {70, 110, 255})};
  const Colour yellow{222, 196, 40};
  game.buttons = {round_key("Last", "L, Pad1 LB", 2, 2, 224, 360, 28, "", yellow),
                  round_key("Start", "Return, Pad1 Start", 2, 1, 286, 360, 28, "", {208, 48, 36}),
                  round_key("Longest", "K, Pad1 RB", 2, 4, 348, 360, 28, "", yellow),
                  bare("Green", "Q, Pad1 X", 1, 1, 60, 60, 220, 220),
                  bare("Red", "W, Pad1 Y", 1, 2, 320, 60, 220, 220),
                  bare("Yellow", "A, Pad1 A", 1, 4, 60, 320, 220, 220),
                  bare("Blue", "S, Pad1 B", 1, 8, 320, 320, 220, 220)};
  game.switches = {
      slide("Game Switch", "1, Pad1 Back", "Game", {{"1", 0, 2}, {"2", 0, 1}, {"3", 0, 4}}, 217, 325, 54, 11, kBlack),
      slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"1", 3, 2}, {"2", 3, 4}, {"3", 3, 8}, {"4", 3, 1}}, 320, 325,
            72, 11, kBlack)};
  made.chip = Model::Tms1000;
  game.maker = "Milton Bradley";
  made.program = {"tms1000.u1", 1024, "35dddb018a8a2b31f377ab49c1f0cb76951b81c0"};
  made.second_program = {"mp3300, revision F", 1024, "45960e4242a08495f2a99fc5d44728eabd93cd9f"};
  made.wire = wire_simon;
  return made;
}

// ---- Super Simon ----

constexpr std::array<Colour, 4> kSuperColours = {{{255, 226, 60}, {70, 235, 90}, {70, 110, 255}, {255, 60, 48}}};

[[nodiscard]] constexpr double super_simon_x(int segment) { return 140 + (3 - segment) * 128; }

void draw_super_simon(Drawing& surface) {
  surface.box(16, 20, 768, 566, 60, {10, 10, 11});
  surface.shaded_box(20, 20, 760, 560, 58, {44, 44, 48}, {24, 24, 26});
  surface.box(130, 246, 532, 108, 8, {150, 152, 154});
  surface.text("SUPER SIMON", {396, 300}, 24, kBlack, 0.17);
  surface.text("DECISION", {180, 262}, 10, kBlack);
  surface.text("LONGEST", {180, 314}, 10, kBlack);
  surface.text("LAST", {612, 262}, 10, kBlack);
  surface.text("START", {612, 314}, 10, kBlack);
  surface.text("SPEED", {66, 214}, 11, kWhite);
  surface.text("GAME", {704, 180}, 11, kWhite);
  surface.text("SKILL", {704, 326}, 11, kWhite);
}

// R4 to R7 light the same colour on both sides, and R9 and R10 ask for the switch of the skill.
Game::Outputs wire_super_simon(std::uint32_t r, std::uint32_t /*o*/) {
  return {1, (r >> 4) & 0x0F, (r & 0x0F) | ((r >> 5) & 0x30), binary_speaker(r & 0x100)};
}

TiGame make_super_simon() {
  TiGame made;
  Game& game = made.game;
  game.id = "ssimon";
  game.name = "Super Simon";
  // The oscillator runs at one of three speeds: 200, 275 or 400 kHz.
  game.clock_hz = 4'400'000;
  game.cycles = kPeriods * 16;
  game.width = 800;
  game.height = 600;
  game.behind = {58, 60, 64};
  game.draw = draw_super_simon;
  const std::array<const char*, 4> names = {"Yellow", "Green", "Blue", "Red"};
  const std::array<int, 4> bits = {1, 2, 4, 8};
  const std::array<const char*, 4> first_keys = {"V, Pad1 B", "C, Pad1 A", "X, Pad1 X", "Z, Pad1 Y"};
  const std::array<const char*, 4> second_keys = {"R, Pad2 B", "E, Pad2 A", "W, Pad2 X", "Q, Pad2 Y"};
  for (int segment = 0; segment < 4; ++segment) {
    const auto index = static_cast<std::size_t>(segment);
    const double x = super_simon_x(segment);
    for (const bool first : {false, true}) {
      const double y = first ? 366 : 60;
      Light lamp = bar(0, segment, x, y, 116, 174, kSuperColours[index]);
      lamp.corner = 16;
      lamp.unlit = 0.5;
      game.lights.push_back(lamp);
      game.buttons.push_back(bare(std::string(first ? "P1 " : "P2 ") + names[index],
                                  first ? first_keys[index] : second_keys[index], first ? 3 : 1, bits[index], x, y, 116,
                                  174));
    }
  }
  game.buttons.push_back(key("Decision", "D, Pad1 RT", 2, 8, 150, 270, 60, 28, "", {222, 196, 40}));
  game.buttons.push_back(key("Longest", "K, Pad1 RB", 2, 4, 150, 322, 60, 28, "", {222, 196, 40}));
  game.buttons.push_back(key("Last", "L, Pad1 LB", 2, 2, 582, 270, 60, 28, "", {222, 196, 40}));
  game.buttons.push_back(key("Start", "Return, Pad1 Start", 2, 1, 582, 322, 60, 28, "", {208, 48, 36}));
  game.switches = {
      slide("Game Switch", "1, Pad1 Back", "Game", {{"1", 0, 1}, {"2", 0, 2}, {"3", 0, 4}, {"4", 0, 8}, {"5", 0, 0}},
            696, 192, 16, 110),
      slide("Skill Switch", "2, Pad1 LT", "Skill level",
            {{"H-H", 5, 2}, {"1", 4, 2}, {"2", 4, 4}, {"3", 4, 8}, {"4", 4, 1}}, 676, 340, 16, 110),
      slide("Speed Switch", "3, Pad1 LStick", "Speed",
            {{"Simple", 0, 0, kPeriods * 22}, {"Normal", 0, 0, kPeriods * 16}, {"Super", 0, 0, kPeriods * 11}}, 42, 230,
            16, 90)};
  game.switches[2].first = 1;
  made.chip = Model::Tms1100;
  game.maker = "Milton Bradley";
  made.program = {"mp3476", 2048, "cbd0bcfc11a534aa0be5d011584cdcac58ff437a"};
  made.wire = wire_super_simon;
  return made;
}

// ---- Merlin and Master Merlin ----

constexpr double kMerlinPitch = 104;
[[nodiscard]] constexpr Point merlin_place(int number) {
  if (number == 0) {
    return {240, 128};
  }
  if (number == 10) {
    return {240, 128 + kMerlinPitch * 4};
  }
  return {240 + ((number - 1) % 3 - 1) * kMerlinPitch, 128 + ((number - 1) / 3 + 1) * kMerlinPitch};
}

void draw_merlin_case(Drawing& surface, const Colour& body, const char* name) {
  const Colour dark = boards::mix(body, kBlack, 0.35);
  surface.box(40, 14, 400, 932, 46, kBlack);
  surface.shaded_box(44, 14, 392, 924, 44, boards::mix(body, kWhite, 0.14), body);
  surface.box(72, 70, 336, 532, 26, dark);
  for (int number = 0; number <= 10; ++number) {
    const Point at = merlin_place(number);
    surface.disc({at.x, at.y + 3}, 44, kBlack);
    surface.disc(at, 43, boards::mix(body, kWhite, 0.1));
    surface.disc(at, 36, body);
    surface.text(std::to_string(number), {at.x, at.y - 21}, 14, kWhite);
  }
  surface.text(name, {240, 640}, 34, kWhite, 0.17);
}
void draw_merlin(Drawing& surface) { draw_merlin_case(surface, {176, 34, 42}, "MERLIN"); }
void draw_master_merlin(Drawing& surface) { draw_merlin_case(surface, {40, 88, 126}, "MASTER MERLIN"); }

Game::Outputs wire_merlin(std::uint32_t r, std::uint32_t o) {
  return {1, r & 0x7FF, o & 0x0F, stepped_speaker(o >> 4)};
}

TiGame make_merlin(bool master) {
  TiGame made;
  Game& game = made.game;
  game.id = master ? "mmerlin" : "merlin";
  game.name = master ? "Master Merlin" : "Merlin";
  game.clock_hz = master ? 425'000 : 350'000;
  game.cycles = kPeriods;
  game.width = 480;
  game.height = 960;
  game.behind = {58, 60, 64};
  game.draw = master ? draw_master_merlin : draw_merlin;
  struct Pad {
    const char* host;
    int line;
    int bits;
  };
  constexpr std::array<Pad, 11> kPads = {{{"0, Keypad 0, Pad1 Y", 0, 1},
                                          {"1, Keypad 7, Pad1 LB", 0, 2},
                                          {"2, Keypad 8, Pad1 Up", 0, 8},
                                          {"3, Keypad 9, Pad1 RB", 0, 4},
                                          {"4, Keypad 4, Pad1 Left", 1, 1},
                                          {"5, Keypad 5, Pad1 A", 1, 2},
                                          {"6, Keypad 6, Pad1 Right", 1, 8},
                                          {"7, Keypad 1, Pad1 LT", 1, 4},
                                          {"8, Keypad 2, Pad1 Down", 2, 1},
                                          {"9, Keypad 3, Pad1 RT", 2, 2},
                                          {"-, Keypad ., Pad1 B", 2, 8}}};
  for (int number = 0; number <= 10; ++number) {
    const Point at = merlin_place(number);
    const Pad& pad = kPads[static_cast<std::size_t>(number)];
    game.lights.push_back(disc(0, number, at.x, at.y + 6, 20));
    game.buttons.push_back(
        bare("Key " + std::to_string(number), pad.host, pad.line, pad.bits, at.x - 42, at.y - 42, 84, 84));
  }
  game.buttons.push_back(key("New Game", "Return, Pad1 Start", 3, 8, 104, 690, 124, 88, "New Game"));
  game.buttons.push_back(key("Same Game", "\\, Pad1 Back", 2, 4, 252, 690, 124, 88, "Same Game"));
  game.buttons.push_back(
      key(master ? "Score" : "Hit Me", "H, Pad1 X", 3, 4, 104, 804, 124, 88, master ? "Score" : "Hit Me"));
  game.buttons.push_back(key("Comp Turn", "C, Pad1 RStick", 3, 2, 252, 804, 124, 88, "Comp Turn"));
  made.chip = master ? Model::Tms1400 : Model::Tms1100;
  game.maker = "Parker Brothers";
  if (master) {
    made.program = {"mp7351", 4096, "242c1278ddfe92c28fd7cd87300e48e7a4827831"};
    made.output_array = {"tms1400_mmerlin_output.pla", 557, "f2afc52df700daa0eb7356c7876af9b2966f971b"};
  } else {
    made.program = {"mp3404a", 2048, "76ca3605d3fde1df62f79b9bb1f534c2a2ae0229"};
    made.output_array = {"tms1100_merlin_output.pla", 365, "12bd58e4d6676eb8c7059ef53598279e4f1a32ea"};
  }
  made.wire = wire_merlin;
  return made;
}

// ---- Copy Cat ----

void draw_copy_cat(Drawing& surface) {
  surface.box(16, 20, 568, 568, 90, {120, 118, 108});
  surface.shaded_box(20, 16, 560, 564, 88, {238, 236, 222}, {214, 211, 196});
  struct Pad {
    double x;
    double y;
    double width;
    double height;
    Colour colour;
  };
  const std::array<Pad, 4> pads = {{{160, 48, 280, 96, {226, 214, 62}},
                                    {52, 160, 96, 280, {216, 64, 58}},
                                    {452, 160, 96, 280, {226, 142, 58}},
                                    {160, 456, 280, 96, {70, 190, 84}}}};
  for (const Pad& pad : pads) {
    surface.box(pad.x - 2, pad.y + 4, pad.width + 4, pad.height, 46, {110, 108, 98});
    surface.box(pad.x, pad.y, pad.width, pad.height, 46, pad.colour);
  }
  surface.box(172, 172, 256, 256, 14, kBlack);
  surface.text("COPY CAT", {300, 262}, 20, kWhite);
  surface.text("SKILL", {214, 222}, 11, kWhite);
  surface.text("GAME", {214, 392}, 11, kWhite);
}

Game::Outputs wire_copy_cat(std::uint32_t r, std::uint32_t o) {
  constexpr std::array<int, 4> kLevels = {0, kFull, -kFull, 0};
  return {1, r & 0x0F, (r >> 4) & 0x0F, kLevels[o & 3]};
}

TiGame make_copy_cat() {
  TiGame made;
  Game& game = made.game;
  game.id = "copycat";
  game.name = "Copy Cat";
  game.clock_hz = 320'000;
  game.cycles = kPeriods;
  game.width = 600;
  game.height = 600;
  game.behind = {58, 60, 64};
  game.draw = draw_copy_cat;
  game.lights = {disc(0, 0, 300, 442, 22, {70, 235, 90}), disc(0, 1, 160, 300, 22, {255, 60, 48}),
                 disc(0, 2, 440, 300, 22, {255, 156, 48}), disc(0, 3, 300, 158, 22, {255, 236, 70})};
  game.buttons = {bare("Green", "Q, Pad1 X", 0, 1, 160, 456, 280, 96),
                  bare("Red", "W, Pad1 Y", 0, 2, 52, 160, 96, 280),
                  bare("Orange", "S, Pad1 B", 0, 4, 452, 160, 96, 280),
                  bare("Yellow", "A, Pad1 A", 0, 8, 160, 48, 280, 96),
                  key("Best Play", "K, Pad1 RB", 3, 1, 356, 306, 60, 40, "Best", {226, 214, 62}),
                  key("Play", "Return, Pad1 Start", 3, 2, 262, 302, 76, 48, "Play", {70, 190, 84}),
                  key("Replay", "L, Pad1 LB", 3, 4, 184, 306, 60, 40, "Replay", {226, 214, 62})};
  game.switches = {
      slide("Skill Switch", "2, Pad1 LT", "Skill level", {{"1", 1, 1}, {"2", 1, 2}, {"3", 1, 4}, {"4", 1, 8}}, 258, 216,
            128, 14),
      slide("Game Switch", "1, Pad1 Back", "Game", {{"1", 2, 1}, {"2", 2, 2}, {"3", 2, 4}}, 258, 386, 96, 14)};
  made.chip = Model::Tms1000;
  game.maker = "Tiger Electronics";
  made.program = {"mp0919", 1024, "16daadb8dbf53aaab8a71833017b4a578d035d6d"};
  made.output_array = {"tms1000_copycat_output.pla", 365, "ac1a003eab3f69e09e9050cb24ea17211e0523fe"};
  made.wire = wire_copy_cat;
  return made;
}

} // namespace

const TiGame& simon() {
  static const TiGame kGame = make_simon();
  return kGame;
}
const TiGame& super_simon() {
  static const TiGame kGame = make_super_simon();
  return kGame;
}
const TiGame& merlin() {
  static const TiGame kGame = make_merlin(false);
  return kGame;
}
const TiGame& master_merlin() {
  static const TiGame kGame = make_merlin(true);
  return kGame;
}
const TiGame& copy_cat() {
  static const TiGame kGame = make_copy_cat();
  return kGame;
}

} // namespace vitrine::cores::tms1000
