// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// General Instrument's AY-3-8500 / AY-3-8500-1 "Ball & Paddle" one-chip TV game (1976), and the AY-3-8550 /
// AY-3-8550-1 that add horizontal bat motion. Written from General Instrument's 1978 data book, "Ball & Paddle"
// pages 4-15 (AY-3-8500) and 16-24 (AY-3-8550); every figure is the data sheet's, and where it is silent the choice
// is listed in README.md.
//
// Time is the 2.012160 MHz clock: 128 clocks a line (64 us), 312 lines a frame (39,936 clocks) on the 625-line part
// and 262 lines (33,536 clocks) on the 525-line one. The caller sets the input pins as the machine's switches and
// paddles do, calls clock() once a clock to advance the chip and get the output pins as bits, and sync_state()
// saves everything that changes.
class Ay38500 {
public:
  enum class Lines : std::uint8_t { k625, k525 }; // AY-3-85x0 and AY-3-85x0-1
  enum class Game : std::uint8_t {              // pins 18 to 23, the pin grounded
    kRifle1 = 0,
    kRifle2,
    kTennis,
    kSoccer,
    kSquash,
    kPractice,
  };

  // The output pins, as the bits of the value clock() returns: a set bit is a high (logic 1) output.
  static constexpr std::uint8_t kSyncBit = 0x01;        // pin 16
  static constexpr std::uint8_t kBallBit = 0x02;        // pin 6 (the target of the rifle games too, see README)
  static constexpr std::uint8_t kLeftPlayerBit = 0x04;  // pin 10
  static constexpr std::uint8_t kRightPlayerBit = 0x08; // pin 9
  static constexpr std::uint8_t kScoreFieldBit = 0x10;  // pin 24: score and field on the 8500, field on the 8550
  static constexpr std::uint8_t kSoundBit = 0x20;       // pin 3
  static constexpr std::uint8_t kCompositeBit = 0x40;   // pin 28, AY-3-8550 only

  // The clock and the raster (figure 1, page 7; 8550 figure 3, page 19).
  static constexpr int kClockHz = 2'012'160;
  static constexpr int kClocksPerLine = 128; // 64 us
  static constexpr int kLines625 = 312;
  static constexpr int kLines525 = 262;

  // Horizontal positions in clocks (one clock is 0.5 us) from the start of the line.
  static constexpr int kRetraceClock = 116;       // 58 us: the line's retrace
  static constexpr int kSyncClock = 116;          // the 4 us sync pulse, at the start of the retrace
  static constexpr int kSyncClocks = 8;
  static constexpr int kFieldLeftClock = 27;      // 13.5 us
  static constexpr int kFieldRightClock = 99;     // 49.5 us
  static constexpr int kCentreLineClock = 63;     // 31.5 us
  static constexpr int kLeftGoalkeeperClock = 29; // 14.5 us
  static constexpr int kLeftForwardClock = 45;    // 22.5 us
  static constexpr int kRightForwardClock = 81;   // 40.5 us
  static constexpr int kSquashLeftClock625 = 79;  // 39.5 us on the 8500
  static constexpr int kSquashRightClock625 = 81; // 40.5 us on the 8500
  static constexpr int kSquashLeftClock8550 = 81; // 40.5 us on the 8550
  static constexpr int kSquashRightClock8550 = 83; // 41.5 us on the 8550
  static constexpr int kRightGoalkeeperClock = 97; // 48.5 us
  static constexpr int kScoreLeftClock = 48;      // 24.0 us: the left player's two digits
  static constexpr int kScoreRightClock = 66;     // 33.0 us: the right player's two digits
  static constexpr int kScoreWidth = 10;          // 5.0 us
  static constexpr int kDigitWidth = 5;           // 2.5 us
  static constexpr int kBatWidth = 1;             // 0.5 us
  static constexpr int kBallWidth = 2;            // 1.0 us
  static constexpr int kTargetWidth = 5;          // 2.5 us
  static constexpr int kFieldMarkWidth = 1;       // 0.5 us

  // Vertical positions in lines (figure 1).
  //   625 lines: boundary 44-45, scores from 50 every 6, goal 96-222, boundary 274-275, blanking from 306
  //   525 lines: boundary 42-43, scores from 48 every 4, goal 82-192, boundary 232-233, blanking from 258
  static constexpr int kBlankLine625 = 306, kBlankLine525 = 258;
  static constexpr int kTopBoundary625 = 44, kTopBoundary525 = 42;
  static constexpr int kBottomBoundary625 = 274, kBottomBoundary525 = 232;
  static constexpr int kGoalTop625 = 96, kGoalTop525 = 82;
  static constexpr int kGoalBottom625 = 222, kGoalBottom525 = 192;
  static constexpr int kScoreStart625 = 50, kScoreStart525 = 48;
  static constexpr int kScorePitch625 = 6, kScorePitch525 = 4;
  static constexpr int kScoreBands = 5;
  static constexpr int kBatHeightLarge = 28, kBatHeightSmall = 14;
  static constexpr int kBallHeight = 5;
  static constexpr int kTargetHeight = 14;

  // The horizontal range a bat may move in when the 8550's horizontal motion is selected: its own half of the
  // net. The bats' left edges, in clocks.
  static constexpr int kLeftHalfMinClock = 28, kLeftHalfMaxClock = 62;
  static constexpr int kRightHalfMinClock = 64, kRightHalfMaxClock = 98;
  static constexpr int kHorizontalMax = 1000;

  // Sounds: the 32 ms pulses, their cycles from the clock (pin functions, page 6: 488, 976 and 1950 Hz).
  static constexpr int kSoundBoundaryPeriod = 4128; // 487.44 Hz
  static constexpr int kSoundHitPeriod = 2064;      // 974.88 Hz
  static constexpr int kSoundScorePeriod = 1032;    // 1949.77 Hz
  static constexpr int kSoundClocks = 64'512;       // 504 lines: 32.06 ms
  // The target is blanked for a short period after a hit (page 11, no length given): the hit tone's two fields.
  static constexpr int kTargetBlankFrames = 2;

  Ay38500(Lines lines, bool two_axis);

  // ---- power and reset ----
  void power_on();
  void reset_game(); // pin 25: the score counters cleared, a new game started

  // ---- the input pins ----
  void set_game(Game game); // grounding one of pins 18-23
  [[nodiscard]] static Game game_from_pins(std::uint8_t grounded);
  void set_bat_size(bool large);         // pin 13: high is 28 lines, low is 14
  void set_ball_speed(bool fast);        // pin 7: low is fast (1 us a frame)
  void set_four_angles(bool four);       // pin 5: low is four angles
  void set_automatic_serve(bool auto_serve); // pin 8: low is automatic serving; high waits for a serve pulse
  void set_serve(bool pressed);          // pin 8 momentarily to Vss: serves when waiting
  void set_reset(bool pressed);          // pin 25 momentarily to Vss
  void set_shot(bool pressed);           // pin 26
  void set_hit(bool pressed);            // pin 27
  void set_bat_lines(int left, int right); // pins 11, 12: the bat's top line, latched once a frame
  // Pins 14, 15 (AY-3-8550 only): the bat's horizontal position, 0 at the left of its half to kHorizontalMax.
  void set_bat_horizontal(int left, int right);
  void set_horizontal_motion(bool enabled); // pin 1: low enables the horizontal controls

  // ---- time ----
  // Advances one clock and returns the output pins during it.
  std::uint8_t clock();
  // One line of 128 clocks into `pins`.
  void render_line(std::uint8_t* pins);

  // ---- what the chip is doing (for tests and the machine's picture) ----
  [[nodiscard]] Lines lines() const { return lines_; }
  [[nodiscard]] bool two_axis() const { return two_axis_; }
  [[nodiscard]] int lines_per_frame() const { return lines_ == Lines::k625 ? kLines625 : kLines525; }
  [[nodiscard]] int line() const { return line_; }
  [[nodiscard]] int clock_in_line() const { return clock_; }
  [[nodiscard]] int blank_line() const { return lines_ == Lines::k625 ? kBlankLine625 : kBlankLine525; }
  [[nodiscard]] int top_boundary() const { return lines_ == Lines::k625 ? kTopBoundary625 : kTopBoundary525; }
  [[nodiscard]] int bottom_boundary() const { return lines_ == Lines::k625 ? kBottomBoundary625 : kBottomBoundary525; }
  [[nodiscard]] int goal_top() const { return lines_ == Lines::k625 ? kGoalTop625 : kGoalTop525; }
  [[nodiscard]] int goal_bottom() const { return lines_ == Lines::k625 ? kGoalBottom625 : kGoalBottom525; }
  [[nodiscard]] int score_start() const { return lines_ == Lines::k625 ? kScoreStart625 : kScoreStart525; }
  [[nodiscard]] int score_pitch() const { return lines_ == Lines::k625 ? kScorePitch625 : kScorePitch525; }
  [[nodiscard]] int bat_height() const { return bat_large_ ? kBatHeightLarge : kBatHeightSmall; }
  [[nodiscard]] Game game() const { return game_; }
  [[nodiscard]] int left_score() const { return left_score_; }
  [[nodiscard]] int right_score() const { return right_score_; }
  [[nodiscard]] bool game_over() const { return game_over_; }
  [[nodiscard]] bool waiting_serve() const { return waiting_serve_; }
  [[nodiscard]] bool ball_live() const { return ball_live_; }
  [[nodiscard]] int ball_clock() const { return ball_clock_; }
  [[nodiscard]] int ball_line() const { return ball_line_; }
  [[nodiscard]] int ball_dx() const { return ball_dx_; }
  [[nodiscard]] int ball_dy() const { return ball_dy_; }
  [[nodiscard]] int shots() const { return shots_; }
  [[nodiscard]] int hits() const { return hits_; }
  [[nodiscard]] int target_clock() const { return target_clock_; }
  [[nodiscard]] int target_line() const { return target_line_; }
  [[nodiscard]] bool target_visible() const { return target_live_ && target_blank_ == 0; }
  [[nodiscard]] bool target_under(int clock, int line) const;
  [[nodiscard]] bool sound_on() const { return sound_clocks_ > 0; }
  [[nodiscard]] int sound_kind() const { return sound_kind_; }
  [[nodiscard]] bool sound_high() const { return sound_high_; }
  // For tests: loads the counters without playing to them.
  void set_scores(int left, int right);

  void sync_state(emu::StateArchive& archive);

private:
  enum class Turn : std::uint8_t { kRight = 0, kLeft = 1 };
  enum class Tone : std::uint8_t { kOff = 0, kBoundary = 1, kHit = 2, kScore = 3 };

  [[nodiscard]] std::uint8_t pin_bits() const;
  void advance();
  void end_of_frame();
  void process_edges();

  // Game rules.
  void step_ball();
  void begin_serve(int direction);
  void launch_ball(int direction);
  void award_score(bool to_left);
  void start_tone(Tone tone);
  void bounce_vertical();
  [[nodiscard]] bool bat_hits(int bat_clock, int bat_line, int old_ball_clock, int old_ball_line) const;
  void bat_hit(int bat_clock, int bat_line, int direction);
  [[nodiscard]] int horizontal_step() const { return ball_fast_ ? 2 : 1; }
  [[nodiscard]] int shallow_step() const { return ball_fast_ ? 2 : 1; }
  [[nodiscard]] int steep_step() const { return ball_fast_ ? 5 : 3; }
  [[nodiscard]] int quarter_of(int bat_line) const;
  [[nodiscard]] int random_bit();
  [[nodiscard]] int random_value();

  // Rifle games.
  void reset_target();
  void step_target();
  void serve_target();
  [[nodiscard]] int target_min_clock() const { return kFieldLeftClock + 1; }
  [[nodiscard]] int target_max_clock() const { return kFieldRightClock - kTargetWidth; }
  [[nodiscard]] int target_min_line() const { return top_boundary() + 2; }
  [[nodiscard]] int target_max_line() const { return bottom_boundary() - 1 - (kTargetHeight - 1); }

  // The picture.
  [[nodiscard]] bool field_on() const;
  [[nodiscard]] bool score_on(bool left) const;
  [[nodiscard]] bool bat_at(int bat_clock, int bat_line, int height) const;
  [[nodiscard]] bool score_digit_on(int score, int digit, int column, int band) const;
  [[nodiscard]] int clock_of_bat(int base, bool left_player, bool moves, bool left_half) const;
  [[nodiscard]] bool left_bat_on() const;
  [[nodiscard]] bool right_bat_on() const;
  [[nodiscard]] bool ball_on() const;
  [[nodiscard]] bool target_on() const;
  [[nodiscard]] int clamped_bat_line(int line) const;
  [[nodiscard]] int squash_left_clock() const;
  [[nodiscard]] int squash_right_clock() const;

  // Switch and pin state.
  Lines lines_ = Lines::k625;
  bool two_axis_ = false;
  Game game_ = Game::kTennis;
  bool bat_large_ = true;
  bool ball_fast_ = false;
  bool four_angles_ = false;
  bool automatic_serve_ = true;
  bool serve_pressed_ = false;
  bool serve_was_ = false;
  bool reset_pressed_ = false;
  bool reset_was_ = false;
  bool shot_pressed_ = false;
  bool shot_was_ = false;
  bool hit_pressed_ = false;
  bool hit_was_ = false;
  bool horizontal_motion_ = false;
  int left_bat_line_ = 0;
  int right_bat_line_ = 0;
  int left_horizontal_ = kHorizontalMax / 2;
  int right_horizontal_ = kHorizontalMax / 2;

  // Raster.
  int line_ = 0;
  int clock_ = 0;

  // The game.
  int left_score_ = 0;
  int right_score_ = 0;
  bool game_over_ = false;
  bool waiting_serve_ = false;
  int serve_direction_ = 1;
  bool ball_live_ = false;
  int ball_clock_ = 0;
  int ball_line_ = 0;
  int ball_dx_ = 0;
  int ball_dy_ = 0;
  Turn turn_ = Turn::kRight;

  // The rifle games.
  int shots_ = 0;
  int hits_ = 0;
  bool target_live_ = false;
  int target_blank_ = 0;
  int target_clock_ = 0;
  int target_line_ = 0;
  int target_dx_ = 1;
  int target_dy_ = 1;

  // The sound pin.
  int sound_kind_ = 0; // Tone
  int sound_clocks_ = 0;
  int sound_half_period_ = 0;
  int sound_phase_ = 0;
  bool sound_high_ = false;

  // The chip's own arbitrary choices (serve direction and angle, the target's bounces): a seeded generator kept
  // in the state.
  std::uint16_t random_ = 0xACE1;
};

} // namespace vitrine::devices
