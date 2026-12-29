// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/luxor/abc1600_v.cpp (BSD-3-Clause, Curt Coder), for the mover's registers, the order of
// its steps, how its three PROMs are addressed and how the 6845's address reaches the video memory
// Modifications: written anew as a part of Vitrine's; a move is done at once and only its length is timed
#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::abc1600 {

// The ABC 1600's picture board: a video memory of 16-bit words, 1024 dots to a line of which the monitor shows 768,
// and the "mover", a circuit that copies rectangles of dots inside that memory by itself. The processor gives it a
// size, where from, where to and a few flags, and the copy starts as the last byte of the source is written; the
// system's characters are rectangles copied from a font that the ROM keeps in the part of the memory that is not
// shown. Three PROMs make its masks: SHINF says how far a word is rotated and whether one is read ahead, DRMSK joins
// the rotated word with the one before, WRMSK cuts the first and the last word of a line.
//
// The picture is a 6845's in the row and column mode: 64 rows of 16 lines, 24 characters of 32 dots.
class Mover {
public:
  static constexpr int kWidth = 768; // as the tube scans them: the monitor stands upright
  static constexpr int kHeight = 1024;
  static constexpr std::size_t kMaskRomSize = 0x1000;
  static constexpr std::size_t kShiftRomSize = 0x200;
  static constexpr std::size_t kJoinRomSize = 0x20;
  static constexpr std::size_t kSmallWords = 0x10000; // 128K
  static constexpr std::size_t kLargeWords = 0x40000; // 512K

  struct Roms {
    std::vector<std::uint8_t> mask_low; // WRMSKL
    std::vector<std::uint8_t> mask_high;
    std::vector<std::uint8_t> shift; // SHINF
    std::vector<std::uint8_t> join_low; // DRMSKL
    std::vector<std::uint8_t> join_high;
  };

  Mover(Roms roms, std::size_t words);

  void power_on();
  void reset();

  // The processor's view of the video memory, half a megabyte of addresses.
  [[nodiscard]] std::uint8_t read_memory(std::uint32_t offset) const;
  void write_memory(std::uint32_t offset, std::uint8_t value);

  // The three blocks of write-only registers and the one to read, `now` in the machine's cycles.
  [[nodiscard]] std::uint8_t read_status(std::int64_t now, bool sync, bool landscape) const;
  void write_sizes(int reg, std::uint8_t value);                          // IOWR0: size and destination
  void write_source(std::uint32_t offset, std::uint8_t value, std::int64_t now); // IOWR1: source, sequencer tables
  void write_control(int reg, std::uint8_t value, std::int64_t now);      // IOWR2: masks, clocks, flags, display

  // A move is under way (the AMM signal, which reaches the CIO).
  [[nodiscard]] bool moving(std::int64_t now) const { return now < moving_until_; }

  [[nodiscard]] std::uint8_t read_crtc(bool data, bool blank) const;
  void write_crtc(bool data, std::uint8_t value);
  // The lines of the frame in which the 6845 gives its vertical sync.
  [[nodiscard]] bool vertical_sync(int line) const;
  [[nodiscard]] bool vertical_blank(int line) const;

  // The picture, kWidth by kHeight, a set bit as `lit`.
  void draw(std::span<std::uint32_t> picture, std::uint32_t lit, std::uint32_t dark) const;

  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::uint16_t word(std::uint32_t address) const;
  void put_word(std::uint32_t address, std::uint16_t value, std::uint16_t mask);
  [[nodiscard]] bool flag(std::uint8_t mask) const { return (flags_ & mask) != 0; }

  void start(std::int64_t now);
  void step();
  [[nodiscard]] std::uint16_t write_mask() const;
  [[nodiscard]] std::uint16_t mix(std::uint16_t rotated);
  [[nodiscard]] std::uint16_t rotate(std::uint16_t value) const;

  Roms roms_;
  std::vector<std::uint8_t> memory_; // the words, high byte first
  std::uint32_t word_mask_;

  std::array<std::uint8_t, 18> crtc_{};
  std::uint8_t crtc_address_ = 0;

  std::array<std::uint8_t, 16> mover_table_{};   // the sequencer's two tables, which only time the hardware
  std::array<std::uint8_t, 16> display_table_{};
  bool clocks_off_ = true;
  bool display_on_ = false;
  bool start_waits_ = false; // the source was written while the clocks were off
  std::uint8_t flags_ = 0;
  std::uint16_t data_ = 0;       // GMDI: what the processor writes into the memory
  std::uint16_t cpu_mask_ = 0;   // WRM: which of its bits
  std::uint16_t x_size_ = 0;
  std::uint16_t y_size_ = 0;
  std::uint16_t x_to_ = 0;
  std::uint16_t y_to_ = 0;
  std::uint16_t x_from_ = 0;
  bool up_x_ = false; // the counters go up, else down
  bool up_y_ = false;
  std::uint32_t from_ = 0; // MFA: the word the mover reads, line and word in the line
  std::uint32_t to_ = 0;   // MTA: and the one it writes
  std::uint16_t last_ = 0; // MDOR: the rotated word before this one
  // one move's own
  bool active_ = false;
  bool line_start_ = false;
  bool more_words_ = false; // CMC
  bool more_lines_ = false; // RMC
  bool first_done_ = false; // WRMS0
  bool not_last_ = false;   // WRMS1
  std::uint16_t y_start_ = 0;
  std::uint8_t shift_ = 0;
  bool read_ahead_ = false;
  std::int64_t moving_until_ = 0;
  std::int64_t busy_until_ = 0;
};

} // namespace vitrine::cores::abc1600
