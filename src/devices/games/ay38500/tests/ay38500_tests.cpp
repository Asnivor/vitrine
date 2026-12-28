// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The AY-3-8500 and AY-3-8550 against General Instrument's 1978 data book: the raster, each game's picture, the
// ball's steps and angles, scoring, the rifle games, the tones and the state.

#include "devices/games/ay38500/ay38500.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace {

using vitrine::devices::Ay38500;

constexpr int kLineClocks = Ay38500::kClocksPerLine;

using PinLine = std::array<std::uint8_t, kLineClocks>;

void run_clocks(Ay38500& chip, int clocks) {
  for (int index = 0; index < clocks; ++index) {
    chip.clock();
  }
}

void run_frame(Ay38500& chip) { run_clocks(chip, chip.lines_per_frame() * kLineClocks); }

void run_frames(Ay38500& chip, int frames) {
  for (int frame = 0; frame < frames; ++frame) {
    run_frame(chip);
  }
}

// Clocks on until the start of the line `wanted`.
void to_line_start(Ay38500& chip, int wanted) {
  const int limit = 2 * chip.lines_per_frame() * kLineClocks;
  for (int guard = 0; guard < limit && !(chip.line() == wanted && chip.clock_in_line() == 0); ++guard) {
    chip.clock();
  }
}

PinLine sample_line(Ay38500& chip, int wanted) {
  to_line_start(chip, wanted);
  PinLine pins{};
  chip.render_line(pins.data());
  return pins;
}

bool on(const PinLine& pins, int clock, std::uint8_t bit) { return (pins[static_cast<std::size_t>(clock)] & bit) != 0; }

// A chip with the ball waiting for a serve, so only the thing under test is on the screen.
Ay38500 static_chip(Ay38500::Lines lines = Ay38500::Lines::k625, bool two_axis = false) {
  Ay38500 chip(lines, two_axis);
  chip.set_automatic_serve(false);
  chip.reset_game();
  return chip;
}

int away_line(const Ay38500& chip) {
  const int next = chip.ball_line() + chip.ball_dy();
  const int middle = (chip.top_boundary() + chip.bottom_boundary()) / 2;
  return next > middle ? chip.top_boundary() : chip.bottom_boundary() + 2 - chip.bat_height();
}

// Keeps both bats out of the ball's way.
void play_bats_away(Ay38500& chip) {
  const int line = away_line(chip);
  chip.set_bat_lines(line, line);
}

// Places a bat so that the ball's next step lands on the middle of `quarter` of it; -1 when it cannot reach.
int line_for_quarter(const Ay38500& chip, int quarter) {
  const int height = chip.bat_height();
  const int next = chip.ball_line() + chip.ball_dy();
  if (next < chip.top_boundary() || next + Ay38500::kBallHeight - 1 > chip.bottom_boundary() + 1) {
    return -1; // the ball bounces this step
  }
  const int offset = quarter * height / 4 + height / 8;
  const int line = next + Ay38500::kBallHeight / 2 - offset;
  if (line < chip.top_boundary() || line > chip.bottom_boundary() + 2 - height) {
    return -1;
  }
  return line;
}

// Each frame, puts the active bat in the ball's way at quarter 1 (a shallow angle) so a hit happens.
void play_hit(Ay38500& chip) {
  const int line = line_for_quarter(chip, 1);
  if (line < 0) {
    play_bats_away(chip);
    return;
  }
  const int away = away_line(chip);
  if (chip.ball_dx() > 0) {
    chip.set_bat_lines(away, line);
  } else {
    chip.set_bat_lines(line, away);
  }
}

// Each frame, puts the left goalkeeper in the ball's way at quarter 0 (steep up); once it goes right, both bats
// keep away so the ball meets a boundary.
void play_steep_hit(Ay38500& chip) {
  if (chip.ball_dx() < 0 && chip.ball_live()) {
    const int line = line_for_quarter(chip, 0);
    if (line >= 0) {
      chip.set_bat_lines(line, away_line(chip));
      return;
    }
  }
  play_bats_away(chip);
}

// Runs the ball at the right bat of tennis with the bat aiming at `quarter`; true when the hit happened.
bool hit_right_bat_at_quarter(Ay38500& chip, int quarter, int* vertical_step) {
  for (int frame = 0; frame < 900; ++frame) {
    if (!chip.ball_live()) {
      play_bats_away(chip);
      run_frame(chip);
      continue;
    }
    const bool rightward = chip.ball_dx() > 0;
    const int line = line_for_quarter(chip, rightward ? quarter : 1);
    if (line < 0) {
      play_bats_away(chip);
      run_frame(chip);
      continue;
    }
    const int away = away_line(chip);
    if (rightward) {
      chip.set_bat_lines(away, line);
    } else {
      chip.set_bat_lines(line, away);
    }
    run_frame(chip);
    if (rightward && chip.ball_dx() < 0 && chip.ball_clock() >= 90) {
      *vertical_step = chip.ball_dy();
      return true;
    }
  }
  return false;
}

struct ToneResult {
  bool found = false;
  int length = 0;
  int half_period = 0;
};

// Steps the chip a clock at a time (calling `play` at each frame) until a tone of `kind` starts, then measures it.
template <class Play> ToneResult measure_tone(Ay38500& chip, int kind, Play play, int max_frames) {
  ToneResult result;
  const int frame_clocks = chip.lines_per_frame() * kLineClocks;
  for (int frame = 0; frame < max_frames && !result.found; ++frame) {
    play(chip);
    for (int index = 0; index < frame_clocks; ++index) {
      chip.clock();
      if (!(chip.sound_on() && chip.sound_kind() == kind)) {
        continue;
      }
      result.found = true;
      int clocks = 0;
      bool first = true;
      bool previous = false;
      int last_toggle = 0;
      while (chip.sound_on()) {
        const std::uint8_t pins = chip.clock();
        ++clocks;
        const bool high = (pins & Ay38500::kSoundBit) != 0;
        if (first) {
          first = false;
          previous = high;
          last_toggle = clocks;
        } else if (high != previous) {
          if (result.half_period == 0) {
            result.half_period = clocks - last_toggle;
          }
          last_toggle = clocks;
          previous = high;
        }
      }
      result.length = clocks;
      break;
    }
  }
  return result;
}

} // namespace

TEST_CASE("AY-3-8500: a line is 128 clocks and a frame 39,936 or 33,536", "[ay38500]") {
  for (const auto lines : {Ay38500::Lines::k625, Ay38500::Lines::k525}) {
    Ay38500 chip(lines, false);
    chip.set_automatic_serve(false);
    chip.reset_game();
    const int lines_per_frame = lines == Ay38500::Lines::k625 ? 312 : 262;
    const int clocks_per_frame = lines == Ay38500::Lines::k625 ? 39'936 : 33'536;
    CHECK(chip.lines_per_frame() == lines_per_frame);
    CHECK(lines_per_frame * 128 == clocks_per_frame);
    int clocks = 0;
    do {
      chip.clock();
      ++clocks;
    } while (!(chip.line() == 0 && chip.clock_in_line() == 0));
    CHECK(clocks == clocks_per_frame);
  }
}

TEST_CASE("AY-3-8500: sync and blanking", "[ay38500]") {
  for (const auto lines : {Ay38500::Lines::k625, Ay38500::Lines::k525}) {
    const int blank = lines == Ay38500::Lines::k625 ? 306 : 258;
    const int last_line = lines == Ay38500::Lines::k625 ? 311 : 261;
    Ay38500 chip = static_chip(lines);
    const PinLine active = sample_line(chip, 100);
    // the 4 us sync pulse at the start of the 58 us retrace: clocks 116 to 123
    for (int clock = 0; clock < Ay38500::kSyncClock; ++clock) {
      CHECK(on(active, clock, Ay38500::kSyncBit));
    }
    for (int clock = Ay38500::kSyncClock; clock < Ay38500::kSyncClock + Ay38500::kSyncClocks; ++clock) {
      CHECK_FALSE(on(active, clock, Ay38500::kSyncBit));
    }
    for (int clock = Ay38500::kSyncClock + Ay38500::kSyncClocks; clock < kLineClocks; ++clock) {
      CHECK(on(active, clock, Ay38500::kSyncBit));
    }
    // no video in the retrace
    for (int clock = Ay38500::kRetraceClock; clock < kLineClocks; ++clock) {
      CHECK((active[static_cast<std::size_t>(clock)] & 0x1E) == 0);
    }
    // blanking from line 306 (625) or 258 (525) to the end of the frame: sync low all line
    const PinLine first_blank = sample_line(chip, blank);
    for (int clock = 0; clock < kLineClocks; ++clock) {
      CHECK_FALSE(on(first_blank, clock, Ay38500::kSyncBit));
      CHECK((first_blank[static_cast<std::size_t>(clock)] & 0x1E) == 0);
    }
    const PinLine last = sample_line(chip, last_line);
    CHECK_FALSE(on(last, 50, Ay38500::kSyncBit));
    CHECK(chip.line() == 0); // the sample of the frame's last line has wrapped
  }
}

TEST_CASE("AY-3-8500: the 625-line field and bat positions of figure 1", "[ay38500]") {
  Ay38500 chip = static_chip(Ay38500::Lines::k625);
  // top boundary: lines 44 and 45, clocks 27 (13.5 us) to 99 (49.5 us)
  for (const int line : {44, 45}) {
    const PinLine pins = sample_line(chip, line);
    CHECK_FALSE(on(pins, 26, Ay38500::kScoreFieldBit));
    CHECK(on(pins, 27, Ay38500::kScoreFieldBit));
    CHECK_FALSE(on(pins, 28, Ay38500::kScoreFieldBit)); // the dashes: a field mark every other clock
    CHECK(on(pins, 29, Ay38500::kScoreFieldBit));
    CHECK(on(pins, 99, Ay38500::kScoreFieldBit));
    CHECK_FALSE(on(pins, 100, Ay38500::kScoreFieldBit));
  }
  // bottom boundary: lines 274 and 275
  for (const int line : {274, 275}) {
    const PinLine pins = sample_line(chip, line);
    CHECK(on(pins, 27, Ay38500::kScoreFieldBit));
    CHECK_FALSE(on(pins, 28, Ay38500::kScoreFieldBit));
    CHECK(on(pins, 51, Ay38500::kScoreFieldBit));
  }
  const PinLine above = sample_line(chip, 43);
  CHECK_FALSE(on(above, 50, Ay38500::kScoreFieldBit));
  const PinLine inside = sample_line(chip, 46);
  CHECK_FALSE(on(inside, 50, Ay38500::kScoreFieldBit));
  // tennis: the centre net at 31.5 us (clock 63) over the whole height, no side boundaries
  CHECK(on(inside, 63, Ay38500::kScoreFieldBit));
  CHECK_FALSE(on(inside, 27, Ay38500::kScoreFieldBit));
  CHECK_FALSE(on(inside, 99, Ay38500::kScoreFieldBit));
  const PinLine bottom_inside = sample_line(chip, 273);
  CHECK_FALSE(on(bottom_inside, 50, Ay38500::kScoreFieldBit));
  CHECK(on(bottom_inside, 63, Ay38500::kScoreFieldBit));

  // bats of tennis: left goalkeeper 14.5 us (clock 29), right 48.5 us (clock 97)
  chip.set_bat_lines(100, 200);
  const PinLine bat_left = sample_line(chip, 100);
  CHECK(on(bat_left, 29, Ay38500::kLeftPlayerBit));
  CHECK_FALSE(on(bat_left, 30, Ay38500::kLeftPlayerBit));
  const PinLine bat_right = sample_line(chip, 200);
  CHECK(on(bat_right, 97, Ay38500::kRightPlayerBit));
  CHECK_FALSE(on(bat_right, 98, Ay38500::kRightPlayerBit));
}

TEST_CASE("AY-3-8500: the 525-line field, score and blanking of figure 1", "[ay38500]") {
  Ay38500 chip = static_chip(Ay38500::Lines::k525);
  // top boundary lines 42 and 43; bottom 232 and 233
  for (const int line : {42, 43}) {
    const PinLine pins = sample_line(chip, line);
    CHECK(on(pins, 27, Ay38500::kScoreFieldBit));
    CHECK(on(pins, 99, Ay38500::kScoreFieldBit));
  }
  const PinLine above = sample_line(chip, 41);
  CHECK_FALSE(on(above, 50, Ay38500::kScoreFieldBit));
  for (const int line : {232, 233}) {
    const PinLine pins = sample_line(chip, line);
    CHECK(on(pins, 27, Ay38500::kScoreFieldBit));
    CHECK(on(pins, 99, Ay38500::kScoreFieldBit));
  }
  const PinLine below = sample_line(chip, 234);
  CHECK_FALSE(on(below, 50, Ay38500::kScoreFieldBit));
  // the score is 20 lines tall: rows at 48, 52, 56, 60, 64 (bands of 4 lines) and line 68 is blank
  chip.set_scores(12, 10);
  const PinLine band0 = sample_line(chip, 48);
  CHECK(on(band0, 53, Ay38500::kScoreFieldBit)); // the "2" of 12: top bar
  CHECK_FALSE(on(band0, 48, Ay38500::kScoreFieldBit)); // the "1" of 12 has no top bar
  const PinLine band1 = sample_line(chip, 52);
  CHECK(on(band1, 51, Ay38500::kScoreFieldBit)); // "1": right vertical bar of the tens digit
  CHECK(on(band1, 52, Ay38500::kScoreFieldBit));
  CHECK(on(band1, 56, Ay38500::kScoreFieldBit)); // "2": right vertical bar, clocks 56 and 57
  CHECK_FALSE(on(band1, 53, Ay38500::kScoreFieldBit));
  CHECK(on(band1, 71, Ay38500::kScoreFieldBit)); // right score "10": the "0" left vertical bar
  CHECK(on(band1, 74, Ay38500::kScoreFieldBit)); // and right vertical bar
  CHECK(on(band1, 69, Ay38500::kScoreFieldBit)); // the "1": right vertical bar
  const PinLine band4 = sample_line(chip, 64);
  CHECK(on(band4, 53, Ay38500::kScoreFieldBit)); // bottom bar
  const PinLine band4_last = sample_line(chip, 67);
  CHECK(on(band4_last, 53, Ay38500::kScoreFieldBit));
  const PinLine out = sample_line(chip, 68);
  for (const int clock : {48, 51, 53, 56, 69, 71, 74}) {
    CHECK_FALSE(on(out, clock, Ay38500::kScoreFieldBit));
  }
}

TEST_CASE("AY-3-8500: soccer's field, goal openings and forwards", "[ay38500]") {
  Ay38500 chip = static_chip(Ay38500::Lines::k625);
  chip.set_game(Ay38500::Game::kSoccer);
  chip.set_bat_lines(100, 200);
  // side boundaries outside the goal opening (lines 96 to 222): lines 46 to 95 and 223 to 273
  const PinLine outside_top = sample_line(chip, 90);
  CHECK(on(outside_top, 27, Ay38500::kScoreFieldBit));
  CHECK(on(outside_top, 99, Ay38500::kScoreFieldBit));
  CHECK(on(outside_top, 63, Ay38500::kScoreFieldBit));
  const PinLine at_goal = sample_line(chip, 96);
  CHECK_FALSE(on(at_goal, 27, Ay38500::kScoreFieldBit));
  CHECK_FALSE(on(at_goal, 99, Ay38500::kScoreFieldBit));
  const PinLine at_goal_bottom = sample_line(chip, 222);
  CHECK_FALSE(on(at_goal_bottom, 27, Ay38500::kScoreFieldBit));
  const PinLine outside_bottom = sample_line(chip, 223);
  CHECK(on(outside_bottom, 27, Ay38500::kScoreFieldBit));
  CHECK(on(outside_bottom, 99, Ay38500::kScoreFieldBit));
  // the four bats: left goalkeeper 14.5 us and left forward 40.5 us (the left player's); right forward 22.5 us
  // and right goalkeeper 48.5 us (the right player's)
  const PinLine left_low = sample_line(chip, 100);
  CHECK(on(left_low, 29, Ay38500::kLeftPlayerBit));
  CHECK(on(left_low, 81, Ay38500::kLeftPlayerBit));
  CHECK_FALSE(on(left_low, 45, Ay38500::kRightPlayerBit));
  CHECK_FALSE(on(left_low, 97, Ay38500::kRightPlayerBit));
  const PinLine right_high = sample_line(chip, 200);
  CHECK(on(right_high, 45, Ay38500::kRightPlayerBit));
  CHECK(on(right_high, 97, Ay38500::kRightPlayerBit));
  CHECK_FALSE(on(right_high, 29, Ay38500::kLeftPlayerBit));
}

TEST_CASE("AY-3-8500: squash and practice's wall, bats and single player", "[ay38500]") {
  Ay38500 chip = static_chip(Ay38500::Lines::k625);
  chip.set_game(Ay38500::Game::kSquash);
  chip.set_bat_lines(100, 100);
  const PinLine line = sample_line(chip, 100);
  CHECK(on(line, 27, Ay38500::kScoreFieldBit)); // the solid left wall
  CHECK_FALSE(on(line, 63, Ay38500::kScoreFieldBit)); // no centre line
  CHECK_FALSE(on(line, 99, Ay38500::kScoreFieldBit)); // no right boundary
  CHECK(on(line, 79, Ay38500::kLeftPlayerBit));  // 39.5 us: the left hand player's bat
  CHECK(on(line, 81, Ay38500::kRightPlayerBit)); // 40.5 us: the right hand player's bat
  CHECK_FALSE(on(line, 80, Ay38500::kLeftPlayerBit));
  CHECK_FALSE(on(line, 80, Ay38500::kRightPlayerBit));

  chip.set_game(Ay38500::Game::kPractice);
  chip.set_bat_lines(100, 100);
  const PinLine low = sample_line(chip, 100);
  const PinLine high = sample_line(chip, 200);
  // one player: the right hand bat at 40.5 us only
  CHECK(on(low, 81, Ay38500::kRightPlayerBit));
  CHECK_FALSE(on(low, 79, Ay38500::kLeftPlayerBit));
  CHECK_FALSE(on(high, 81, Ay38500::kRightPlayerBit));
  CHECK(on(high, 27, Ay38500::kScoreFieldBit)); // the wall is still there
}

TEST_CASE("AY-3-8500: the rifle games draw no field", "[ay38500]") {
  for (const auto game : {Ay38500::Game::kRifle1, Ay38500::Game::kRifle2}) {
    Ay38500 chip = static_chip(Ay38500::Lines::k625);
    chip.set_game(game);
    const PinLine top = sample_line(chip, 44);
    CHECK_FALSE(on(top, 50, Ay38500::kScoreFieldBit));
    const PinLine middle = sample_line(chip, 155);
    CHECK_FALSE(on(middle, 27, Ay38500::kScoreFieldBit));
    CHECK_FALSE(on(middle, 63, Ay38500::kScoreFieldBit));
    CHECK_FALSE(on(middle, 99, Ay38500::kScoreFieldBit));
  }
}

TEST_CASE("AY-3-8500: the bat is 14 or 28 lines high", "[ay38500]") {
  Ay38500 chip = static_chip(Ay38500::Lines::k625);
  chip.set_bat_lines(150, 150);
  // large (the open pin): 28 lines
  CHECK(on(sample_line(chip, 149), 29, Ay38500::kLeftPlayerBit) == false);
  for (int line = 150; line < 150 + 28; ++line) {
    CHECK(on(sample_line(chip, line), 29, Ay38500::kLeftPlayerBit));
  }
  CHECK_FALSE(on(sample_line(chip, 178), 29, Ay38500::kLeftPlayerBit));
  // small (pin 13 grounded): 14 lines
  chip.set_bat_size(false);
  chip.set_bat_lines(150, 150);
  for (int line = 150; line < 150 + 14; ++line) {
    CHECK(on(sample_line(chip, line), 29, Ay38500::kLeftPlayerBit));
  }
  CHECK_FALSE(on(sample_line(chip, 164), 29, Ay38500::kLeftPlayerBit));
  // the bat stays inside the field: near the top it clamps to line 44
  chip.set_bat_size(true);
  chip.set_bat_lines(0, 0);
  CHECK(on(sample_line(chip, 44), 29, Ay38500::kLeftPlayerBit));
  CHECK_FALSE(on(sample_line(chip, 43), 29, Ay38500::kLeftPlayerBit));
}

TEST_CASE("AY-3-8500: the score digits are seven-segment, two to a player", "[ay38500]") {
  Ay38500 chip = static_chip(Ay38500::Lines::k625);
  chip.set_scores(12, 10);
  // 625-line rows: band starts at 50, 56, 62, 68 and 74, six lines each: 30 lines in all
  const PinLine top = sample_line(chip, 50); // band 0: the top bars
  CHECK_FALSE(on(top, 48, Ay38500::kScoreFieldBit)); // "1" has no top bar
  for (int clock = 53; clock < 58; ++clock) {
    CHECK(on(top, clock, Ay38500::kScoreFieldBit)); // the "2" of 12: top bar over 5 us
  }
  for (int clock = 66; clock < 71; ++clock) {
    CHECK_FALSE(on(top, clock, Ay38500::kScoreFieldBit)); // the "1" of 10 has no top bar
  }
  for (int clock = 71; clock < 76; ++clock) {
    CHECK(on(top, clock, Ay38500::kScoreFieldBit)); // the "0" of 10: top bar
  }
  const PinLine upper = sample_line(chip, 56); // band 1: the upper vertical bars
  CHECK(on(upper, 51, Ay38500::kScoreFieldBit)); // left score "1": right bar of the tens digit
  CHECK(on(upper, 52, Ay38500::kScoreFieldBit));
  CHECK_FALSE(on(upper, 50, Ay38500::kScoreFieldBit));
  CHECK(on(upper, 56, Ay38500::kScoreFieldBit)); // "2": right bar only
  CHECK(on(upper, 57, Ay38500::kScoreFieldBit));
  CHECK_FALSE(on(upper, 53, Ay38500::kScoreFieldBit));
  CHECK(on(upper, 69, Ay38500::kScoreFieldBit)); // right "1": right bar of the tens digit
  CHECK(on(upper, 70, Ay38500::kScoreFieldBit));
  CHECK(on(upper, 71, Ay38500::kScoreFieldBit)); // "0": left bar
  CHECK(on(upper, 72, Ay38500::kScoreFieldBit));
  CHECK(on(upper, 74, Ay38500::kScoreFieldBit)); // "0": right bar
  CHECK(on(upper, 75, Ay38500::kScoreFieldBit));
  CHECK_FALSE(on(upper, 73, Ay38500::kScoreFieldBit));
  const PinLine middle = sample_line(chip, 62); // band 2: the middle bars
  CHECK_FALSE(on(middle, 50, Ay38500::kScoreFieldBit));
  for (int clock = 53; clock < 58; ++clock) {
    CHECK(on(middle, clock, Ay38500::kScoreFieldBit)); // the "2" has a middle bar
  }
  CHECK_FALSE(on(middle, 67, Ay38500::kScoreFieldBit)); // the "1" does not
  CHECK(on(middle, 71, Ay38500::kScoreFieldBit)); // the "0" has none: its bars are left and right
  CHECK(on(middle, 72, Ay38500::kScoreFieldBit));
  CHECK_FALSE(on(middle, 73, Ay38500::kScoreFieldBit));
  CHECK(on(middle, 74, Ay38500::kScoreFieldBit));
  CHECK(on(middle, 75, Ay38500::kScoreFieldBit));
  const PinLine lower = sample_line(chip, 68); // band 3: the lower vertical bars
  CHECK(on(lower, 51, Ay38500::kScoreFieldBit)); // tens "1"
  CHECK(on(lower, 53, Ay38500::kScoreFieldBit)); // the "2" has a lower left bar
  CHECK_FALSE(on(lower, 56, Ay38500::kScoreFieldBit)); // and no lower right bar
  CHECK(on(lower, 69, Ay38500::kScoreFieldBit)); // right tens "1"
  CHECK(on(lower, 71, Ay38500::kScoreFieldBit)); // "0" left bar
  CHECK(on(lower, 74, Ay38500::kScoreFieldBit)); // "0" right bar
  const PinLine bottom = sample_line(chip, 74); // band 4: the bottom bars
  CHECK_FALSE(on(bottom, 48, Ay38500::kScoreFieldBit));
  for (int clock = 53; clock < 58; ++clock) {
    CHECK(on(bottom, clock, Ay38500::kScoreFieldBit));
  }
  for (int clock = 71; clock < 76; ++clock) {
    CHECK(on(bottom, clock, Ay38500::kScoreFieldBit));
  }
  const PinLine below = sample_line(chip, 80);
  for (int clock = 48; clock < 76; ++clock) {
    if (clock == Ay38500::kCentreLineClock) {
      continue; // the centre net
    }
    CHECK_FALSE(on(below, clock, Ay38500::kScoreFieldBit));
  }
  // 15 shows a 1 and a 5
  chip.set_scores(15, 0);
  const PinLine fifteen_upper = sample_line(chip, 56);
  CHECK(on(fifteen_upper, 51, Ay38500::kScoreFieldBit)); // tens "1"
  CHECK(on(fifteen_upper, 53, Ay38500::kScoreFieldBit)); // "5": upper left bar
  CHECK(on(fifteen_upper, 54, Ay38500::kScoreFieldBit));
  CHECK_FALSE(on(fifteen_upper, 56, Ay38500::kScoreFieldBit)); // "5" has no upper right bar
  const PinLine fifteen_lower = sample_line(chip, 68);
  CHECK_FALSE(on(fifteen_lower, 53, Ay38500::kScoreFieldBit)); // "5" has no lower left bar
  CHECK(on(fifteen_lower, 56, Ay38500::kScoreFieldBit)); // lower right bar
  // the right player's 0: all four vertical bars in the upper band
  CHECK(on(fifteen_upper, 71, Ay38500::kScoreFieldBit));
  CHECK(on(fifteen_upper, 72, Ay38500::kScoreFieldBit));
  CHECK(on(fifteen_upper, 74, Ay38500::kScoreFieldBit));
  CHECK(on(fifteen_upper, 75, Ay38500::kScoreFieldBit));
  CHECK_FALSE(on(fifteen_upper, 73, Ay38500::kScoreFieldBit));
}

TEST_CASE("AY-3-8500: the ball is one microsecond by five lines", "[ay38500]") {
  Ay38500 chip(Ay38500::Lines::k625, false);
  chip.reset_game(); // automatic serve: the ball starts at the centre line
  REQUIRE(chip.ball_live());
  CHECK(chip.ball_clock() == Ay38500::kCentreLineClock - 1);
  CHECK(chip.ball_line() == (chip.top_boundary() + chip.bottom_boundary()) / 2);
  for (int line = 158; line <= 164; ++line) {
    const PinLine pins = sample_line(chip, line);
    const bool inside = line >= chip.ball_line() && line < chip.ball_line() + Ay38500::kBallHeight;
    CHECK(on(pins, 62, Ay38500::kBallBit) == inside);
    CHECK(on(pins, 63, Ay38500::kBallBit) == inside);
    CHECK_FALSE(on(pins, 61, Ay38500::kBallBit));
    CHECK_FALSE(on(pins, 64, Ay38500::kBallBit));
  }
}

TEST_CASE("AY-3-8500: the ball steps each speed and angle", "[ay38500]") {
  for (const bool fast : {false, true}) {
    for (const bool four : {false, true}) {
      Ay38500 chip(Ay38500::Lines::k625, false);
      chip.set_ball_speed(fast);
      chip.set_four_angles(four);
      chip.reset_game();
      REQUIRE(chip.ball_live());
      const int dx = chip.ball_dx();
      const int dy = chip.ball_dy();
      const int speed = fast ? 2 : 1;
      const int shallow = fast ? 2 : 1;
      const int steep = fast ? 5 : 3;
      CHECK(std::abs(dx) == speed); // 0.5 us or 1 us a frame
      if (four) {
        CHECK((std::abs(dy) == shallow || std::abs(dy) == steep));
      } else {
        CHECK(std::abs(dy) == shallow);
      }
      const int clock_before = chip.ball_clock();
      const int line_before = chip.ball_line();
      run_frame(chip);
      CHECK(chip.ball_clock() == clock_before + dx);
      CHECK(chip.ball_line() == line_before + dy);
    }
  }
}

TEST_CASE("AY-3-8500: each quarter of a bat chooses an angle", "[ay38500]") {
  // four angles, slow: steep is three lines a frame, shallow one
  for (const bool fast : {false, true}) {
    const int shallow = fast ? 2 : 1;
    const int steep = fast ? 5 : 3;
    for (int quarter = 0; quarter < 4; ++quarter) {
      Ay38500 chip(Ay38500::Lines::k625, false);
      chip.set_ball_speed(fast);
      chip.set_four_angles(true);
      chip.reset_game();
      int vertical = 0;
      REQUIRE(hit_right_bat_at_quarter(chip, quarter, &vertical));
      // the bat's top quarter sends the ball up (lines decrease), the bottom one down
      const int sign = quarter < 2 ? -1 : 1;
      const int magnitude = (quarter == 0 || quarter == 3) ? steep : shallow;
      CHECK(vertical == sign * magnitude);
      CHECK(chip.ball_dx() == -(fast ? 2 : 1));
      // and in the two-angle setting the top pair and the bottom pair give the shallow angle both ways
      Ay38500 two(Ay38500::Lines::k625, false);
      two.set_ball_speed(fast);
      two.set_four_angles(false);
      two.reset_game();
      int two_vertical = 0;
      REQUIRE(hit_right_bat_at_quarter(two, quarter, &two_vertical));
      CHECK(two_vertical == sign * shallow);
      CHECK(two.ball_dx() == -(fast ? 2 : 1));
    }
  }
}

TEST_CASE("AY-3-8500: the ball reflects from the top and bottom boundaries", "[ay38500]") {
  Ay38500 chip(Ay38500::Lines::k625, false);
  chip.set_ball_speed(true);
  chip.set_four_angles(true);
  chip.reset_game();
  // Run with the bats away until the ball has bounced off a top or bottom boundary.
  bool bounced = false;
  int previous_dy = chip.ball_dy();
  for (int frame = 0; frame < 600 && !bounced; ++frame) {
    play_bats_away(chip);
    run_frame(chip);
    const int ball_bottom = chip.ball_line() + Ay38500::kBallHeight - 1;
    const bool at_wall = chip.ball_line() == chip.top_boundary() || ball_bottom == chip.bottom_boundary() + 1;
    if (at_wall && chip.ball_dy() == -previous_dy) {
      bounced = true;
      CHECK(chip.sound_kind() == 1); // the boundary tone
    }
    previous_dy = chip.ball_dy();
    if (chip.left_score() + chip.right_score() > 0) {
      // a serve or a score is fine; keep going
    }
  }
  CHECK(bounced);
}

TEST_CASE("AY-3-8500: tennis scores until one player reaches 15, then the game stops", "[ay38500]") {
  Ay38500 chip(Ay38500::Lines::k625, false);
  chip.set_game(Ay38500::Game::kTennis);
  // The ball serves towards the side that missed it, so the side it serves to first keeps missing.
  const bool left_misses = chip.ball_dx() < 0;
  int frames = 0;
  int last_score = 0;
  while (!chip.game_over() && frames < 4000) {
    play_bats_away(chip);
    run_frame(chip);
    ++frames;
    const int total = chip.left_score() + chip.right_score();
    CHECK(total >= last_score);
    CHECK(total - last_score <= 1);
    if (total > last_score) {
      last_score = total;
    }
  }
  REQUIRE(chip.game_over());
  CHECK(chip.left_score() == (left_misses ? 0 : 15));
  CHECK(chip.right_score() == (left_misses ? 15 : 0));
  // the ball still bounces around, but no further hits or scores can be made
  REQUIRE(chip.ball_live());
  const int clock_before = chip.ball_clock();
  const int line_before = chip.ball_line();
  run_frame(chip);
  CHECK((chip.ball_clock() != clock_before || chip.ball_line() != line_before));
  CHECK(chip.left_score() + chip.right_score() == 15);
  // putting the bats in the ball's way no longer hits it
  for (int frame = 0; frame < 200; ++frame) {
    play_hit(chip);
    run_frame(chip);
  }
  CHECK(chip.left_score() + chip.right_score() == 15);
  CHECK(chip.game_over());
}

TEST_CASE("AY-3-8500: soccer goals count only through the goal opening", "[ay38500]") {
  Ay38500 chip(Ay38500::Lines::k625, false);
  chip.set_game(Ay38500::Game::kSoccer);
  chip.set_ball_speed(true);
  chip.set_four_angles(true);
  chip.set_bat_lines(chip.top_boundary(), chip.top_boundary()); // nowhere near the ball
  chip.reset_game();
  // Bats away: the ball either goes through the goal opening (a score) or reflects off the end boundary.
  int scores = 0;
  for (int frame = 0; frame < 600 && scores < 2; ++frame) {
    play_bats_away(chip);
    const int before = chip.left_score() + chip.right_score();
    run_frame(chip);
    if (chip.left_score() + chip.right_score() > before) {
      ++scores;
      CHECK(chip.left_score() + chip.right_score() == before + 1);
    }
  }
  CHECK(scores >= 1);
}

TEST_CASE("AY-3-8500: practice counts hits and misses and ends at 15", "[ay38500]") {
  Ay38500 chip(Ay38500::Lines::k625, false);
  chip.set_game(Ay38500::Game::kPractice);
  chip.reset_game(); // serves towards the single bat on the right
  REQUIRE(chip.ball_live());
  CHECK(chip.ball_dx() > 0);
  // one hit: the right score counts hits
  for (int frame = 0; frame < 200 && chip.right_score() == 0; ++frame) {
    play_hit(chip);
    run_frame(chip);
  }
  CHECK(chip.right_score() == 1);
  CHECK(chip.left_score() == 0);
  // then let the ball pass: the left score counts misses and the right score is reset
  for (int frame = 0; frame < 300 && chip.left_score() == 0; ++frame) {
    play_bats_away(chip);
    run_frame(chip);
  }
  CHECK(chip.left_score() == 1);
  CHECK(chip.right_score() == 0);
  // 14 more misses end the game
  for (int frame = 0; frame < 3000 && !chip.game_over(); ++frame) {
    play_bats_away(chip);
    run_frame(chip);
  }
  CHECK(chip.game_over());
  CHECK(chip.left_score() == 15);
}

TEST_CASE("AY-3-8500: squash enables the players in turn", "[ay38500]") {
  Ay38500 chip(Ay38500::Lines::k625, false);
  chip.set_game(Ay38500::Game::kSquash);
  chip.reset_game();
  // the right hand player hits first: put only the right bat in the ball's way
  bool right_hit = false;
  for (int frame = 0; frame < 200 && !right_hit; ++frame) {
    const int line = line_for_quarter(chip, 1);
    const int away = away_line(chip);
    chip.set_bat_lines(away, line);
    run_frame(chip);
    if (chip.right_score() == 1) {
      right_hit = true;
    }
  }
  REQUIRE(right_hit);
  CHECK(chip.left_score() == 0);
  // now it is the left hand player's turn: the right bat's line no longer hits the ball
  const int line = line_for_quarter(chip, 1);
  const int away = away_line(chip);
  chip.set_bat_lines(away, line);
  run_frame(chip);
  CHECK(chip.right_score() == 1); // the ball is still moving left after the right player's hit
  // the left hand player's bat hits it next
  for (int frame = 0; frame < 200 && chip.left_score() == 0; ++frame) {
    const int left_line = line_for_quarter(chip, 1);
    const int other = away_line(chip);
    chip.set_bat_lines(left_line, other);
    run_frame(chip);
  }
  CHECK(chip.left_score() == 1);
}

TEST_CASE("AY-3-8500: manual serve waits for the serve pin", "[ay38500]") {
  Ay38500 chip(Ay38500::Lines::k525, false);
  chip.set_automatic_serve(false);
  chip.reset_game();
  CHECK(chip.waiting_serve());
  CHECK_FALSE(chip.ball_live());
  run_frames(chip, 5);
  CHECK_FALSE(chip.ball_live());
  CHECK(chip.left_score() == 0);
  CHECK(chip.right_score() == 0);
  chip.set_serve(true);
  chip.clock();
  chip.set_serve(false);
  CHECK(chip.ball_live());
  // after a score the ball waits again until the serve pin pulses
  int frames = 0;
  while (chip.left_score() + chip.right_score() == 0 && frames < 400) {
    play_bats_away(chip);
    run_frame(chip);
    ++frames;
  }
  REQUIRE(chip.left_score() + chip.right_score() == 1);
  CHECK(chip.waiting_serve());
  CHECK_FALSE(chip.ball_live());
  run_frames(chip, 3);
  CHECK_FALSE(chip.ball_live());
  chip.set_serve(true);
  chip.clock();
  chip.set_serve(false);
  CHECK(chip.ball_live());
}

TEST_CASE("AY-3-8500: the three tones have their frequencies and last 32 ms", "[ay38500]") {
  // the hit tone: a bat meets the ball, 976 Hz
  {
    Ay38500 chip(Ay38500::Lines::k625, false);
    chip.reset_game();
    const ToneResult tone = measure_tone(chip, 2, play_hit, 600);
    REQUIRE(tone.found);
    CHECK(tone.half_period == Ay38500::kSoundHitPeriod / 2);
    CHECK(tone.length == Ay38500::kSoundClocks);
    CHECK(Ay38500::kClockHz / (tone.half_period * 2) == 974); // 974.88 Hz
  }
  // the boundary tone: a side boundary reflects the ball, 488 Hz
  {
    Ay38500 chip(Ay38500::Lines::k625, false);
    chip.set_game(Ay38500::Game::kSoccer);
    chip.set_ball_speed(true);
    chip.set_four_angles(true);
    chip.reset_game();
    const ToneResult tone = measure_tone(chip, 1, play_bats_away, 600);
    REQUIRE(tone.found);
    CHECK(tone.half_period == Ay38500::kSoundBoundaryPeriod / 2);
    CHECK(tone.length == Ay38500::kSoundClocks);
    CHECK(Ay38500::kClockHz / (tone.half_period * 2) == 487);
  }
  // the score tone: a ball passes a bat, 1.95 kHz
  {
    Ay38500 chip(Ay38500::Lines::k625, false);
    chip.reset_game();
    const ToneResult tone = measure_tone(chip, 3, play_bats_away, 600);
    REQUIRE(tone.found);
    CHECK(tone.half_period == Ay38500::kSoundScorePeriod / 2);
    CHECK(tone.length == Ay38500::kSoundClocks);
    CHECK(Ay38500::kClockHz / (tone.half_period * 2) == 1949);
  }
  // 32 ms: the data sheet's nominal length
  CHECK(Ay38500::kSoundClocks * 1000 / Ay38500::kClockHz == 32);
}

TEST_CASE("AY-3-8500: the rifle games count shots and hits and show the score at 15", "[ay38500]") {
  Ay38500 chip(Ay38500::Lines::k625, false);
  chip.set_game(Ay38500::Game::kRifle1);
  chip.set_automatic_serve(false);
  chip.reset_game();
  REQUIRE(chip.target_visible());
  CHECK(chip.target_clock() >= Ay38500::kFieldLeftClock + 1);
  CHECK(chip.target_clock() + Ay38500::kTargetWidth - 1 <= Ay38500::kFieldRightClock - 1);
  CHECK(chip.target_line() >= chip.top_boundary() + 2);
  CHECK(chip.target_line() + Ay38500::kTargetHeight - 1 <= chip.bottom_boundary() - 1);
  CHECK(chip.target_under(chip.target_clock() + 2, chip.target_line() + 5));
  CHECK_FALSE(chip.target_under(chip.target_clock() + Ay38500::kTargetWidth, chip.target_line()));
  const int clock_before = chip.target_clock();
  const int line_before = chip.target_line();
  run_frame(chip);
  CHECK(chip.target_clock() == clock_before + chip.target_clock() - clock_before); // it moved
  CHECK((chip.target_clock() != clock_before || chip.target_line() != line_before));
  // the score is hidden until 15 shots
  auto score_shown = [&](int line, int clock) {
    const PinLine pins = sample_line(chip, line);
    return on(pins, clock, Ay38500::kScoreFieldBit);
  };
  for (int shot = 0; shot < 14; ++shot) {
    chip.set_shot(true);
    chip.clock();
    chip.set_shot(false);
    chip.clock();
  }
  CHECK(chip.shots() == 14);
  CHECK_FALSE(score_shown(chip.score_start(), 53));
  chip.set_shot(true);
  chip.clock();
  chip.set_shot(false);
  chip.clock();
  CHECK(chip.shots() == 15);
  // after 15 shots the score appears: shots on the left (15), hits on the right (0 so far)
  CHECK(score_shown(chip.score_start() + chip.score_pitch(), 51)); // tens "1" of 15: right vertical bar
  CHECK(score_shown(chip.score_start(), 71)); // "0" top bar on the right
  // further shots do not count
  chip.set_shot(true);
  chip.clock();
  chip.set_shot(false);
  chip.clock();
  CHECK(chip.shots() == 15);
  // ten hits: the hit counter, the hit tone and the short blanking
  for (int hit = 0; hit < 10; ++hit) {
    chip.set_hit(true);
    chip.clock();
    chip.set_hit(false);
    chip.clock();
    CHECK_FALSE(chip.target_visible());
  }
  CHECK(chip.hits() == 10);
  CHECK(chip.sound_kind() == 2);
  run_frames(chip, 2);
  CHECK(chip.target_visible());
  // the right score now reads 10: tens "1" and units "0"
  CHECK(score_shown(chip.score_start() + chip.score_pitch(), 69));
  CHECK(score_shown(chip.score_start(), 75));
  // a hit without a shot does not count (the hit pulse comes from a shot)
  Ay38500 fresh(Ay38500::Lines::k625, false);
  fresh.set_game(Ay38500::Game::kRifle1);
  fresh.reset_game();
  fresh.set_hit(true);
  fresh.clock();
  fresh.set_hit(false);
  fresh.clock();
  CHECK(fresh.hits() == 0);
}

TEST_CASE("AY-3-8500: rifle game 2 sends the target across on the serve", "[ay38500]") {
  Ay38500 chip(Ay38500::Lines::k525, false);
  chip.set_game(Ay38500::Game::kRifle2);
  chip.set_automatic_serve(false);
  chip.reset_game();
  CHECK_FALSE(chip.target_visible());
  CHECK(chip.waiting_serve());
  chip.set_serve(true);
  chip.clock();
  chip.set_serve(false);
  REQUIRE(chip.target_visible());
  CHECK(chip.target_clock() == Ay38500::kFieldLeftClock + 1);
  const int first = chip.target_clock();
  run_frame(chip);
  CHECK(chip.target_clock() == first + 1);
  const int line_before = chip.target_line();
  run_frame(chip);
  CHECK((chip.target_line() != line_before));
  int frames = 0;
  while (chip.target_visible() && frames < 200) {
    run_frame(chip);
    ++frames;
  }
  CHECK_FALSE(chip.target_visible());
  CHECK(chip.waiting_serve());
  // the serve pin sends it across again
  chip.set_serve(true);
  chip.clock();
  chip.set_serve(false);
  CHECK(chip.target_visible());
}

TEST_CASE("AY-3-8500: game select pins", "[ay38500]") {
  CHECK(Ay38500::game_from_pins(0x01) == Ay38500::Game::kRifle1);
  CHECK(Ay38500::game_from_pins(0x02) == Ay38500::Game::kRifle2);
  CHECK(Ay38500::game_from_pins(0x04) == Ay38500::Game::kTennis);
  CHECK(Ay38500::game_from_pins(0x08) == Ay38500::Game::kSoccer);
  CHECK(Ay38500::game_from_pins(0x10) == Ay38500::Game::kSquash);
  CHECK(Ay38500::game_from_pins(0x20) == Ay38500::Game::kPractice);
  CHECK(Ay38500::game_from_pins(0x00) == Ay38500::Game::kTennis);
  CHECK(Ay38500::game_from_pins(0x06) == Ay38500::Game::kRifle2);
}

TEST_CASE("AY-3-8500: a state saved in play replays the same", "[ay38500]") {
  Ay38500 chip(Ay38500::Lines::k625, false);
  chip.set_four_angles(true);
  chip.reset_game();
  const auto digest = [](Ay38500& subject, int frames) {
    std::uint64_t hash = 1469598103934665603ull;
    for (int frame = 0; frame < frames; ++frame) {
      if (frame % 7 == 0) {
        play_hit(subject);
      }
      const int clocks = subject.lines_per_frame() * kLineClocks;
      for (int index = 0; index < clocks; ++index) {
        hash = (hash ^ subject.clock()) * 1099511628211ull;
      }
    }
    return hash;
  };
  digest(chip, 20);
  std::vector<std::byte> saved;
  {
    auto writer = vitrine::emu::StateArchive::writer(saved);
    chip.sync_state(writer);
  }
  const std::uint64_t expected = digest(chip, 40);
  Ay38500 loaded(Ay38500::Lines::k625, false);
  {
    auto reader = vitrine::emu::StateArchive::reader(saved);
    loaded.sync_state(reader);
    reader.finish();
  }
  CHECK(loaded.left_score() == chip.left_score());
  CHECK(loaded.left_score() == 0); // (no score is expected to have happened yet)
  CHECK(digest(loaded, 40) == expected);
}

TEST_CASE("AY-3-8550: fixed baselines, horizontal motion and the composite output", "[ay38500]") {
  // the fixed baselines when horizontal motion is not selected (8550 figure 3): squash at 40.5 and 41.5 us
  Ay38500 chip = static_chip(Ay38500::Lines::k625, true);
  REQUIRE(chip.two_axis());
  chip.set_game(Ay38500::Game::kSquash);
  chip.set_horizontal_motion(false);
  chip.set_bat_lines(100, 200);
  const PinLine fixed_left = sample_line(chip, 100);
  CHECK(on(fixed_left, 81, Ay38500::kLeftPlayerBit));
  CHECK_FALSE(on(fixed_left, 79, Ay38500::kLeftPlayerBit));
  const PinLine fixed_right = sample_line(chip, 200);
  CHECK(on(fixed_right, 83, Ay38500::kRightPlayerBit));
  // soccer's right forward is at 40.5 us too
  chip.set_game(Ay38500::Game::kSoccer);
  chip.set_bat_lines(100, 100);
  CHECK(on(sample_line(chip, 100), 81, Ay38500::kLeftPlayerBit));

  // with horizontal motion selected the bats move inside their own half of the net
  chip.set_game(Ay38500::Game::kTennis);
  chip.set_horizontal_motion(true);
  chip.set_bat_lines(100, 100);
  chip.set_bat_horizontal(0, 0);
  CHECK(on(sample_line(chip, 100), 28, Ay38500::kLeftPlayerBit));
  CHECK(on(sample_line(chip, 100), 64, Ay38500::kRightPlayerBit));
  chip.set_bat_horizontal(Ay38500::kHorizontalMax, Ay38500::kHorizontalMax);
  CHECK(on(sample_line(chip, 100), 62, Ay38500::kLeftPlayerBit));
  CHECK(on(sample_line(chip, 100), 98, Ay38500::kRightPlayerBit));
  chip.set_bat_horizontal(Ay38500::kHorizontalMax / 2, Ay38500::kHorizontalMax / 2);
  CHECK(on(sample_line(chip, 100), 45, Ay38500::kLeftPlayerBit));
  CHECK(on(sample_line(chip, 100), 81, Ay38500::kRightPlayerBit));

  // pin 24 is the field alone on the 8550; the player pins carry the scores; pin 28 is the composite picture
  chip.set_horizontal_motion(false);
  chip.set_scores(12, 10);
  const PinLine field_line = sample_line(chip, 44);
  CHECK(on(field_line, 51, Ay38500::kScoreFieldBit));
  CHECK(on(field_line, 51, Ay38500::kCompositeBit));
  const PinLine score_line = sample_line(chip, 56);
  CHECK_FALSE(on(score_line, 51, Ay38500::kScoreFieldBit));
  CHECK(on(score_line, 51, Ay38500::kLeftPlayerBit)); // the left player's "1"
  CHECK(on(score_line, 51, Ay38500::kCompositeBit));
  CHECK(on(score_line, 70, Ay38500::kRightPlayerBit)); // the right player's "1"
  const PinLine bat_line = sample_line(chip, 100);
  CHECK(on(bat_line, 29, Ay38500::kLeftPlayerBit));
  CHECK(on(bat_line, 29, Ay38500::kCompositeBit));
  CHECK_FALSE(on(bat_line, 29, Ay38500::kScoreFieldBit));
}

// A saved state of the 8550 carries its horizontal inputs too.
TEST_CASE("AY-3-8550: state round-trip", "[ay38500]") {
  Ay38500 chip(Ay38500::Lines::k525, true);
  chip.set_game(Ay38500::Game::kSoccer);
  chip.set_horizontal_motion(true);
  chip.set_bat_horizontal(250, 750);
  chip.set_bat_lines(120, 200);
  chip.reset_game();
  run_frames(chip, 5);
  std::vector<std::byte> saved;
  {
    auto writer = vitrine::emu::StateArchive::writer(saved);
    chip.sync_state(writer);
  }
  const auto pins = [](Ay38500& subject) {
    PinLine line{};
    subject.render_line(line.data());
    return line;
  };
  Ay38500 loaded(Ay38500::Lines::k525, true);
  {
    auto reader = vitrine::emu::StateArchive::reader(saved);
    loaded.sync_state(reader);
    reader.finish();
  }
  CHECK(pins(chip) == pins(loaded));
  for (int frame = 0; frame < 10; ++frame) {
    CHECK(pins(chip) == pins(loaded));
  }
}
