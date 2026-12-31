// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2001-2016 Ian Collier, Russell Marks, Philip Kendall
// Copyright (C) 2026 Vitrine contributors
// Derived from: Fuse @ be08653c4b
//               printer.c (the ZX Printer: printer_zxp_read and printer_zxp_write, after Ian Collier's xz80),
// GPL-2.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::devices {

// Sinclair's ZX Printer (1981): 256 dots across aluminium-coated paper, burnt by a stylus on a belt. It answers any
// port with A2 low (&FB is the ROM's).
// - **Written:** bit 2 stops the motor (0 runs it); bit 1 runs it slowly; bit 7 powers the stylus, burning a dot
//   wherever it passes until the next write.
// - **Read:** bit 0 the encoder (1 once the stylus has reached the next dot: the ROM waits for it before writing
//   each), bit 6 low (a printer is there), bit 7 high as a stylus reaches the paper (the start of a line).
// The stylus crosses a line in 384 dot times, of which the paper is 256, from dot time 64: a dot time is 440 T-states
// slowly, 220 fast (Fuse's). Rows of dots are kept as they are finished, 32 bytes each, high bit leftmost.
//
// Beyond Fuse: a dot the stylus was on for long enough is burnt even if it went off before the dot ended (Fuse takes
// a dot's state from the stylus as the dot ends). The ROM's COPY and LPRINT turn the stylus off about 160 T-states
// after burning a line's last dot, as they set the next line's speed, and Fuse loses that dot; the ROM's lag into the
// dot after an ordinary one (its poll of the encoder, slowed by contended I/O: under 100 T-states) stays below
// kBurnCycles.
class ZxPrinter {
public:
  static constexpr int kWidth = 256;
  static constexpr std::size_t kRowBytes = kWidth / 8;
  static constexpr std::size_t kRowsRoom = 1024; // rows a frame can finish (Fuse's 400 frames of blank paper, and more)
  static constexpr std::size_t kTextRoom = 2 * kRowBytes + 1; // a line of text at its longest
  static constexpr int kSpectrumDotCycles = 440; // at 3.5 MHz
  static constexpr std::int64_t kBurnCycles = 120; // the stylus on this long in a dot burns it

  // `slow_dot_cycles`: the cycles of the machine's clock that the stylus takes over a dot when it runs slowly
  explicit ZxPrinter(std::int64_t frame_length, int slow_dot_cycles = kSpectrumDotCycles);

  static constexpr bool decodes(std::uint16_t port) { return (port & 0x0004) == 0; }
  [[nodiscard]] std::uint8_t read(std::int64_t now) const;
  void write(std::uint8_t value, std::int64_t now);
  void reset(std::int64_t now) { write(0x04, now); } // the motor stopped (Fuse's; the line so far printed)

  // the rows finished since clear_printed(), kRowBytes each
  [[nodiscard]] std::span<const std::uint8_t> printed() const { return printed_; }
  // the lines of text among them, in UTF-8: for the user alone, and no part of the state
  [[nodiscard]] std::span<const char> printed_text() const { return printed_text_; }
  void clear_printed() {
    printed_.clear();
    printed_text_.clear();
  }
  [[nodiscard]] bool running() const { return speed_ != 0; }

  // where the machine's characters are, from code 0 on, and how to read them; without it there is no text
  using CharacterAddress = std::function<std::uint16_t()>;
  using CharacterRead = std::function<std::uint8_t(std::uint16_t)>;
  void set_character_source(CharacterAddress address, CharacterRead read) {
    character_address_ = std::move(address);
    character_read_ = std::move(read);
  }

  void sync_state(emu::StateArchive& ar);

private:
  [[nodiscard]] int dot_reached(std::int64_t now, int cycles_per_dot) const;
  void output_line();
  void read_text();
  void fill(int from, int to); // dots [from, to) as the stylus was over them

  std::int64_t frame_length_;
  int slow_dot_cycles_;
  int speed_ = 0;          // 0 stopped, 1 slow, 2 fast
  int new_speed_ = 0;      // a change of speed asked for mid-line, taken at the next line (0: none)
  std::int64_t start_ = 0; // the cycle the current line's dot time -64 began
  bool stylus_ = false;
  int pixel_ = -1; // the dot reached at the last write
  int burnt_ = -1; // a dot of this line already burnt, whatever the stylus does for the rest of it (-1: none)
  std::int64_t on_since_ = 0; // when the stylus last went on
  std::array<std::uint8_t, kWidth> line_{};
  std::array<std::array<std::uint8_t, kRowBytes>, 8> text_rows_{}; // of the line of text being printed
  std::size_t text_row_ = 0;
  std::vector<std::uint8_t> printed_;
  std::vector<char> printed_text_;
  CharacterAddress character_address_;
  CharacterRead character_read_;
};

} // namespace vitrine::devices
