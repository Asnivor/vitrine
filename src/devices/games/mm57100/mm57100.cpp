// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/games/mm57100/mm57100.h"

#include <algorithm>
#include <initializer_list>

namespace vitrine::devices {
namespace {

// Table I gives sizes in inches on a 25" set. They all fit a line of 1/15 inch and a clock of 0.4: the ball is 8 lines
// high and a clock wide, the field 200 lines by 42 clocks. One clock more puts the net in the middle.
constexpr int kFieldWidth = 43;
constexpr int kFieldHeight = 200;
constexpr int kFieldLeft = (Mm57100::kWidth - kFieldWidth) / 2;
// Figure 6: a hit can come from line 48, the foot of a ball at the top, to 232, the head of one at the bottom.
constexpr int kFieldTop = 40;
constexpr int kBallLines = 8;
constexpr int kLowest = kFieldHeight - kBallLines;
constexpr int kNetX = kFieldWidth / 2;

// 2.4, 1.2 and 0.6 inches; nine parts each.
constexpr std::array<int, 3> kBatLines = {36, 18, 9};
constexpr int kZones = 9;
constexpr int kLarge = 0;
constexpr int kMedium = 1;
constexpr int kSmall = 2;
// Figure 7: the paddle's delay is of 25 to 215 lines from line 21. A small bat then just reaches both ends of the field
// when the delay is that of its middle.
constexpr int kPaddleFirst = 21 + 25 - kFieldTop;
constexpr int kPaddleTravel = 215 - 25;

// How many lines a frame, at the first speed: up and down by the nine parts of the bat, two of them level, and the last
// a "wood" shot that goes up. The angles themselves are a guess.
constexpr std::array<int, kZones> kAngles = {-3, -2, -1, 0, 0, 1, 2, 3, -4};
constexpr int kFastAfter = 4;

constexpr int kWinning = 15;
constexpr int kServeFrames = 96; // 1.6 seconds
constexpr int kGoalLines = 69;   // 4.6 inches
constexpr int kGoalTop = (kFieldHeight - kGoalLines) / 2;

constexpr int kBatInset = 2;
// Where the machine's forwards stand is a guess: three to a side, one above the other, in the other side's half.
constexpr int kForwards = 3;
constexpr int kForwardLines = 9;
constexpr int kForwardGap = 66;
constexpr int kForwardX = 28;
constexpr int kForwardMost = kFieldHeight - (kForwards - 1) * kForwardGap - kForwardLines;

// The score: 4 inches high and 5 wide for the two digits. Their shapes are a guess.
constexpr int kDigitWidth = 5;
constexpr int kDigitStep = 7;
constexpr std::array<int, 5> kDigitRows = {8, 18, 8, 18, 8};
constexpr int kScoreTop = 16;
constexpr int kScoreInset = 5;
constexpr std::array<std::array<std::uint8_t, 5>, 10> kDigits = {{{7, 5, 5, 5, 7},
                                                                  {1, 1, 1, 1, 1},
                                                                  {7, 1, 7, 4, 7},
                                                                  {7, 1, 7, 1, 7},
                                                                  {5, 5, 7, 1, 1},
                                                                  {7, 4, 7, 1, 7},
                                                                  {7, 4, 7, 5, 7},
                                                                  {7, 1, 1, 1, 1},
                                                                  {7, 5, 7, 5, 7},
                                                                  {7, 5, 7, 1, 7}}};

constexpr int kToneHalf = 16; // lines: 491 Hz

} // namespace

void Mm57100::power_on() {
  game_ = Game::Tennis;
  sizes_ = {kMedium, kMedium};
  middles_ = {kFieldHeight / 2, kFieldHeight / 2};
  forwards_y_ = 0;
  forwards_dy_ = 1;
  strike_line_ = 0;
  sound_frames_ = 0;
  select_held_ = false;
  reset_held_ = false;
  random_ = 1;
  new_game();
  picture_.fill(kDarkBlue);
  sound_.fill(0);
}

void Mm57100::new_game() {
  phase_ = Phase::Score;
  wait_ = kServeFrames;
  scores_ = {};
  hits_ = 0;
  // the first serve "can come to either player"
  server_ = static_cast<std::uint8_t>(next_random() & 1);
  turn_ = server_;
  ball_x_ = kNetX;
  ball_y_ = kLowest / 2;
  ball_dx_ = 1;
  ball_dy_ = 0;
  half_step_ = false;
}

void Mm57100::run_frame(const Input& input) {
  static_cast<void>(next_random());
  middles_[kLeft] = kPaddleFirst + std::clamp(input.left, 0, kPaddleMost) * kPaddleTravel / kPaddleMost;
  middles_[kRight] = kPaddleFirst + std::clamp(input.right, 0, kPaddleMost) * kPaddleTravel / kPaddleMost;

  if (input.select && !select_held_) {
    game_ = static_cast<Game>((static_cast<int>(game_) + 1) % static_cast<int>(Game::Count));
    new_game();
  }
  if (input.reset && !reset_held_) {
    size_bats(input);
    new_game();
  }
  select_held_ = input.select;
  reset_held_ = input.reset;

  strike_line_ = 0;
  move_forwards();
  if (phase_ == Phase::Score) {
    wait_ = std::max(wait_ - 1, 0);
    if (wait_ == 0) {
      serve();
    }
  } else if (phase_ == Phase::Play) {
    play_ball();
  }
  run_sound();
  draw();
}

// ---- the players ----

// A bat at the top or the foot of the field when Reset is pressed changes its size. Which way is a guess: smaller at
// the top, larger at the foot.
void Mm57100::size_bats(const Input& input) {
  const std::array<int, 2> paddles = {input.left, input.right};
  for (std::size_t side = 0; side < sizes_.size(); ++side) {
    if (paddles[side] <= 0) {
      sizes_[side] = sizes_[side] == kSmall ? kLarge : sizes_[side] + 1;
    } else if (paddles[side] >= kPaddleMost) {
      sizes_[side] = sizes_[side] == kLarge ? kSmall : sizes_[side] - 1;
    }
  }
}

int Mm57100::bat_lines(Side side) const {
  // in handball "both players must use the same size"; that it is the left one's is a guess
  return kBatLines[static_cast<std::size_t>(sizes_[game_ == Game::Handball ? kLeft : side])];
}

int Mm57100::bat_top(Side side) const {
  const int lines = bat_lines(side);
  return std::clamp(middles_[side] - lines / 2, 0, kFieldHeight - lines);
}

int Mm57100::bat_x(Side side) const {
  return side == kLeft || game_ == Game::Handball ? kBatInset : kFieldWidth - 1 - kBatInset;
}

bool Mm57100::bat_shown(Side side) const { return game_ != Game::Handball || turn_ == side; }

// The forwards go up and down together all the time; how fast is a guess.
void Mm57100::move_forwards() {
  forwards_y_ += forwards_dy_;
  if (forwards_y_ <= 0 || forwards_y_ >= kForwardMost) {
    forwards_y_ = std::clamp(forwards_y_, 0, kForwardMost);
    forwards_dy_ = -forwards_dy_;
  }
}

// ---- the ball ----

int Mm57100::next_random() {
  const unsigned bit = (random_ ^ (random_ >> 2) ^ (random_ >> 3) ^ (random_ >> 5)) & 1u;
  random_ = static_cast<std::uint16_t>((random_ >> 1) | (bit << 15));
  return random_;
}

void Mm57100::serve() {
  const Side side = server_ == kLeft ? kLeft : kRight;
  phase_ = Phase::Play;
  hits_ = 0;
  half_step_ = false;
  ball_dx_ = side == kLeft || game_ == Game::Handball ? 1 : -1;
  ball_dy_ = (next_random() & 1) != 0 ? 1 : -1;
  ball_x_ = bat_x(side) + ball_dx_;
  ball_y_ = std::clamp(bat_top(side) + (bat_lines(side) - kBallLines) / 2, 0, kLowest);
  turn_ = static_cast<std::uint8_t>(side == kLeft ? kRight : kLeft);
}

void Mm57100::play_ball() {
  const bool fast = hits_ >= kFastAfter;
  half_step_ = !half_step_;
  ball_y_ += fast ? 2 * ball_dy_ : ball_dy_;
  if ((ball_y_ <= 0 && ball_dy_ < 0) || (ball_y_ >= kLowest && ball_dy_ > 0)) {
    ball_y_ = std::clamp(ball_y_, 0, kLowest);
    ball_dy_ = -ball_dy_;
    strike();
  }
  if (fast || half_step_) {
    step_across();
  }
}

void Mm57100::step_across() {
  ball_x_ += ball_dx_;
  if (meet_bat(kLeft) || meet_bat(kRight) || meet_forwards()) {
    return;
  }
  const bool beyond_left = ball_x_ < 0;
  if (!beyond_left && ball_x_ < kFieldWidth) {
    return;
  }
  bool wall = false;
  if (game_ == Game::Hockey) {
    wall = ball_y_ < kGoalTop || ball_y_ + kBallLines > kGoalTop + kGoalLines;
  } else if (game_ == Game::Handball) {
    wall = !beyond_left;
  }
  if (wall) {
    ball_x_ = beyond_left ? 0 : kFieldWidth - 1;
    ball_dx_ = -ball_dx_;
    strike();
  } else if (game_ == Game::Handball) {
    point(turn_ == kLeft ? kRight : kLeft);
  } else {
    point(beyond_left ? kRight : kLeft);
  }
}

// A bat returns the ball that comes from its front and lets one from behind through.
bool Mm57100::meet_bat(Side side) {
  const bool from_front = side == kLeft || game_ == Game::Handball ? ball_dx_ < 0 : ball_dx_ > 0;
  const int top = bat_top(side);
  const int lines = bat_lines(side);
  if (!bat_shown(side) || !from_front || ball_x_ != bat_x(side) || ball_y_ + kBallLines <= top ||
      ball_y_ >= top + lines) {
    return false;
  }
  const int middle = std::clamp(ball_y_ + kBallLines / 2 - top, 0, lines - 1);
  ball_dx_ = -ball_dx_;
  ball_dy_ = kAngles[static_cast<std::size_t>(middle * kZones / lines)];
  ++hits_;
  if (game_ == Game::Handball) {
    turn_ = static_cast<std::uint8_t>(side == kLeft ? kRight : kLeft);
  }
  strike();
  return true;
}

// The machine's forwards are walls: the ball leaves at the angle it came.
bool Mm57100::meet_forwards() {
  if (game_ != Game::Hockey) {
    return false;
  }
  const int x = ball_dx_ < 0 ? kForwardX : kFieldWidth - 1 - kForwardX;
  if (ball_x_ != x) {
    return false;
  }
  for (int forward = 0; forward < kForwards; ++forward) {
    const int top = forwards_y_ + forward * kForwardGap;
    if (ball_y_ + kBallLines > top && ball_y_ < top + kForwardLines) {
      ball_dx_ = -ball_dx_;
      strike();
      return true;
    }
  }
  return false;
}

void Mm57100::point(Side side) {
  ++scores_[side];
  server_ = static_cast<std::uint8_t>(side);
  turn_ = server_;
  phase_ = scores_[side] >= kWinning ? Phase::Over : Phase::Score;
  wait_ = kServeFrames;
}

// ---- the sound ----

void Mm57100::strike() { strike_line_ = kFieldTop + ball_y_ + (ball_dy_ > 0 ? kBallLines : 0); }

// "For the duration of the frame and one more full frame", at the line rate divided by 32.
void Mm57100::run_sound() {
  const bool ringing = sound_frames_ > 0;
  for (int line = 0; line < kFrameLines; ++line) {
    const bool on = ringing || (strike_line_ != 0 && line >= strike_line_);
    sound_[static_cast<std::size_t>(line)] = on && (line / kToneHalf) % 2 == 0 ? 1 : 0;
  }
  sound_frames_ = strike_line_ != 0 ? 1 : 0;
}

// ---- the picture ----

// Clocks and lines from the field's corner; cut off at the picture's edges.
void Mm57100::draw_box(int x, int y, int width, int height, Colour colour) {
  constexpr int kTop = kFieldTop - kFirstLine;
  const int left = std::clamp(x + kFieldLeft, 0, kWidth);
  const int right = std::clamp(x + width + kFieldLeft, 0, kWidth);
  const int top = std::clamp(y + kTop, 0, kHeight);
  const int bottom = std::clamp(y + height + kTop, 0, kHeight);
  for (int line = top; line < bottom; ++line) {
    const auto row = std::span(picture_).subspan(static_cast<std::size_t>(line * kWidth), kWidth);
    std::fill(row.begin() + left, row.begin() + right, static_cast<std::uint8_t>(colour));
  }
}

void Mm57100::draw_digit(int x, int value, Colour colour) {
  int y = kScoreTop;
  for (std::size_t row = 0; row < kDigitRows.size(); ++row) {
    const int lines = kDigitRows[row];
    const int columns = kDigits[static_cast<std::size_t>(value)][row];
    if (columns == 7) {
      draw_box(x, y, kDigitWidth, lines, colour);
    } else if ((columns & 4) != 0) {
      draw_box(x, y, 1, lines, colour);
    }
    if ((columns & 1) != 0) {
      draw_box(x + kDigitWidth - 1, y, 1, lines, colour);
    }
    y += lines;
  }
}

void Mm57100::draw_score(Side side) {
  const int score = scores_[side];
  const int width = kDigitStep + kDigitWidth;
  const int x = side == kLeft ? kScoreInset : kFieldWidth - kScoreInset - width;
  Colour colour = kLightYellow;
  if (game_ == Game::Handball) {
    colour = side == kLeft ? kLightOrange : kLightBlue;
  }
  if (score >= 10) {
    draw_digit(x, score / 10, colour);
  }
  draw_digit(x + kDigitStep, score % 10, colour);
}

void Mm57100::draw() {
  // Table I, a game at a time
  Colour background = kLightBlue;
  Colour field = kDarkCyan;
  Colour ball = kLightCyan;
  std::array<Colour, 2> bats = {kLightOrange, kLightOrange};
  if (game_ == Game::Handball) {
    background = kLightYellow;
    field = kDarkYellow;
    ball = kLightYellow;
    bats = {kLightOrange, kLightBlue};
  } else if (game_ == Game::Hockey) {
    background = kDarkBlue;
    field = kDarkBlue;
    ball = kLightBlue;
    bats = {kLightYellow, kLightYellow};
  }

  picture_.fill(background);
  if (game_ == Game::Hockey) {
    draw_box(-1, -kBallLines, kFieldWidth + 2, kFieldHeight + 2 * kBallLines, kLightYellow);
    draw_box(-1, kGoalTop, kFieldWidth + 2, kGoalLines, kLightBlue);
  }
  draw_box(0, 0, kFieldWidth, kFieldHeight, field);
  if (game_ == Game::Tennis) {
    draw_box(kNetX, 0, 1, kFieldHeight, kLightYellow);
  }
  if (phase_ != Phase::Play) {
    draw_score(kLeft);
    draw_score(kRight);
  }
  if (game_ == Game::Hockey) {
    for (int forward = 0; forward < kForwards; ++forward) {
      const int top = forwards_y_ + forward * kForwardGap;
      draw_box(kForwardX, top, 1, kForwardLines, kLightYellow);
      draw_box(kFieldWidth - 1 - kForwardX, top, 1, kForwardLines, kLightYellow);
    }
  }
  for (const Side side : {kLeft, kRight}) {
    if (bat_shown(side)) {
      draw_box(bat_x(side), bat_top(side), 1, bat_lines(side), bats[side]);
    }
  }
  if (phase_ == Phase::Play) {
    draw_box(ball_x_, ball_y_, 1, kBallLines, ball);
  }
}

// ---- state ----

std::uint8_t Mm57100::peek(std::size_t index) const {
  const std::array<int, kRegisters> values = {scores_[kLeft], scores_[kRight], static_cast<int>(phase_),
                                              wait_,          hits_,           server_,
                                              turn_,          ball_x_,         ball_y_,
                                              ball_dy_,       sizes_[kLeft],   sizes_[kRight]};
  return index < values.size() ? static_cast<std::uint8_t>(values[index]) : std::uint8_t{0};
}

void Mm57100::sync_state(emu::StateArchive& archive) {
  archive.section("mm57100", 1, [&] {
    archive.sync("game", game_);
    archive.sync("phase", phase_);
    archive.sync("wait", wait_);
    archive.sync_array("scores", std::span(scores_));
    archive.sync_array("sizes", std::span(sizes_));
    archive.sync("server", server_);
    archive.sync("turn", turn_);
    archive.sync("hits", hits_);
    archive.sync("ball_x", ball_x_);
    archive.sync("ball_y", ball_y_);
    archive.sync("ball_dx", ball_dx_);
    archive.sync("ball_dy", ball_dy_);
    archive.sync("half_step", half_step_);
    archive.sync("forwards_y", forwards_y_);
    archive.sync("forwards_dy", forwards_dy_);
    archive.sync("sound_frames", sound_frames_);
    archive.sync("select_held", select_held_);
    archive.sync("reset_held", reset_held_);
    archive.sync("random", random_);
  });
  if (archive.is_reading()) {
    // a damaged state must not index outside the tables
    for (std::size_t side = 0; side < scores_.size(); ++side) {
      scores_[side] = std::clamp(scores_[side], 0, kWinning);
      sizes_[side] = std::clamp(sizes_[side], kLarge, kSmall);
    }
  }
}

} // namespace vitrine::devices
