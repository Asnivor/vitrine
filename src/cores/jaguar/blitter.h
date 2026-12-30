// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2010 Underground Software
// Derived from: Virtual Jaguar @ 96f7edcc74 src/tom/blitter.c (James Hammons; the steps, the masks, the adders)
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::jaguar {

class Board;

// Tom's blitter: rectangles of pixels, one by one or 64 bits (a phrase) at a time, with a logic function, shading, a Z
// buffer and comparisons that keep a pixel from being written.
//
// It goes on step by step, a step being a pixel or a phrase, and takes the bus's time for each access.
class Blitter {
public:
  explicit Blitter(Board& board) : board_(board) {}

  void reset();

  // `offset` from F02200h, long words.
  [[nodiscard]] std::uint32_t read(std::uint32_t offset) const;
  void write(std::uint32_t offset, std::uint32_t value, std::int64_t time);

  // Until its own time is at `end`; it may be a step past that. The return value is the time it took from the bus.
  int run(std::int64_t end);
  [[nodiscard]] bool busy() const { return busy_ && !stopped_; }
  [[nodiscard]] std::int64_t time() const { return time_; }
  void set_time(std::int64_t time) { time_ = time; }

  void sync_state(emu::StateArchive& archive);

private:
  // One of the two address generators.
  struct Pointer {
    std::uint32_t base = 0;
    std::uint32_t flags = 0;
    std::uint16_t x = 0;
    std::uint16_t y = 0;

    [[nodiscard]] int size() const { return static_cast<int>(flags >> 3 & 7); }
    [[nodiscard]] unsigned step() const { return flags >> 16 & 3; }
    void sync(emu::StateArchive& archive);
  };
  // Where a pixel is: the byte, and below 8 bits a pixel the bit in it from the left.
  struct Place {
    std::uint32_t address;
    int bit;
  };

  void start(std::uint32_t command);
  int step();
  int read_source(bool with_z);
  int write_pixels();
  void end_row();
  void finish();
  void close_row();

  [[nodiscard]] Place place(const Pointer& pointer, bool z) const;
  [[nodiscard]] std::uint32_t phrase_or_pixel(const Place& at) const;
  void advance(Pointer& pointer);
  std::uint64_t fetch(const Place& at, bool font, int& ticks);
  [[nodiscard]] bool clipped(const Pointer& a1) const;

  [[nodiscard]] bool has(std::uint32_t bit) const { return (command_ & bit) != 0; }
  [[nodiscard]] Pointer& target() { return has(kTargetA2) ? a2_ : a1_; }
  [[nodiscard]] Pointer& source() { return has(kTargetA2) ? a1_ : a2_; }

  static constexpr std::uint32_t kSource = 1U << 0;
  static constexpr std::uint32_t kSourceZ = 1U << 1;
  static constexpr std::uint32_t kSourceExtra = 1U << 2;
  static constexpr std::uint32_t kTarget = 1U << 3;
  static constexpr std::uint32_t kTargetZ = 1U << 4;
  static constexpr std::uint32_t kWriteZ = 1U << 5;
  static constexpr std::uint32_t kClip = 1U << 6;
  static constexpr std::uint32_t kStepA1Fraction = 1U << 8;
  static constexpr std::uint32_t kStepA1 = 1U << 9;
  static constexpr std::uint32_t kStepA2 = 1U << 10;
  static constexpr std::uint32_t kTargetA2 = 1U << 11;
  static constexpr std::uint32_t kGouraud = 1U << 12;
  static constexpr std::uint32_t kGouraudZ = 1U << 13;
  static constexpr std::uint32_t kCarryToTop = 1U << 14;
  static constexpr std::uint32_t kPattern = 1U << 16;
  static constexpr std::uint32_t kAdd = 1U << 17;
  static constexpr std::uint32_t kCompareTarget = 1U << 25;
  static constexpr std::uint32_t kBitCompare = 1U << 26;
  static constexpr std::uint32_t kDataCompare = 1U << 27;
  static constexpr std::uint32_t kBackground = 1U << 28;
  static constexpr std::uint32_t kShadeSource = 1U << 30;

  Board& board_;
  Pointer a1_;
  Pointer a2_;
  std::uint32_t a1_fraction_ = 0; // X in the low half, Y in the high one, as all of these
  std::uint32_t a1_window_ = 0;
  std::uint32_t a1_step_ = 0;
  std::uint32_t a1_step_fraction_ = 0;
  std::uint32_t a1_increment_ = 0;
  std::uint32_t a1_increment_fraction_ = 0;
  std::uint32_t a2_mask_ = 0;
  std::uint32_t a2_step_ = 0;
  std::uint32_t command_ = 0;
  std::uint32_t counts_ = 0;
  std::uint64_t source_data_ = 0;
  std::uint64_t target_data_ = 0;
  std::uint64_t target_z_ = 0;
  std::uint64_t source_z1_ = 0;
  std::uint64_t source_z2_ = 0;
  std::uint64_t pattern_ = 0;
  std::uint32_t intensity_step_ = 0;
  std::uint32_t z_step_ = 0;

  // While it works:
  std::uint64_t source_ = 0; // the last two reads
  std::uint64_t source_before_ = 0;
  std::int64_t time_ = 0;
  std::uint16_t pixels_left_ = 0;
  std::uint16_t rows_left_ = 0;
  std::int32_t shift_ = 0;
  bool busy_ = false;
  bool phrases_ = false;
  bool row_begins_ = false;
  bool stopped_ = false;
  bool stop_enabled_ = false;
};

} // namespace vitrine::cores::jaguar
