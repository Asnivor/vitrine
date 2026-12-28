// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/games/ay38500/ay38500.h"

#include <algorithm>
#include <array>

namespace vitrine::devices {

namespace {

// The seven-segment score digits' bits, in the order A (top), B (upper right), C (lower right), D (bottom),
// E (lower left), F (upper left), G (middle).
constexpr std::uint8_t kSegmentA = 0x01, kSegmentB = 0x02, kSegmentC = 0x04, kSegmentD = 0x08;
constexpr std::uint8_t kSegmentE = 0x10, kSegmentF = 0x20, kSegmentG = 0x40;
constexpr std::array<std::uint8_t, 10> kSegments = {
    kSegmentA | kSegmentB | kSegmentC | kSegmentD | kSegmentE | kSegmentF, // 0
    kSegmentB | kSegmentC,                                                 // 1
    kSegmentA | kSegmentB | kSegmentG | kSegmentE | kSegmentD,             // 2
    kSegmentA | kSegmentB | kSegmentG | kSegmentC | kSegmentD,             // 3
    kSegmentF | kSegmentG | kSegmentB | kSegmentC,                         // 4
    kSegmentA | kSegmentF | kSegmentG | kSegmentC | kSegmentD,             // 5
    kSegmentA | kSegmentF | kSegmentG | kSegmentE | kSegmentC | kSegmentD, // 6
    kSegmentA | kSegmentB | kSegmentC,                                     // 7
    kSegmentA | kSegmentB | kSegmentC | kSegmentD | kSegmentE | kSegmentF | kSegmentG, // 8
    kSegmentA | kSegmentB | kSegmentC | kSegmentD | kSegmentF | kSegmentG, // 9
};

constexpr int kLeftBatWidth = 2; // of a digit's five clocks: two, a gap of one, then two

} // namespace

Ay38500::Ay38500(Lines lines, bool two_axis) : lines_(lines), two_axis_(two_axis) {
  left_bat_line_ = (top_boundary() + bottom_boundary()) / 2;
  right_bat_line_ = left_bat_line_;
  power_on();
}

// ---- power and reset ----

void Ay38500::power_on() {
  line_ = 0;
  clock_ = 0;
  random_ = 0xACE1;
  sound_clocks_ = 0;
  sound_kind_ = static_cast<int>(Tone::kOff);
  sound_high_ = false;
  reset_game();
}

void Ay38500::reset_game() {
  left_score_ = 0;
  right_score_ = 0;
  shots_ = 0;
  hits_ = 0;
  game_over_ = false;
  target_blank_ = 0;
  sound_clocks_ = 0;
  sound_kind_ = static_cast<int>(Tone::kOff);
  sound_high_ = false;
  turn_ = Turn::kRight;
  ball_live_ = false;
  ball_dx_ = 0;
  ball_dy_ = 0;
  waiting_serve_ = true;
  if (game_ == Game::kRifle1) {
    reset_target();
    return;
  }
  if (game_ == Game::kRifle2) {
    target_live_ = false;
    if (automatic_serve_) {
      serve_target();
    }
    return;
  }
  // "the ball will serve arbitrarily to one side at one of the angles" (page 8); squash and practice always
  // serve towards the bats on the right.
  if (game_ == Game::kSquash || game_ == Game::kPractice) {
    serve_direction_ = 1;
  } else {
    serve_direction_ = random_bit() != 0 ? 1 : -1;
  }
  if (automatic_serve_) {
    launch_ball(serve_direction_);
  }
}

void Ay38500::set_game(Game game) {
  if (game != game_) {
    game_ = game;
    reset_game();
  }
}

Ay38500::Game Ay38500::game_from_pins(std::uint8_t grounded) {
  // Pins 18 to 23 are the games in order; with several grounded the lowest pin wins, and with none tennis (the
  // data sheet leaves both cases open: see README.md).
  for (int index = 0; index < 6; ++index) {
    if ((grounded & (1u << index)) != 0) {
      return static_cast<Game>(index);
    }
  }
  return Game::kTennis;
}

void Ay38500::set_bat_size(bool large) { bat_large_ = large; }
void Ay38500::set_ball_speed(bool fast) { ball_fast_ = fast; }
void Ay38500::set_four_angles(bool four) { four_angles_ = four; }
void Ay38500::set_automatic_serve(bool auto_serve) { automatic_serve_ = auto_serve; }
void Ay38500::set_serve(bool pressed) { serve_pressed_ = pressed; }
void Ay38500::set_reset(bool pressed) { reset_pressed_ = pressed; }
void Ay38500::set_shot(bool pressed) { shot_pressed_ = pressed; }
void Ay38500::set_hit(bool pressed) { hit_pressed_ = pressed; }
void Ay38500::set_horizontal_motion(bool enabled) { horizontal_motion_ = enabled; }

void Ay38500::set_bat_lines(int left, int right) {
  left_bat_line_ = left;
  right_bat_line_ = right;
}

void Ay38500::set_bat_horizontal(int left, int right) {
  left_horizontal_ = std::clamp(left, 0, kHorizontalMax);
  right_horizontal_ = std::clamp(right, 0, kHorizontalMax);
}

void Ay38500::set_scores(int left, int right) {
  left_score_ = std::clamp(left, 0, 15);
  right_score_ = std::clamp(right, 0, 15);
}

// ---- time ----

std::uint8_t Ay38500::clock() {
  process_edges();
  const std::uint8_t pins = pin_bits();
  advance();
  return pins;
}

void Ay38500::render_line(std::uint8_t* pins) {
  for (int index = 0; index < kClocksPerLine; ++index) {
    pins[index] = clock();
  }
}

void Ay38500::advance() {
  if (sound_clocks_ > 0) {
    --sound_clocks_;
    if (sound_clocks_ == 0) {
      sound_high_ = false;
      sound_kind_ = static_cast<int>(Tone::kOff);
    } else {
      ++sound_phase_;
      if (sound_phase_ >= sound_half_period_) {
        sound_phase_ = 0;
        sound_high_ = !sound_high_;
      }
    }
  }
  ++clock_;
  if (clock_ == kClocksPerLine) {
    clock_ = 0;
    ++line_;
    if (line_ == lines_per_frame()) {
      line_ = 0;
      end_of_frame();
    }
  }
}

void Ay38500::process_edges() {
  if (reset_pressed_ && !reset_was_) {
    reset_game();
  }
  reset_was_ = reset_pressed_;
  if (serve_pressed_ && !serve_was_) {
    if (waiting_serve_) {
      if (game_ == Game::kRifle2) {
        serve_target();
      } else if (game_ != Game::kRifle1) {
        launch_ball(serve_direction_);
      }
    }
  }
  serve_was_ = serve_pressed_;
  const bool rifle = game_ == Game::kRifle1 || game_ == Game::kRifle2;
  if (shot_pressed_ && !shot_was_) {
    if (rifle && shots_ < 15) {
      ++shots_;
    }
  }
  shot_was_ = shot_pressed_;
  if (hit_pressed_ && !hit_was_) {
    // The hit pin is the rifle circuit's own pulse after a shot: it counts only against a shot, up to 15.
    if (rifle && shots_ > 0 && hits_ < 15 && hits_ < shots_) {
      ++hits_;
      target_blank_ = kTargetBlankFrames;
      start_tone(Tone::kHit);
    }
  }
  hit_was_ = hit_pressed_;
}

void Ay38500::end_of_frame() {
  if (game_ == Game::kRifle1 || game_ == Game::kRifle2) {
    if (target_blank_ > 0) {
      --target_blank_;
    }
    step_target();
    return;
  }
  if (waiting_serve_) {
    if (automatic_serve_) {
      launch_ball(serve_direction_);
    }
    return;
  }
  step_ball();
}

// ---- the game rules ----

int Ay38500::random_bit() {
  // A 16-bit Galois linear feedback shift register; the data sheet calls the serve and the target's bounces
  // arbitrary or random and gives no generator.
  const std::uint16_t feedback = static_cast<std::uint16_t>((random_ >> 0) ^ (random_ >> 2) ^ (random_ >> 3) ^
                                                            (random_ >> 5));
  random_ = static_cast<std::uint16_t>((random_ >> 1) | ((feedback & 1u) << 15));
  return random_ & 1u;
}

int Ay38500::random_value() {
  int value = 0;
  for (int bit = 0; bit < 8; ++bit) {
    value = (value << 1) | random_bit();
  }
  return value;
}

void Ay38500::start_tone(Tone tone) {
  int period = kSoundHitPeriod;
  if (tone == Tone::kBoundary) {
    period = kSoundBoundaryPeriod;
  } else if (tone == Tone::kScore) {
    period = kSoundScorePeriod;
  } else if (tone == Tone::kOff) {
    sound_clocks_ = 0;
    sound_kind_ = static_cast<int>(Tone::kOff);
    sound_high_ = false;
    return;
  }
  sound_kind_ = static_cast<int>(tone);
  sound_clocks_ = kSoundClocks;
  sound_half_period_ = period / 2;
  sound_phase_ = 0;
  sound_high_ = true;
}

void Ay38500::launch_ball(int direction) {
  if (direction == 0) {
    direction = 1;
  }
  waiting_serve_ = false;
  ball_live_ = true;
  ball_clock_ = kCentreLineClock - 1; // straddling the centre line
  ball_line_ = (top_boundary() + bottom_boundary()) / 2;
  ball_dx_ = direction * horizontal_step();
  int vertical = shallow_step();
  if (four_angles_ && random_bit() != 0) {
    vertical = steep_step();
  }
  ball_dy_ = random_bit() != 0 ? vertical : -vertical;
}

void Ay38500::begin_serve(int direction) {
  serve_direction_ = direction;
  waiting_serve_ = true;
  ball_live_ = false;
  ball_dx_ = 0;
  ball_dy_ = 0;
  if (automatic_serve_) {
    launch_ball(direction);
  }
}

void Ay38500::award_score(bool to_left) {
  if (game_over_) {
    return;
  }
  start_tone(Tone::kScore);
  int& score = to_left ? left_score_ : right_score_;
  if (score < 15) {
    ++score;
  }
  if (score >= 15) {
    game_over_ = true; // "whereupon the game is stopped" (page 8)
    return;
  }
  // The ball serves towards the side that just missed: to the right when the left player scored, and back.
  begin_serve(to_left ? 1 : -1);
}

int Ay38500::quarter_of(int bat_line) const {
  // The data sheet divides each bat into four adjacent sections of equal length and says the section that hits
  // chooses the angle. The ball is five lines tall: the section under its centre line is taken.
  const int height = bat_height();
  int offset = (ball_line_ + kBallHeight / 2) - bat_line;
  offset = std::clamp(offset, 0, height - 1);
  return (offset * 4) / height;
}

bool Ay38500::bat_hits(int bat_clock, int bat_line, int old_ball_clock, int old_ball_line) const {
  const int height = bat_height();
  const bool now = ball_clock_ <= bat_clock && bat_clock <= ball_clock_ + kBallWidth - 1 &&
                   ball_line_ <= bat_line + height - 1 && ball_line_ + kBallHeight - 1 >= bat_line;
  const bool before = old_ball_clock <= bat_clock && bat_clock <= old_ball_clock + kBallWidth - 1 &&
                      old_ball_line <= bat_line + height - 1 && old_ball_line + kBallHeight - 1 >= bat_line;
  // Edge-triggered: a forward lets a ball through and does not count it twice.
  return now && !before;
}

void Ay38500::bat_hit(int /*bat_clock*/, int bat_line, int direction) {
  const int quarter = quarter_of(bat_line);
  int vertical = shallow_step();
  const bool steep = four_angles_ && (quarter == 0 || quarter == 3);
  if (steep) {
    vertical = steep_step();
  }
  const bool up = quarter == 0 || quarter == 1; // line numbers grow downwards
  ball_dy_ = up ? -vertical : vertical;
  ball_dx_ = direction * horizontal_step();
  start_tone(Tone::kHit);
}

void Ay38500::step_ball() {
  if (!ball_live_ || waiting_serve_) {
    return;
  }
  const int old_clock = ball_clock_;
  const int old_line = ball_line_;
  ball_clock_ += ball_dx_;
  ball_line_ += ball_dy_;

  // Top and bottom boundaries: the angle of reflection, both ways (page 8).
  const int top = top_boundary();
  const int bottom_last = bottom_boundary() + 1;
  if (ball_line_ < top) {
    ball_line_ = top;
    ball_dy_ = -ball_dy_;
    start_tone(Tone::kBoundary);
  } else if (ball_line_ + kBallHeight - 1 > bottom_last) {
    ball_line_ = bottom_last - (kBallHeight - 1);
    ball_dy_ = -ball_dy_;
    start_tone(Tone::kBoundary);
  }

  if (game_over_) {
    // "The ball will still bounce around but no further 'hits' or 'scores' can be made" (page 8): every side is
    // a wall now.
    if (ball_clock_ <= kFieldLeftClock) {
      ball_clock_ = kFieldLeftClock + 1;
      ball_dx_ = horizontal_step();
      start_tone(Tone::kBoundary);
    } else if (ball_clock_ >= kFieldRightClock - 1) {
      ball_clock_ = kFieldRightClock - 2;
      ball_dx_ = -horizontal_step();
      start_tone(Tone::kBoundary);
    }
    return;
  }

  const int speed = horizontal_step();
  const int left_line = clamped_bat_line(left_bat_line_);
  const int right_line = clamped_bat_line(right_bat_line_);
  const int left_goal_clock = kFieldLeftClock + 1;
  const int right_goal_clock = kFieldRightClock - 2;
  const int left_forward = clock_of_bat(kRightForwardClock, true, true, false);
  const int right_forward = clock_of_bat(kLeftForwardClock, false, true, true);
  const int left_squash = clock_of_bat(squash_left_clock(), true, true, false);
  const int right_squash = clock_of_bat(squash_right_clock(), false, true, false);
  const auto in_goal_mouth = [this] {
    return ball_line_ >= goal_top() && ball_line_ + kBallHeight - 1 <= goal_bottom();
  };

  switch (game_) {
  case Game::kTennis:
    if (ball_dx_ < 0 && bat_hits(kLeftGoalkeeperClock, left_line, old_clock, old_line)) {
      bat_hit(kLeftGoalkeeperClock, left_line, 1);
    } else if (ball_dx_ > 0 && bat_hits(kRightGoalkeeperClock, right_line, old_clock, old_line)) {
      bat_hit(kRightGoalkeeperClock, right_line, -1);
    }
    if (ball_clock_ <= kFieldLeftClock) {
      award_score(false); // past the left bat: the right player scores
    } else if (ball_clock_ >= kFieldRightClock - 1) {
      award_score(true);
    }
    break;
  case Game::kSoccer:
    // The goalkeeper sends the ball away from its goal; the forward sends it towards the goal it attacks,
    // from either side (figures 4a and 4b, page 9).
    if (ball_dx_ < 0 && bat_hits(kLeftGoalkeeperClock, left_line, old_clock, old_line)) {
      bat_hit(kLeftGoalkeeperClock, left_line, 1);
    } else if (ball_dx_ > 0 && bat_hits(kRightGoalkeeperClock, right_line, old_clock, old_line)) {
      bat_hit(kRightGoalkeeperClock, right_line, -1);
    } else if (bat_hits(left_forward, left_line, old_clock, old_line)) {
      bat_hit(left_forward, left_line, 1);
    } else if (bat_hits(right_forward, right_line, old_clock, old_line)) {
      bat_hit(right_forward, right_line, -1);
    }
    if (ball_clock_ <= kFieldLeftClock) {
      if (in_goal_mouth()) {
        award_score(false);
      } else {
        ball_clock_ = left_goal_clock;
        ball_dx_ = speed;
        start_tone(Tone::kBoundary);
      }
    } else if (ball_clock_ >= kFieldRightClock - 1) {
      if (in_goal_mouth()) {
        award_score(true);
      } else {
        ball_clock_ = right_goal_clock;
        ball_dx_ = -speed;
        start_tone(Tone::kBoundary);
      }
    }
    break;
  case Game::kSquash: {
    const bool right_turn = turn_ == Turn::kRight;
    const int bat_clock = right_turn ? right_squash : left_squash;
    const int bat_line = right_turn ? right_line : left_line;
    if (ball_dx_ > 0 && bat_hits(bat_clock, bat_line, old_clock, old_line)) {
      bat_hit(bat_clock, bat_line, -1);
      int& score = right_turn ? right_score_ : left_score_;
      if (score < 15) {
        ++score;
      }
      if (score >= 15) {
        game_over_ = true;
      }
      turn_ = right_turn ? Turn::kLeft : Turn::kRight;
    }
    if (ball_clock_ <= kFieldLeftClock) {
      ball_clock_ = left_goal_clock;
      ball_dx_ = speed;
      start_tone(Tone::kBoundary);
    } else if (ball_clock_ >= kFieldRightClock - 1) {
      // The enabled player missed: the ball serves again and the right hand player hits first.
      turn_ = Turn::kRight;
      begin_serve(1);
    }
    break;
  }
  case Game::kPractice:
    if (ball_dx_ > 0 && bat_hits(right_squash, right_line, old_clock, old_line)) {
      bat_hit(right_squash, right_line, -1);
      if (right_score_ < 15) {
        ++right_score_;
      }
      if (right_score_ >= 15) {
        game_over_ = true; // 15 consecutive hits (page 22)
      }
    }
    if (ball_clock_ <= kFieldLeftClock) {
      ball_clock_ = left_goal_clock;
      ball_dx_ = speed;
      start_tone(Tone::kBoundary);
    } else if (ball_clock_ >= kFieldRightClock - 1) {
      if (left_score_ < 15) {
        ++left_score_;
      }
      if (left_score_ >= 15) {
        game_over_ = true; // 15 misses (page 22)
      } else {
        right_score_ = 0; // "The right score is reset if it is not 15 and a miss occurs"
        begin_serve(1);
      }
    }
    break;
  default:
    break;
  }
}

// ---- the rifle games ----

void Ay38500::reset_target() {
  target_live_ = true;
  target_clock_ = target_min_clock() + (random_value() % (target_max_clock() - target_min_clock() + 1));
  target_line_ = target_min_line() + (random_value() % (target_max_line() - target_min_line() + 1));
  target_dx_ = random_bit() != 0 ? 1 : -1;
  target_dy_ = random_bit() != 0 ? 1 : -1;
}

void Ay38500::serve_target() {
  waiting_serve_ = false;
  target_live_ = true;
  target_clock_ = target_min_clock();
  target_line_ = target_min_line() + (random_value() % (target_max_line() - target_min_line() + 1));
  target_dx_ = 1;
  target_dy_ = random_bit() != 0 ? 1 : -1;
}

void Ay38500::step_target() {
  if (!target_live_) {
    if (waiting_serve_ && automatic_serve_) {
      serve_target();
    }
    return;
  }
  target_clock_ += target_dx_;
  target_line_ += target_dy_;
  if (game_ == Game::kRifle1) {
    // "a large target which bounces randomly about the screen": each bounce turns the other way and picks a new
    // sign for the other axis.
    if (target_clock_ < target_min_clock()) {
      target_clock_ = target_min_clock();
      target_dx_ = 1;
      target_dy_ = random_bit() != 0 ? 1 : -1;
    } else if (target_clock_ > target_max_clock()) {
      target_clock_ = target_max_clock();
      target_dx_ = -1;
      target_dy_ = random_bit() != 0 ? 1 : -1;
    }
    if (target_line_ < target_min_line()) {
      target_line_ = target_min_line();
      target_dy_ = 1;
      target_dx_ = random_bit() != 0 ? 1 : -1;
    } else if (target_line_ > target_max_line()) {
      target_line_ = target_max_line();
      target_dy_ = -1;
      target_dx_ = random_bit() != 0 ? 1 : -1;
    }
    return;
  }
  // Rifle game 2: the target (called the ball, page 11) crosses from left to right, bouncing off the top and
  // bottom, and comes back with the serve.
  if (target_line_ < target_min_line()) {
    target_line_ = target_min_line();
    target_dy_ = 1;
  } else if (target_line_ > target_max_line()) {
    target_line_ = target_max_line();
    target_dy_ = -1;
  }
  if (target_clock_ > target_max_clock()) {
    target_live_ = false;
    waiting_serve_ = true;
    if (automatic_serve_) {
      serve_target();
    }
  }
}

bool Ay38500::target_under(int clock, int line) const {
  return target_visible() && clock >= target_clock_ && clock < target_clock_ + kTargetWidth &&
         line >= target_line_ && line < target_line_ + kTargetHeight;
}

// ---- the picture ----

bool Ay38500::field_on() const {
  // The top and bottom boundaries are dashed (figures 1 and 3: "dashed field lines", and the screenshots of the
  // real consoles): a field mark 0.5 us wide every other clock.
  const bool top_or_bottom = (line_ == top_boundary() || line_ == top_boundary() + 1 || line_ == bottom_boundary() ||
                              line_ == bottom_boundary() + 1) &&
                             clock_ >= kFieldLeftClock && clock_ <= kFieldRightClock &&
                             ((clock_ - kFieldLeftClock) % 2) == 0;
  const bool centre = clock_ == kCentreLineClock && line_ >= top_boundary() && line_ <= bottom_boundary() + 1;
  const bool side_rows = (line_ >= top_boundary() + 2 && line_ < goal_top()) ||
                         (line_ > goal_bottom() && line_ < bottom_boundary());
  const bool side = (clock_ == kFieldLeftClock || clock_ == kFieldRightClock) && side_rows;
  const bool left_wall = clock_ == kFieldLeftClock && line_ >= top_boundary() && line_ <= bottom_boundary() + 1;
  switch (game_) {
  case Game::kTennis:
    return top_or_bottom || centre;
  case Game::kSoccer:
    return top_or_bottom || centre || side;
  case Game::kSquash:
  case Game::kPractice:
    return top_or_bottom || left_wall;
  default:
    return false; // the rifle games draw no field (figures 7 and 8)
  }
}

bool Ay38500::score_digit_on(int score, int digit, int column, int band) const {
  int value = score % 10;
  if (digit == 0) {
    value = score >= 10 ? 1 : -1; // the tens digit is blank below ten
  }
  if (value < 0) {
    return false;
  }
  const std::uint8_t segments = kSegments[static_cast<std::size_t>(value)];
  switch (band) {
  case 0:
    return (segments & kSegmentA) != 0;
  case 1:
    if (column < kLeftBatWidth) {
      return (segments & kSegmentF) != 0;
    }
    if (column >= kDigitWidth - kLeftBatWidth) {
      return (segments & kSegmentB) != 0;
    }
    return false;
  case 2:
    // The middle band: the G bar across, and the vertical bars of the upper and lower segments meet there.
    if (column < kLeftBatWidth) {
      return (segments & (kSegmentF | kSegmentE)) != 0;
    }
    if (column >= kDigitWidth - kLeftBatWidth) {
      return (segments & (kSegmentB | kSegmentC)) != 0;
    }
    return (segments & kSegmentG) != 0;
  case 3:
    if (column < kLeftBatWidth) {
      return (segments & kSegmentE) != 0;
    }
    if (column >= kDigitWidth - kLeftBatWidth) {
      return (segments & kSegmentC) != 0;
    }
    return false;
  case 4:
    return (segments & kSegmentD) != 0;
  default:
    return false;
  }
}

bool Ay38500::score_on(bool left) const {
  const bool rifle = game_ == Game::kRifle1 || game_ == Game::kRifle2;
  int score = left ? left_score_ : right_score_;
  if (rifle) {
    // "After 15 shots the score appears" (page 11): shots on the left, hits on the right.
    if (shots_ < 15) {
      return false;
    }
    score = left ? shots_ : hits_;
  }
  const int start_line = score_start();
  if (line_ < start_line || line_ >= start_line + kScoreBands * score_pitch()) {
    return false;
  }
  const int start_clock = left ? kScoreLeftClock : kScoreRightClock;
  if (clock_ < start_clock || clock_ >= start_clock + kScoreWidth) {
    return false;
  }
  const int band = (line_ - start_line) / score_pitch();
  const int column = clock_ - start_clock;
  return score_digit_on(score, column / kDigitWidth, column % kDigitWidth, band);
}

int Ay38500::clamped_bat_line(int line) const {
  const int low = top_boundary();
  const int high = bottom_boundary() + 2 - bat_height();
  return std::clamp(line, low, high);
}

int Ay38500::squash_left_clock() const { return two_axis_ ? kSquashLeftClock8550 : kSquashLeftClock625; }
int Ay38500::squash_right_clock() const { return two_axis_ ? kSquashRightClock8550 : kSquashRightClock625; }

int Ay38500::clock_of_bat(int base, bool left_player, bool moves, bool left_half) const {
  if (!two_axis_ || !horizontal_motion_ || !moves) {
    return base;
  }
  // "the players are restricted to the proper side of the net" (page 20): each moving bat stays in its half.
  const int axis = left_player ? left_horizontal_ : right_horizontal_;
  const int low = left_half ? kLeftHalfMinClock : kRightHalfMinClock;
  const int high = left_half ? kLeftHalfMaxClock : kRightHalfMaxClock;
  return low + (axis * (high - low) + kHorizontalMax / 2) / kHorizontalMax;
}

bool Ay38500::bat_at(int bat_clock, int bat_line, int height) const {
  return clock_ == bat_clock && line_ >= bat_line && line_ < bat_line + height;
}

bool Ay38500::left_bat_on() const {
  const int height = bat_height();
  const int line = clamped_bat_line(left_bat_line_);
  switch (game_) {
  case Game::kTennis:
    return bat_at(clock_of_bat(kLeftGoalkeeperClock, true, true, true), line, height);
  case Game::kSoccer:
    return bat_at(clock_of_bat(kLeftGoalkeeperClock, true, false, true), line, height) ||
           bat_at(clock_of_bat(kRightForwardClock, true, true, false), line, height);
  case Game::kSquash:
    return bat_at(clock_of_bat(squash_left_clock(), true, true, false), line, height);
  default:
    return false; // practice has only the right hand player's bat
  }
}

bool Ay38500::right_bat_on() const {
  const int height = bat_height();
  const int line = clamped_bat_line(right_bat_line_);
  switch (game_) {
  case Game::kTennis:
    return bat_at(clock_of_bat(kRightGoalkeeperClock, false, true, false), line, height);
  case Game::kSoccer:
    return bat_at(clock_of_bat(kRightGoalkeeperClock, false, false, false), line, height) ||
           bat_at(clock_of_bat(kLeftForwardClock, false, true, true), line, height);
  case Game::kSquash:
  case Game::kPractice:
    return bat_at(clock_of_bat(squash_right_clock(), false, true, false), line, height);
  default:
    return false;
  }
}

bool Ay38500::ball_on() const {
  return ball_live_ && clock_ >= ball_clock_ && clock_ < ball_clock_ + kBallWidth && line_ >= ball_line_ &&
         line_ < ball_line_ + kBallHeight;
}

bool Ay38500::target_on() const {
  return target_visible() && clock_ >= target_clock_ && clock_ < target_clock_ + kTargetWidth &&
         line_ >= target_line_ && line_ < target_line_ + kTargetHeight;
}

std::uint8_t Ay38500::pin_bits() const {
  std::uint8_t pins = 0;
  if (sound_clocks_ > 0 && sound_high_) {
    pins |= kSoundBit;
  }
  const bool blank = line_ >= blank_line();
  const bool sync_window = clock_ >= kSyncClock && clock_ < kSyncClock + kSyncClocks;
  if (!blank && !sync_window) {
    pins |= kSyncBit;
  }
  if (blank || clock_ >= kRetraceClock) {
    return pins;
  }
  const bool ball = ball_on();
  const bool target = target_on();
  const bool left_bat = left_bat_on();
  const bool right_bat = right_bat_on();
  const bool field = field_on();
  const bool left_score = score_on(true);
  const bool right_score = score_on(false);
  if (two_axis_) {
    // Pin 24 is the field alone; pins 10 and 9 carry the player's own bat, score and the ball as the pin
    // functions describe (page 18).
    if (field) {
      pins |= kScoreFieldBit;
    }
    const bool left_ball = ball && (game_ == Game::kTennis || game_ == Game::kSoccer ||
                                    (game_ == Game::kSquash && turn_ == Turn::kLeft));
    const bool right_ball = ball && ((game_ == Game::kSquash && turn_ == Turn::kRight) || game_ == Game::kPractice);
    if (left_bat || left_score || left_ball) {
      pins |= kLeftPlayerBit;
    }
    if (right_bat || right_score || right_ball) {
      pins |= kRightPlayerBit;
    }
    if (ball || target) {
      pins |= kBallBit;
    }
    if (field || left_score || right_score || left_bat || right_bat || ball || target) {
      pins |= kCompositeBit;
    }
  } else {
    if (ball || target) {
      pins |= kBallBit;
    }
    if (left_bat) {
      pins |= kLeftPlayerBit;
    }
    if (right_bat) {
      pins |= kRightPlayerBit;
    }
    if (field || left_score || right_score) {
      pins |= kScoreFieldBit;
    }
  }
  return pins;
}

void Ay38500::sync_state(emu::StateArchive& archive) {
  archive.section("ay38500", 1, [&] {
    archive.sync("lines", lines_);
    archive.sync("two_axis", two_axis_);
    archive.sync("game", game_);
    archive.sync("bat_large", bat_large_);
    archive.sync("ball_fast", ball_fast_);
    archive.sync("four_angles", four_angles_);
    archive.sync("automatic_serve", automatic_serve_);
    archive.sync("serve_pressed", serve_pressed_);
    archive.sync("serve_was", serve_was_);
    archive.sync("reset_pressed", reset_pressed_);
    archive.sync("reset_was", reset_was_);
    archive.sync("shot_pressed", shot_pressed_);
    archive.sync("shot_was", shot_was_);
    archive.sync("hit_pressed", hit_pressed_);
    archive.sync("hit_was", hit_was_);
    archive.sync("horizontal_motion", horizontal_motion_);
    archive.sync("left_bat_line", left_bat_line_);
    archive.sync("right_bat_line", right_bat_line_);
    archive.sync("left_horizontal", left_horizontal_);
    archive.sync("right_horizontal", right_horizontal_);
    archive.sync("line", line_);
    archive.sync("clock", clock_);
    archive.sync("left_score", left_score_);
    archive.sync("right_score", right_score_);
    archive.sync("game_over", game_over_);
    archive.sync("waiting_serve", waiting_serve_);
    archive.sync("serve_direction", serve_direction_);
    archive.sync("ball_live", ball_live_);
    archive.sync("ball_clock", ball_clock_);
    archive.sync("ball_line", ball_line_);
    archive.sync("ball_dx", ball_dx_);
    archive.sync("ball_dy", ball_dy_);
    archive.sync("turn", turn_);
    archive.sync("shots", shots_);
    archive.sync("hits", hits_);
    archive.sync("target_live", target_live_);
    archive.sync("target_blank", target_blank_);
    archive.sync("target_clock", target_clock_);
    archive.sync("target_line", target_line_);
    archive.sync("target_dx", target_dx_);
    archive.sync("target_dy", target_dy_);
    archive.sync("sound_kind", sound_kind_);
    archive.sync("sound_clocks", sound_clocks_);
    archive.sync("sound_half_period", sound_half_period_);
    archive.sync("sound_phase", sound_phase_);
    archive.sync("sound_high", sound_high_);
    archive.sync("random", random_);
  });
}

} // namespace vitrine::devices
