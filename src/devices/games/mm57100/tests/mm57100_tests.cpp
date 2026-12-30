// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/games/mm57100/mm57100.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace {

using Chip = vitrine::devices::Mm57100;

// What peek() gives.
enum Register : std::size_t { kLeftScore, kRightScore, kPhase, kWait, kHits, kServer, kTurn, kBallX, kBallY };
constexpr int kPlaying = 1;
constexpr int kOver = 2;
constexpr int kFieldHeight = 200;

int count(const Chip& chip, Chip::Colour colour) {
  return static_cast<int>(std::ranges::count(chip.picture(), static_cast<std::uint8_t>(colour)));
}
int sounding_lines(const Chip& chip) { return static_cast<int>(std::ranges::count(chip.sound(), std::uint8_t{1})); }

void follow(const Chip& chip, Chip::Input& input) {
  // the paddle's travel is of 190 lines, from the sixth
  const int middle = chip.peek(kBallY) + 4 - 6;
  input.left = std::clamp(middle * Chip::kPaddleMost / 190, 1, Chip::kPaddleMost - 1);
  input.right = input.left;
}
void avoid(const Chip& chip, Chip::Input& input) {
  input.left = chip.peek(kBallY) < kFieldHeight / 2 ? Chip::kPaddleMost : 0;
  input.right = input.left;
}

} // namespace

TEST_CASE("MM57100: tennis is served after 1.6 seconds and won at 15", "[mm57100]") {
  Chip chip;
  Chip::Input input{128, 128, false, false};
  chip.run_frame(input);
  CHECK(chip.picture().size() == 55u * 242u);
  const int with_score = count(chip, Chip::kLightYellow);
  for (int frame = 1; frame < 95; ++frame) {
    chip.run_frame(input);
  }
  CHECK(chip.peek(kPhase) == 0);
  chip.run_frame(input);
  CHECK(chip.peek(kPhase) == kPlaying);
  CHECK(count(chip, Chip::kLightYellow) == kFieldHeight); // the net alone
  CHECK(with_score > kFieldHeight);
  CHECK(count(chip, Chip::kLightCyan) == 8); // the ball
  CHECK(count(chip, Chip::kLightOrange) == 2 * 18);

  for (int frame = 0; frame < 20000 && chip.peek(kPhase) != kOver; ++frame) {
    avoid(chip, input);
    chip.run_frame(input);
  }
  // who misses is the one served to: the winner of the last point wins the next
  CHECK(std::max(chip.peek(kLeftScore), chip.peek(kRightScore)) == 15);
  CHECK(std::min(chip.peek(kLeftScore), chip.peek(kRightScore)) == 0);
}

TEST_CASE("MM57100: a hit sounds to the end of its frame and for one more", "[mm57100]") {
  Chip chip;
  Chip::Input input{128, 128, false, false};
  int first = 0;
  for (int frame = 0; frame < 1000 && first == 0; ++frame) {
    follow(chip, input);
    chip.run_frame(input);
    first = sounding_lines(chip);
  }
  CHECK(first > 0);
  follow(chip, input);
  chip.run_frame(input);
  CHECK(sounding_lines(chip) == 134); // of 262 lines, sixteen on and sixteen off
}

TEST_CASE("MM57100: Game Select goes round, and Reset sizes the bats at the edges", "[mm57100]") {
  Chip chip;
  Chip::Input input{128, 128, false, false};
  const auto press = [&](bool Chip::Input::* button) {
    input.*button = true;
    chip.run_frame(input);
    chip.run_frame(input); // held: once is enough
    input.*button = false;
    chip.run_frame(input);
  };
  press(&Chip::Input::select);
  CHECK(chip.game() == Chip::Game::Hockey);
  press(&Chip::Input::select);
  CHECK(chip.game() == Chip::Game::Handball);
  CHECK(count(chip, Chip::kLightOrange) > 0);
  press(&Chip::Input::select);
  CHECK(chip.game() == Chip::Game::Tennis);

  input.left = 0;
  input.right = Chip::kPaddleMost;
  press(&Chip::Input::reset);
  CHECK(count(chip, Chip::kLightOrange) == 9 + 36);
}

TEST_CASE("MM57100: handball's players take turns", "[mm57100]") {
  Chip chip;
  Chip::Input input{128, 128, true, false};
  chip.run_frame(input);
  input.select = false;
  chip.run_frame(input);
  input.select = true;
  chip.run_frame(input);
  input.select = false;
  REQUIRE(chip.game() == Chip::Game::Handball);
  int turns = 0;
  int last = chip.peek(kTurn);
  for (int frame = 0; frame < 3000 && chip.peek(kHits) < 6; ++frame) {
    follow(chip, input);
    chip.run_frame(input);
    if (chip.peek(kTurn) != last) {
      last = chip.peek(kTurn);
      ++turns;
    }
  }
  CHECK(chip.peek(kHits) == 6);
  CHECK(turns == 7); // one at the serve
  CHECK(chip.peek(kLeftScore) + chip.peek(kRightScore) == 0);
}
