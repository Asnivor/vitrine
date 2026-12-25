// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace vitrine::devices {

// A video terminal of 24 lines of 80 characters, as sold beside computers without a screen of their own. It isn't one
// maker's circuit: it acts on the characters it is sent as one of three families did, and has a font of our own.
//
// The computer's side is receive() and take(). What a key sends is the machine's to say: it calls send().
class AsciiTerminal {
public:
  enum class Type : std::uint8_t {
    kAdm3a,     // Lear Siegler's ADM-3A: control characters and ESC = row column
    kTelevideo, // TeleVideo's 912 and 920, which add clearing, inserting and dim characters to that
    kVt52,      // Digital's VT52, with the additions of the terminals that followed it (Heath's H19)
  };

  static constexpr int kColumns = 80;
  static constexpr int kRows = 24;
  static constexpr int kCellWidth = 8;
  static constexpr int kCellHeight = 10;
  static constexpr int kWidth = kColumns * kCellWidth;
  static constexpr int kHeight = kRows * kCellHeight;

  // What a cell of the screen can have beside its character.
  static constexpr std::uint8_t kDim = 0x01;
  static constexpr std::uint8_t kReverse = 0x02;

  enum class Arrow : std::uint8_t { kUp, kDown, kRight, kLeft };

  // The dark, dim and bright colours of a picture.
  using Inks = std::array<std::uint32_t, 3>;

  explicit AsciiTerminal(Type type) : type_(type) { reset(); }

  // As when it is switched on: an empty screen.
  void reset();

  // A character from the computer. The top bit is ignored.
  void receive(std::uint8_t character);

  // ---- the keyboard ----
  void send(std::uint8_t character);
  // An arrow key, as this type of terminal sends it.
  void send_arrow(Arrow arrow);
  [[nodiscard]] bool has_output() const { return queued_ != 0; }
  // The next character for the computer, the terminal's own answers among them.
  std::optional<std::uint8_t> take();

  // Whether the bell has rung since the last call.
  [[nodiscard]] bool take_bell();

  // ---- the screen ----
  // The picture, kWidth by kHeight dots, into rows that are `stride` dots apart.
  void draw(std::uint32_t* pixels, std::ptrdiff_t stride, const Inks& inks, bool cursor_shown) const;
  [[nodiscard]] char character(int row, int column) const { return static_cast<char>(cell(row, column).character); }
  [[nodiscard]] std::uint8_t attributes(int row, int column) const { return cell(row, column).attributes; }
  [[nodiscard]] int row() const { return row_; }
  [[nodiscard]] int column() const { return column_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Cell {
    std::uint8_t character = ' ';
    std::uint8_t attributes = 0;
  };
  // What the next character is part of.
  enum class Expect : std::uint8_t { kText, kCommand, kRow, kColumn, kIgnored };

  static constexpr std::size_t kQueueSize = 32;

  static std::size_t place(int row, int column) { return static_cast<std::size_t>(row * kColumns + column); }
  [[nodiscard]] const Cell& cell(int row, int column) const { return cells_[place(row, column)]; }

  void control(std::uint8_t code);
  void command(std::uint8_t code);
  void command_televideo(std::uint8_t code);
  void command_vt52(std::uint8_t code);
  void put(std::uint8_t character);
  void line_feed();
  void reverse_line_feed();
  void home() { row_ = column_ = 0; }
  // Clears the cells from one place up to, not with, another.
  void clear(std::size_t from, std::size_t to);
  void clear_all();
  void clear_to_line_end() { clear(place(row_, column_), place(row_ + 1, 0)); }
  void clear_to_screen_end() { clear(place(row_, column_), cells_.size()); }
  void insert_line(int row);
  void delete_line(int row);
  void insert_character();
  void delete_character();

  Type type_;
  std::array<Cell, static_cast<std::size_t>(kRows) * kColumns> cells_{};
  int row_ = 0;
  int column_ = 0;
  std::uint8_t attributes_ = 0; // of the characters to come
  Expect expect_ = Expect::kText;
  int new_row_ = 0;
  bool bell_ = false;
  std::array<std::uint8_t, kQueueSize> queue_{};
  std::uint32_t first_ = 0;
  std::uint32_t queued_ = 0;
};

// The terminal's bell: a short tone, of a pitch and length that a machine's own beeper may change.
class TerminalBell {
public:
  explicit TerminalBell(std::int64_t cpu_hz, int hertz = 800, int milliseconds = 200)
      : half_wave_(cpu_hz / (hertz * 2)), length_(cpu_hz * milliseconds / 1000) {}

  void set_volume(int volume) { speaker_.set_volume(volume); }
  void ring(std::int64_t now) {
    if (now >= ends_at_) {
      next_edge_ = now;
    }
    ends_at_ = now + length_;
  }
  // Sounds up to `now`; the synth's frame started at `frame_start`.
  void run_to(std::int64_t now, std::int64_t frame_start, StereoSynth& out);

  void sync_state(emu::StateArchive& archive);

private:
  std::int64_t half_wave_;
  std::int64_t length_;
  std::int64_t next_edge_ = 0;
  std::int64_t ends_at_ = 0;
  OneBitBeeper speaker_{"terminal"};
};

} // namespace vitrine::devices
