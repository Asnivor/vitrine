// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/games/mps7600/mps7600.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>

namespace {

using Chip = vitrine::devices::Mps7600;

// What peek() gives.
enum Register : std::size_t { kScoreA, kScoreB, kPhase, kWait, kReturns, kSpeed, kBallX, kBallY, kBallDx, kBallDy };
constexpr int kPlaying = 1;
constexpr int kOver = 2;

int count(const Chip& chip, Chip::Element element) {
  return static_cast<int>(std::ranges::count(chip.elements(), static_cast<std::uint8_t>(element)));
}
bool sounds(const Chip& chip) {
  return std::ranges::any_of(chip.sound(), [](int level) { return level != 0; });
}

// Moves every bat to the ball, in the half where the frame's ball will be.
void follow(const Chip& chip, Chip::Input& input, int field_height) {
  const int middle = chip.peek(kBallY) + 2;
  input.paddles.fill(std::clamp(middle * Chip::kPaddleMost / field_height, 0, Chip::kPaddleMost));
}

} // namespace

TEST_CASE("MPS 7600: a volley speeds up, and a miss counts for the other side", "[mps7600]") {
  Chip chip(Chip::Mask::Mps7600);
  Chip::Input input;
  chip.run_frame(input);
  CHECK(chip.elements().size() == 176u * 236u);
  CHECK(chip.frame_lines() == 262);
  CHECK(count(chip, Chip::kScore) > 0);
  CHECK(count(chip, Chip::kBall) == 0);

  bool heard = false;
  for (int frame = 0; frame < 3000 && chip.peek(kReturns) < 9; ++frame) {
    follow(chip, input, 192);
    chip.run_frame(input);
    heard = heard || sounds(chip);
  }
  CHECK(chip.peek(kReturns) == 9);
  CHECK(chip.peek(kSpeed) == 2);
  CHECK(heard);
  CHECK(count(chip, Chip::kScore) == 0); // only between points
  CHECK(count(chip, Chip::kBall) == 8);  // a dot of two clocks by four lines

  input.paddles.fill(0);
  for (int frame = 0; frame < 3000 && chip.peek(kPhase) == kPlaying; ++frame) {
    // away from the ball, whichever half of the field it is in
    input.paddles.fill(chip.peek(kBallY) < 96 ? Chip::kPaddleMost : 0);
    chip.run_frame(input);
  }
  CHECK(chip.peek(kScoreA) + chip.peek(kScoreB) == 1);
  CHECK(count(chip, Chip::kScore) > 0);
}

TEST_CASE("MPS 7600: the amateur switches keep the ball from the highest speed", "[mps7600]") {
  Chip chip(Chip::Mask::Mps7600);
  Chip::Input input;
  input.amateur_a = true;
  input.amateur_b = true;
  int fastest = 0;
  for (int frame = 0; frame < 4000 && chip.peek(kReturns) < 12; ++frame) {
    follow(chip, input, 192);
    chip.run_frame(input);
    fastest = std::max(fastest, static_cast<int>(chip.peek(kSpeed)));
  }
  CHECK(chip.peek(kReturns) == 12);
  CHECK(fastest == 1);
}

TEST_CASE("MPS 7600: a game ends at 21, and Reset starts another", "[mps7600]") {
  Chip chip(Chip::Mask::Mps7601);
  Chip::Input input;
  int frames = 0;
  for (; frames < 60000 && chip.peek(kPhase) != kOver; ++frames) {
    input.paddles.fill(chip.peek(kBallY) < 120 ? Chip::kPaddleMost : 0);
    chip.run_frame(input);
  }
  CHECK(std::max(chip.peek(kScoreA), chip.peek(kScoreB)) == 21);
  input.reset = true;
  chip.run_frame(input);
  CHECK(chip.peek(kScoreA) + chip.peek(kScoreB) == 0);
  CHECK(chip.peek(kPhase) == 0);
}

TEST_CASE("MPS 7600: the Serve button waits to be pressed", "[mps7600]") {
  Chip chip(Chip::Mask::Mps7600);
  Chip::Input input;
  input.manual = true;
  for (int frame = 0; frame < 300; ++frame) {
    chip.run_frame(input);
  }
  CHECK(chip.peek(kPhase) == 0);
  input.serve = true;
  chip.run_frame(input);
  CHECK(chip.peek(kPhase) == kPlaying);
}

TEST_CASE("MPS 7600: hockey's walls return the puck beside the goals", "[mps7600]") {
  Chip chip(Chip::Mask::Mps7600);
  Chip::Input input;
  input.game = Chip::Game::Hockey;
  chip.run_frame(input);
  CHECK(count(chip, Chip::kPlayerA) == 2 * 16); // the goalies alone, as the captures show
  CHECK(count(chip, Chip::kPlayerB) == 2 * 12); // broken, for a set without colour
  input.variation = true;
  chip.run_frame(input);
  CHECK(count(chip, Chip::kPlayerA) == 2 * 32);
}

TEST_CASE("MPS 7600: handball for one counts the volleys and the returns", "[mps7600]") {
  Chip chip(Chip::Mask::Mps7600);
  Chip::Input input;
  input.game = Chip::Game::Handball;
  input.variation = true;
  for (int frame = 0; frame < 3000 && chip.peek(kScoreB) < 5; ++frame) {
    follow(chip, input, 192);
    chip.run_frame(input);
  }
  CHECK(chip.peek(kScoreB) == 5);
  CHECK(chip.peek(kScoreA) == 0);
  for (int frame = 0; frame < 3000 && chip.peek(kPhase) == kPlaying; ++frame) {
    input.paddles.fill(chip.peek(kBallY) < 96 ? Chip::kPaddleMost : 0);
    chip.run_frame(input);
  }
  CHECK(chip.peek(kScoreA) == 1);
}

TEST_CASE("MPS 7600: fifteen shots at the target", "[mps7600]") {
  Chip chip(Chip::Mask::Mps7600);
  Chip::Input input;
  input.game = Chip::Game::Target;
  input.variation = true;
  int shots = 0;
  for (int frame = 0; frame < 5000 && chip.peek(kPhase) != kOver; ++frame) {
    input.trigger = false;
    if (chip.peek(kPhase) == kPlaying) {
      // the first dot of the target, for every second shot
      const auto lit = std::ranges::find(chip.elements(), static_cast<std::uint8_t>(Chip::kTarget));
      REQUIRE(lit != chip.elements().end());
      const auto at = static_cast<int>(lit - chip.elements().begin());
      input.gun_x = shots % 2 == 0 ? at % Chip::kWidth + 6 : -1;
      input.gun_y = at / Chip::kWidth + 10;
      input.trigger = true;
      ++shots;
    }
    chip.run_frame(input);
  }
  CHECK(chip.peek(kScoreA) == 15);
  CHECK(chip.peek(kScoreB) == 8);
}
