// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) Angelo Salese
// Derived from: MAME @ db241df3f0 src/devices/video/huc6271.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Hudson's HuC6271, "Rainbow": the chip of the PC-FX that unpacks pictures as they are shown. The HuC6272 feeds it
// from its memory, 16 lines at a time, into one of two buffers while the other is on the screen. See README.md.
class HuC6271 {
public:
  static constexpr int kWidth = 256;
  static constexpr int kBlockLines = 16;
  // What a line's dots are: nothing, numbers of the palette's colours, or colours as Y, U and V of 8 bits.
  enum class Format : std::uint8_t { None, Palette, Yuv };
  using Line = std::array<std::uint32_t, kWidth>;

  // The packed picture: bytes from a bank of 256K words, the low one of each word first.
  struct Stream {
    std::span<const std::uint16_t> bank;
    std::uint32_t position = 0; // in bytes; it comes round within half the bank
    std::uint8_t next();
  };

  void reset();
  // A register, by its address: 00h to 14h. `mask`: which of the 16 bits the processor writes.
  void write(int address, std::uint16_t value, std::uint16_t mask);
  // The line's sync begins, which is when the control register counts.
  void hsync();
  // Unpacks the next 16 lines into the buffer that isn't shown. `first`: the picture's first.
  void decode_block(bool first, Stream& stream);
  void swap_buffers();
  // The next line of the buffer that is shown. 0 is no dot.
  Format fetch_line(Line& line);

  void sync_state(emu::StateArchive& archive);

private:
  using Coefficients = std::array<std::int32_t, 64>;
  using Quantiser = std::array<std::uint8_t, 64>;
  using Picture = std::array<std::uint32_t, std::size_t{kWidth} * kBlockLines>;
  struct Bits; // reads the stream by bits (huc6271.cpp)

  [[nodiscard]] bool running() const { return (control_ & 1) != 0; }
  int luma_step(Bits& bits, int& empty_run);
  void decode_colours(Picture& picture, Stream& stream, int size);
  static void decode_runs(Picture& picture, Stream& stream, int type, int size);

  std::uint16_t scroll_ = 0;
  std::uint16_t control_ = 0, next_control_ = 0;
  std::array<std::uint16_t, 3> empty_{}; // Y, U and V where nothing is packed
  std::uint16_t sync_adjust_ = 0;
  std::array<Picture, 2> buffers_{};
  std::array<Format, 2> formats_{};
  std::uint8_t shown_ = 0;
  std::uint8_t line_ = 0;
  std::array<Quantiser, 2> given_{}, scaled_{}; // for Y, and for U and V
  bool lost_ = false;                           // no picture was found in the stream
};

} // namespace vitrine::devices
