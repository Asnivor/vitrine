// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/games/mps7600/mps7600.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

constexpr int kDot = 2;         // colour clocks
constexpr int kFieldWidth = 70; // dots, with the borders
constexpr int kFieldLeft = (Mps7600::kWidth / kDot - kFieldWidth) / 2;
constexpr int kBorderLines = 4;
constexpr int kNetX = 34;
constexpr int kNetPeriod = 16; // lines: half of them lit
constexpr int kBatLines = 16;  // a shift register of 16 lines holds the paddle's pulse
constexpr int kBallLines = 4;
constexpr int kDigitsTop = 8;

constexpr int kRearA = 2;
constexpr int kRearB = kFieldWidth - 1 - kRearA;
// The net players of tennis for four: figure 3.5 of the specification, measured.
constexpr int kFrontA = 28;
constexpr int kFrontB = kFieldWidth - 1 - kFrontA;

constexpr int kWinning = 21;
constexpr int kShots = 15;
constexpr int kMostShown = 99;

// The specification says "a delay"; a second and a half is what its target's flashes take.
constexpr int kServeFrames = 90;
constexpr int kTargetFrames = 90; // 1.5 seconds, figure 3.4B
constexpr int kTargetWidth = 6;
constexpr int kTargetLines = 22;

// Figure 3.6's angles are 27 and 51 degrees at low and medium speed, 14 and 32 at high: 2 and 5 lines down for a dot
// across, or for two.
constexpr int kShallow = 2;
constexpr int kSteep = 5;
constexpr int kMediumAfter = 3;
constexpr int kHighAfter = kMediumAfter + 5;
enum Speed : int { kLow, kMedium, kHigh };

// Digits as three columns by five rows, the left column in bit 2. The 9 has no foot and the 7 and 1 are plain, as
// captures show; the 6 is drawn as the 9 turned round, which none showed.
constexpr std::array<std::array<std::uint8_t, 5>, 10> kDigits = {{{7, 5, 5, 5, 7},
                                                                  {1, 1, 1, 1, 1},
                                                                  {7, 1, 7, 4, 7},
                                                                  {7, 1, 7, 1, 7},
                                                                  {5, 5, 7, 1, 1},
                                                                  {7, 4, 7, 1, 7},
                                                                  {4, 4, 7, 5, 7},
                                                                  {7, 1, 1, 1, 1},
                                                                  {7, 5, 7, 5, 7},
                                                                  {7, 5, 7, 1, 1}}};

} // namespace

const Mps7600::Shape& Mps7600::shape_of(Mask mask) {
  static constexpr Shape kMps7600{262,  236,  192,   53,   {28, 44, 84, 100}, 12, 4, {8, 16, 8, 16, 8},
                                  true, true, false, false};
  static constexpr Shape kMps7601{312,   288,   240,  50,  {27, 37, 97, 107}, 7, 2, {4, 6, 4, 6, 4},
                                  false, false, true, true};
  static constexpr Shape kM5601{312, 288, 240, 50, {27, 37, 97, 107}, 7, 2, {4, 6, 4, 6, 4}, false, true, false, true};
  switch (mask) {
  case Mask::Mps7601:
    return kMps7601;
  case Mask::M5601:
    return kM5601;
  case Mask::Mps7600:
    break;
  }
  return kMps7600;
}

Mps7600::Mps7600(Mask mask) : shape_(shape_of(mask)) { power_on(); }

void Mps7600::power_on() {
  random_ = 1;
  reset_held_ = false;
  serve_held_ = false;
  trigger_held_ = false;
  sound_line_ = 0;
  sound_level_ = false;
  game_ = Game::Tennis;
  variation_ = false;
  new_game();
  bats_ = {};
  picture_.fill(kBlank);
  sound_.fill(0);
}

void Mps7600::new_game() {
  phase_ = Phase::Score;
  wait_ = kServeFrames;
  server_ = Team::A;
  turn_ = Team::A;
  scores_ = {};
  returns_ = 0;
  ball_x_ = 0;
  ball_y_ = 0;
  ball_dx_ = 0;
  ball_dy_ = 0;
  speed_ = kLow;
  half_step_ = false;
  target_x_ = 0;
  target_y_ = 0;
  target_dx_ = 1;
  target_dy_ = 1;
  target_time_ = 0;
  sound_now_ = Sound::None;
  sound_frames_ = 0;
}

void Mps7600::run_frame(const Input& input) {
  static_cast<void>(next_random());
  const bool reset = input.reset && !reset_held_;
  const bool serve_pressed = input.serve && !serve_held_;
  reset_held_ = input.reset;
  serve_held_ = input.serve;
  if (reset || input.game != game_) {
    game_ = input.game;
    new_game();
  }
  variation_ = input.variation;
  place_bats(input);
  sound_frames_ = std::max(sound_frames_ - 1, 0);

  if (phase_ == Phase::Score) {
    wait_ = std::max(wait_ - 1, 0);
    if (wait_ == 0 && (!input.manual || serve_pressed)) {
      serve();
    }
  } else if (phase_ == Phase::Play) {
    if (game_ == Game::Target) {
      play_target(input);
    } else {
      play_ball(input);
    }
  }
  trigger_held_ = input.trigger;
  run_sound();
  draw();
}

// ---- the players ----

void Mps7600::place_bats(const Input& input) {
  // The potentiometer's delay counts from above the field, and can end below it: a bat may leave the field either way.
  const auto line_of = [&](std::size_t player) {
    const int travel = shape_.field_height;
    return std::clamp(input.paddles[player], 0, kPaddleMost) * travel / kPaddleMost - kBatLines / 2;
  };
  bats_ = {};
  const int one = line_of(0);
  const int two = line_of(1);
  switch (game_) {
  case Game::Tennis:
    bats_[0] = {true, Team::A, kRearA, one};
    bats_[1] = {true, Team::B, kRearB, two};
    if (variation_) {
      bats_[2] = {true, Team::A, kFrontA, line_of(2)};
      bats_[3] = {true, Team::B, kFrontB, line_of(3)};
    }
    break;
  case Game::Hockey: {
    // A team's forward stands in the other's half, and one control moves both unless four play.
    const bool forwards = variation_ || !shape_.lone_goalies;
    bats_[0] = {true, Team::A, kRearA, one};
    bats_[1] = {true, Team::B, kRearB, two, false, true};
    bats_[2] = {forwards, Team::A, shape_.forward_a, variation_ ? line_of(2) : one, true};
    bats_[3] = {forwards, Team::B, kFieldWidth - 1 - shape_.forward_a, variation_ ? line_of(3) : two, true, true};
    break;
  }
  case Game::Handball:
    bats_[0] = {true, Team::A, shape_.forward_a, one};
    bats_[1] = {!variation_, Team::B, kRearB, two, false, shape_.split_handball};
    break;
  case Game::Target:
    break;
  }
}

// ---- the ball ----

void Mps7600::serve() {
  phase_ = Phase::Play;
  if (game_ == Game::Target) {
    put_target();
    return;
  }
  if (game_ == Game::Handball && variation_) {
    scores_[1] = 0; // the returns are those of one volley
  }
  returns_ = 0;
  speed_ = kLow;
  half_step_ = false;
  const Bat& bat = bats_[server_ == Team::A ? 0 : 1];
  const bool leftwards = game_ == Game::Handball || server_ == Team::B;
  ball_dx_ = leftwards ? -1 : 1;
  ball_dy_ = (next_random() & 1) != 0 ? kShallow : -kShallow;
  ball_x_ = bat.x + ball_dx_;
  ball_y_ =
      std::clamp(bat.y + (kBatLines - kBallLines) / 2, kBorderLines, shape_.field_height - kBorderLines - kBallLines);
  turn_ = variation_ || server_ == Team::B ? Team::A : Team::B;
}

bool Mps7600::in_goal() const {
  const int third = shape_.field_height / 3;
  return ball_y_ >= third && ball_y_ + kBallLines <= shape_.field_height - third;
}

void Mps7600::play_ball(const Input& input) {
  half_step_ = !half_step_;
  if (speed_ == kLow && half_step_) {
    return;
  }
  ball_y_ += ball_dy_;
  const int lowest = shape_.field_height - kBorderLines - kBallLines;
  if ((ball_y_ <= kBorderLines && ball_dy_ < 0) || (ball_y_ >= lowest && ball_dy_ > 0)) {
    ball_y_ = std::clamp(ball_y_, kBorderLines, lowest);
    ball_dy_ = -ball_dy_;
    start_sound(Sound::Boundary);
  }
  // Dot by dot, so that a fast ball can't jump over a bat.
  for (int step = speed_ == kHigh ? 2 : 1; step > 0; --step) {
    ball_x_ += ball_dx_;
    if (meet_bats(input)) {
      return;
    }
    const bool at_left = ball_x_ <= 1 && ball_dx_ < 0;
    const bool at_right = ball_x_ >= kFieldWidth - 2 && ball_dx_ > 0;
    const bool wall = game_ == Game::Handball ? at_left : game_ == Game::Hockey && (at_left || at_right) && !in_goal();
    if (wall) {
      ball_dx_ = -ball_dx_;
      start_sound(Sound::Boundary);
      return;
    }
    if (ball_x_ <= 0 || ball_x_ >= kFieldWidth - 1) {
      leave_field();
      return;
    }
  }
}

bool Mps7600::meet_bats(const Input& input) {
  for (const Bat& bat : bats_) {
    if (!bat.shown || bat.x != ball_x_ || ball_y_ + kBallLines <= bat.y || ball_y_ >= bat.y + kBatLines) {
      continue;
    }
    if (game_ == Game::Handball) {
      if (ball_dx_ > 0 && bat.team == turn_) {
        return_ball(bat, input);
        return true;
      }
      continue; // a ball on its way to the wall, or not this player's
    }
    const bool homewards = (ball_dx_ < 0) == (bat.team == Team::A);
    if (homewards) {
      return_ball(bat, input);
      return true;
    }
    if (bat.forward) {
      pass_forward(bat);
      return true;
    }
  }
  return false;
}

void Mps7600::return_ball(const Bat& bat, const Input& input) {
  // Five parts of the bat, five angles.
  constexpr std::array<int, 5> kAngles = {-kSteep, -kShallow, 0, kShallow, kSteep};
  const int middle = std::clamp(ball_y_ + kBallLines / 2 - bat.y, 0, kBatLines - 1);
  ball_dx_ = -ball_dx_;
  ball_dy_ = kAngles[static_cast<std::size_t>(middle * 5 / kBatLines)];
  ++returns_;
  const Team towards = bat.team == Team::A ? Team::B : Team::A;
  // In handball the switch is that of the player who returns the ball; alone, team B's.
  const bool amateur = game_ == Game::Handball ? (variation_ || bat.team == Team::B ? input.amateur_b : input.amateur_a)
                                               : (towards == Team::A ? input.amateur_a : input.amateur_b);
  speed_ = returns_ < kMediumAfter ? kLow : returns_ < kHighAfter || amateur ? kMedium : kHigh;
  if (game_ == Game::Handball) {
    if (variation_) {
      scores_[1] = std::min(scores_[1] + 1, kMostShown);
    } else {
      turn_ = towards;
    }
  }
  start_sound(Sound::Player);
}

void Mps7600::pass_forward(const Bat& bat) {
  constexpr std::array<int, 3> kAngles = {-kShallow, 0, kShallow};
  const int middle = std::clamp(ball_y_ + kBallLines / 2 - bat.y, 0, kBatLines - 1);
  ball_dy_ = kAngles[static_cast<std::size_t>(middle * 3 / kBatLines)];
  start_sound(Sound::Player);
}

void Mps7600::leave_field() {
  if (game_ == Game::Handball) {
    // Alone, the left number counts the volleys.
    point(variation_ || turn_ == Team::B ? Team::A : Team::B);
  } else {
    point(ball_x_ <= 0 ? Team::B : Team::A);
  }
}

void Mps7600::point(Team team) {
  int& score = scores_[static_cast<std::size_t>(team)];
  ++score;
  server_ = team;
  phase_ = score >= kWinning ? Phase::Over : Phase::Score;
  wait_ = kServeFrames;
  start_sound(Sound::Score);
}

// ---- the target ----

int Mps7600::next_random() {
  const unsigned bit = (random_ ^ (random_ >> 2) ^ (random_ >> 3) ^ (random_ >> 5)) & 1u;
  random_ = static_cast<std::uint16_t>((random_ >> 1) | (bit << 15));
  return random_;
}

void Mps7600::put_target() {
  target_x_ = next_random() % (kFieldWidth - kTargetWidth);
  target_y_ = next_random() % (shape_.field_height - kTargetLines);
  target_dx_ = (next_random() & 1) != 0 ? 1 : -1;
  target_dy_ = (next_random() & 1) != 0 ? kShallow : -kShallow;
  target_time_ = kTargetFrames;
}

void Mps7600::move_target() {
  const int most_x = kFieldWidth - kTargetWidth;
  const int most_y = shape_.field_height - kTargetLines;
  target_x_ += target_dx_;
  target_y_ += target_dy_;
  bool turned = false;
  if (target_x_ <= 0 || target_x_ >= most_x) {
    target_dx_ = target_x_ <= 0 ? 1 : -1;
    turned = true;
  }
  if (target_y_ <= 0 || target_y_ >= most_y) {
    target_dy_ = target_y_ <= 0 ? kShallow : -kShallow;
    turned = true;
  }
  target_x_ = std::clamp(target_x_, 0, most_x);
  target_y_ = std::clamp(target_y_, 0, most_y);
  if (turned) {
    start_sound(Sound::Boundary);
  }
}

void Mps7600::play_target(const Input& input) {
  if (variation_) {
    move_target();
  } else if (--target_time_ <= 0) {
    put_target();
  }
  if (input.trigger && !trigger_held_) {
    shoot(input);
  }
}

void Mps7600::shoot(const Input& input) {
  // The photocell sees the lit square in a dark picture, and nothing else in the room: the specification has "special
  // logic" against other lights.
  const int x = (kFieldLeft + target_x_) * kDot;
  const int y = (shape_.height - shape_.field_height) / 2 + target_y_;
  const bool hit =
      input.gun_x >= x && input.gun_x < x + kTargetWidth * kDot && input.gun_y >= y && input.gun_y < y + kTargetLines;
  ++scores_[0];
  scores_[1] += hit ? 1 : 0;
  phase_ = scores_[0] >= kShots ? Phase::Over : Phase::Score;
  wait_ = kServeFrames;
  start_sound(Sound::Player);
}

// ---- the sound ----

void Mps7600::start_sound(Sound sound) {
  sound_now_ = sound;
  sound_frames_ = sound == Sound::Score ? 20 : 3;
}

// The specification has three sounds and names neither their pitch nor their length. These are guesses: tones that the
// line counter could give, of 492, 983 and 246 Hz at 60 Hz.
void Mps7600::run_sound() {
  const int half = sound_now_ == Sound::Boundary ? 16 : sound_now_ == Sound::Player ? 8 : 32;
  for (std::size_t line = 0; line < static_cast<std::size_t>(shape_.frame_lines); ++line) {
    if (sound_frames_ == 0) {
      sound_level_ = false;
      sound_line_ = 0;
    } else if (++sound_line_ >= half) {
      sound_line_ = 0;
      sound_level_ = !sound_level_;
    }
    sound_[line] = sound_level_ ? 1 : 0;
  }
}

// ---- the picture ----

// Across in colour clocks and down in lines, from the field's corner; cut off at the picture's edges.
void Mps7600::draw_box(int x, int y, int width, int height, Element element) {
  const int left = std::clamp(x + kFieldLeft * kDot, 0, kWidth);
  const int right = std::clamp(x + width + kFieldLeft * kDot, 0, kWidth);
  const int offset = (shape_.height - shape_.field_height) / 2;
  const int top = std::clamp(y + offset, 0, shape_.height);
  const int bottom = std::clamp(y + height + offset, 0, shape_.height);
  for (int line = top; line < bottom; ++line) {
    const auto row = std::span(picture_).subspan(static_cast<std::size_t>(line * kWidth), kWidth);
    std::fill(row.begin() + left, row.begin() + right, static_cast<std::uint8_t>(element));
  }
}

void Mps7600::draw_digit(int x, int value) {
  int y = kDigitsTop;
  for (std::size_t row = 0; row < shape_.digit_rows.size(); ++row) {
    const int lines = shape_.digit_rows[row];
    const int columns = kDigits[static_cast<std::size_t>(value)][row];
    if (columns == 7) {
      draw_box(x, y, shape_.digit_width, lines, kScore);
    } else {
      if ((columns & 4) != 0) {
        draw_box(x, y, shape_.digit_stroke, lines, kScore);
      }
      if ((columns & 1) != 0) {
        draw_box(x + shape_.digit_width - shape_.digit_stroke, y, shape_.digit_stroke, lines, kScore);
      }
    }
    y += lines;
  }
}

void Mps7600::draw_score() {
  draw_digit(shape_.digits[0], scores_[0] / 10);
  draw_digit(shape_.digits[1], scores_[0] % 10);
  draw_digit(shape_.digits[2], scores_[1] / 10);
  draw_digit(shape_.digits[3], scores_[1] % 10);
}

void Mps7600::draw() {
  picture_.fill(kBlank);
  constexpr int kFieldClocks = kFieldWidth * kDot;
  const int height = shape_.field_height;
  if (game_ == Game::Target) {
    if (phase_ == Phase::Play) {
      draw_box(target_x_ * kDot, target_y_, kTargetWidth * kDot, kTargetLines, kTarget);
    } else {
      draw_score();
    }
    return;
  }

  draw_box(0, 0, kFieldClocks, height, kField);
  draw_box(0, 0, kFieldClocks, kBorderLines, kBorder);
  draw_box(0, height - kBorderLines, kFieldClocks, kBorderLines, kBorder);
  if (shape_.side_borders) {
    draw_box(0, 0, kDot, height, kBorder);
    if (game_ != Game::Handball) {
      draw_box(kFieldClocks - kDot, 0, kDot, height, kBorder);
    }
    if (game_ == Game::Hockey) {
      const int third = height / 3;
      draw_box(0, third, kDot, height - 2 * third, kField);
      draw_box(kFieldClocks - kDot, third, kDot, height - 2 * third, kField);
    }
  }
  if (game_ != Game::Handball || (shape_.handball_line && !variation_)) {
    for (int y = 0; y < height; y += kNetPeriod) {
      draw_box(kNetX * kDot, std::max(y, kBorderLines), kDot,
               std::min(y + kNetPeriod / 2, height) - std::max(y, kBorderLines), kNet);
    }
  }
  if (phase_ != Phase::Play) {
    draw_score();
  }
  for (const Bat& bat : bats_) {
    if (!bat.shown) {
      continue;
    }
    const Element element = bat.team == Team::A ? kPlayerA : kPlayerB;
    if (bat.split) { // so that a black-and-white set can tell the teams apart: 2 lines, 8 and 2
      draw_box(bat.x * kDot, bat.y, kDot, 2, element);
      draw_box(bat.x * kDot, bat.y + 4, kDot, 8, element);
      draw_box(bat.x * kDot, bat.y + 14, kDot, 2, element);
    } else {
      draw_box(bat.x * kDot, bat.y, kDot, kBatLines, element);
    }
  }
  if (phase_ == Phase::Play) {
    draw_box(ball_x_ * kDot, ball_y_, kDot, kBallLines, kBall);
  }
}

// ---- state ----

std::uint8_t Mps7600::peek(std::size_t index) const {
  const std::array<int, kRegisters> values = {scores_[0],
                                              scores_[1],
                                              static_cast<int>(phase_),
                                              wait_,
                                              returns_,
                                              speed_,
                                              game_ == Game::Target ? target_x_ : ball_x_,
                                              game_ == Game::Target ? target_y_ : ball_y_,
                                              game_ == Game::Target ? target_dx_ : ball_dx_,
                                              game_ == Game::Target ? target_dy_ : ball_dy_,
                                              static_cast<int>(server_),
                                              static_cast<int>(turn_)};
  return index < values.size() ? static_cast<std::uint8_t>(values[index]) : std::uint8_t{0};
}

void Mps7600::sync_state(emu::StateArchive& archive) {
  archive.section("mps7600", 1, [&] {
    archive.sync("game", game_);
    archive.sync("variation", variation_);
    archive.sync("phase", phase_);
    archive.sync("wait", wait_);
    archive.sync("server", server_);
    archive.sync("turn", turn_);
    archive.sync_array("scores", std::span(scores_));
    archive.sync("returns", returns_);
    archive.sync("ball_x", ball_x_);
    archive.sync("ball_y", ball_y_);
    archive.sync("ball_dx", ball_dx_);
    archive.sync("ball_dy", ball_dy_);
    archive.sync("speed", speed_);
    archive.sync("half_step", half_step_);
    archive.sync("target_x", target_x_);
    archive.sync("target_y", target_y_);
    archive.sync("target_dx", target_dx_);
    archive.sync("target_dy", target_dy_);
    archive.sync("target_time", target_time_);
    archive.sync("random", random_);
    archive.sync("reset_held", reset_held_);
    archive.sync("serve_held", serve_held_);
    archive.sync("trigger_held", trigger_held_);
    archive.sync("sound", sound_now_);
    archive.sync("sound_frames", sound_frames_);
    archive.sync("sound_line", sound_line_);
    archive.sync("sound_level", sound_level_);
  });
  if (archive.is_reading()) {
    // a damaged state must not index outside the digits
    scores_[0] = std::clamp(scores_[0], 0, kMostShown);
    scores_[1] = std::clamp(scores_[1], 0, kMostShown);
  }
}

} // namespace vitrine::devices
