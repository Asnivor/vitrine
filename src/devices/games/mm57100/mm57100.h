// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// National Semiconductor's MM57100 TV Game Circuit of 1976: tennis, hockey and handball in colour, on one chip.
//
// Its behaviour is written from the data sheet in National's MOS/LSI Databook of 1977, pages 4-37 to 4-47 ("the data
// sheet" below). No die has been read, so what the sheet leaves open is a guess, and marked as one; the README lists
// them. Time goes in frames and lines: run_frame() plays one frame.
class Mm57100 {
public:
  enum class Game : std::uint8_t { Tennis, Hockey, Handball, Count };

  // What the video and chroma pins give together, by the names of the data sheet's Table I.
  enum Colour : std::uint8_t {
    kLightBlue,
    kDarkBlue,
    kLightCyan,
    kDarkCyan,
    kLightYellow,
    kDarkYellow,
    kLightOrange,
    kColours
  };

  static constexpr int kLineClocks = 65; // of 1.0227 MHz: a line of 63.557 us
  static constexpr int kFrameLines = 262;
  static constexpr int kFirstLine = 20; // lines 1 to 20 are blanked
  static constexpr int kWidth = 55;     // clocks between two horizontal blankings
  static constexpr int kHeight = kFrameLines - kFirstLine;
  static constexpr int kPaddleMost = 255;

  struct Input {
    int left = 0; // the potentiometers, 0 (top) to kPaddleMost
    int right = 0;
    bool select = false;
    bool reset = false;
  };

  Mm57100() { power_on(); }

  void power_on();
  void run_frame(const Input& input);

  [[nodiscard]] Game game() const { return game_; }
  [[nodiscard]] std::span<const std::uint8_t> picture() const { return picture_; }
  // The audio pin on each line of the frame.
  [[nodiscard]] std::span<const std::uint8_t> sound() const { return sound_; }

  // For tests and the memory view: what the chip keeps.
  static constexpr std::size_t kRegisters = 12;
  [[nodiscard]] std::uint8_t peek(std::size_t index) const;

  void sync_state(emu::StateArchive& archive);

private:
  enum class Phase : std::uint8_t { Score, Play, Over };
  enum Side : std::size_t { kLeft, kRight };

  void new_game();
  void size_bats(const Input& input);
  void move_forwards();
  void serve();
  void play_ball();
  void step_across();
  bool meet_bat(Side side);
  bool meet_forwards();
  void point(Side side);
  void strike();
  void run_sound();
  void draw();
  void draw_box(int x, int y, int width, int height, Colour colour);
  void draw_score(Side side);
  void draw_digit(int x, int value, Colour colour);
  [[nodiscard]] int bat_lines(Side side) const;
  [[nodiscard]] int bat_top(Side side) const;
  [[nodiscard]] int bat_x(Side side) const;
  [[nodiscard]] bool bat_shown(Side side) const;
  [[nodiscard]] int next_random();

  Game game_ = Game::Tennis;
  Phase phase_ = Phase::Score;
  int wait_ = 0; // frames until the serve
  std::array<int, 2> scores_{};
  std::array<int, 2> sizes_{};   // 0 large, 1 medium, 2 small
  std::array<int, 2> middles_{}; // of the bats, in lines of the field
  std::uint8_t server_ = kLeft;
  std::uint8_t turn_ = kLeft; // handball: whose bat is on the screen
  int hits_ = 0;

  int ball_x_ = 0; // clocks and lines of the field
  int ball_y_ = 0;
  int ball_dx_ = 1;
  int ball_dy_ = 0;
  bool half_step_ = false; // at the first speed the ball goes across on every second frame

  int forwards_y_ = 0;
  int forwards_dy_ = 1;

  int strike_line_ = 0;  // where in this frame the ball struck something, or 0
  int sound_frames_ = 0; // full frames of sound still to come
  bool select_held_ = false;
  bool reset_held_ = false;
  std::uint16_t random_ = 1;

  std::array<std::uint8_t, static_cast<std::size_t>(kWidth) * kHeight> picture_{};
  std::array<std::uint8_t, kFrameLines> sound_{};
};

} // namespace vitrine::devices
