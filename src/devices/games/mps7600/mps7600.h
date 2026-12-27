// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// MOS Technology's Video Game Array with the program "001": tennis, hockey, handball and a target for a light gun, as
// the 28-pin MPS 7600-001 (60 Hz), and the MPS 7601-001 and M5601 (50 Hz) that Commodore's consoles have.
//
// The chip is a small processor with 512 words of ROM beside picture generators. Nobody has read that ROM, so this is
// its behaviour, from MOS's specification (MPS 7600-001, preliminary, revision 1, June 1976: "the specification" below)
// and, for sizes and places, from captures of three consoles. The README says which figure comes from where.
//
// Time goes in frames and lines. run_frame() plays one frame: the switches and controls are read, the ball moves, the
// picture is drawn as elements for the console's colour circuits, and the sound pin's level is given for each line.
class Mps7600 {
public:
  enum class Mask : std::uint8_t { Mps7600, Mps7601, M5601 };
  enum class Game : std::uint8_t { Tennis, Hockey, Handball, Target };

  // What lies under a dot. The console gives each its colour: the chip has a video pin for each team, and one for the
  // ball, the background and the score.
  enum Element : std::uint8_t { kBlank, kField, kBorder, kNet, kPlayerA, kPlayerB, kBall, kScore, kTarget, kElements };

  static constexpr std::size_t kPlayers = 4;
  static constexpr int kPaddleMost = 255;
  static constexpr int kWidth = 176; // dots of one colour clock (half of the chip's own dots)
  static constexpr int kMostLines = 312;
  static constexpr int kMostHeight = 288;

  struct Input {
    Game game = Game::Tennis;
    bool variation = false; // GV closed: four players; handball for one; a target that moves
    bool manual = false;    // A/M closed: the Serve button serves
    bool amateur_a = false; // A/EA and A/EB closed: no high speed towards that team
    bool amateur_b = false;
    bool reset = false; // the buttons
    bool serve = false;
    bool trigger = false;
    std::array<int, kPlayers> paddles{}; // 0 (top) to kPaddleMost
    int gun_x = -1;                      // the dot and line of the picture that the gun looks at; negative: at none
    int gun_y = -1;
  };

  explicit Mps7600(Mask mask);

  void power_on();
  void run_frame(const Input& input);

  [[nodiscard]] int height() const { return shape_.height; }
  [[nodiscard]] int frame_lines() const { return shape_.frame_lines; }
  [[nodiscard]] Game game() const { return game_; }
  [[nodiscard]] std::span<const std::uint8_t> elements() const {
    return std::span(picture_).first(static_cast<std::size_t>(kWidth * shape_.height));
  }
  // The sound pin on each line of the frame.
  [[nodiscard]] std::span<const std::uint8_t> sound() const {
    return std::span(sound_).first(static_cast<std::size_t>(shape_.frame_lines));
  }

  // For tests and the memory view: what the frame processor keeps.
  static constexpr std::size_t kRegisters = 12;
  [[nodiscard]] std::uint8_t peek(std::size_t index) const;

  void sync_state(emu::StateArchive& archive);

private:
  // What differs in the picture of the three masks. Places across are in half dots, down in lines of the field.
  struct Shape {
    int frame_lines;
    int height;       // lines drawn
    int field_height; // with its borders
    int forward_a;    // the dot of team A's forward, in the right half
    std::array<int, 4> digits;
    int digit_width;
    int digit_stroke;
    std::array<int, 5> digit_rows;
    bool lone_goalies; // hockey for two shows no forwards
    bool side_borders;
    bool handball_line;  // the net's line in handball for two
    bool split_handball; // the second player's bat is broken in handball too
  };
  enum class Phase : std::uint8_t { Score, Play, Over };
  enum class Team : std::uint8_t { A, B };
  struct Bat {
    bool shown = false;
    Team team = Team::A;
    int x = 0; // in dots
    int y = 0; // in lines, the top
    bool forward = false;
    bool split = false;
  };
  enum class Sound : std::uint8_t { None, Boundary, Player, Score };

  static const Shape& shape_of(Mask mask);

  void new_game();
  void place_bats(const Input& input);
  void serve();
  void play_ball(const Input& input);
  bool meet_bats(const Input& input);
  void return_ball(const Bat& bat, const Input& input);
  void pass_forward(const Bat& bat);
  void leave_field();
  void point(Team team);
  void play_target(const Input& input);
  void put_target();
  void move_target();
  void shoot(const Input& input);
  void start_sound(Sound sound);
  void run_sound();
  void draw();
  void draw_box(int x, int y, int width, int height, Element element);
  void draw_score();
  void draw_digit(int x, int value);
  [[nodiscard]] int next_random();
  [[nodiscard]] bool in_goal() const;

  Shape shape_;
  Game game_ = Game::Tennis;
  bool variation_ = false;
  Phase phase_ = Phase::Score;
  int wait_ = 0; // frames until the next serve
  Team server_ = Team::A;
  Team turn_ = Team::A; // handball: who must return the ball
  std::array<int, 2> scores_{};
  int returns_ = 0; // in this volley

  int ball_x_ = 0; // dots
  int ball_y_ = 0; // lines
  int ball_dx_ = 0;
  int ball_dy_ = 0;
  int speed_ = 0;
  bool half_step_ = false; // at low speed the ball moves on every second frame

  int target_x_ = 0;
  int target_y_ = 0;
  int target_dx_ = 0;
  int target_dy_ = 0;
  int target_time_ = 0;

  std::uint16_t random_ = 1;
  bool reset_held_ = false;
  bool serve_held_ = false;
  bool trigger_held_ = false;

  Sound sound_now_ = Sound::None;
  int sound_frames_ = 0;
  int sound_line_ = 0;
  bool sound_level_ = false;

  std::array<Bat, kPlayers> bats_{};
  std::array<std::uint8_t, static_cast<std::size_t>(kWidth) * kMostHeight> picture_{};
  std::array<std::uint8_t, kMostLines> sound_{};
};

} // namespace vitrine::devices
