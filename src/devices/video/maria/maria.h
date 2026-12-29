// SPDX-License-Identifier: GPL-3.0-or-later AND MIT AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: BizHawk @ b30494f03b
//               src/BizHawk.Emulation.Cores/Consoles/Atari/A7800Hawk/Maria.cs (MIT; the timing of a line and
// of the DMA)
// Derived from: MAME @ db241df3f0 src/mame/atari/maria.cpp, copyright-holders Dan Boris, Fabio Priuli, Mike Saarna,
// Robert Tuccitto

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// MARIA, the picture chip of Atari's 7800. It has no sprites and no tiles, but lists in the machine's memory of what to
// put into a line, which it reads while the processor is halted. One of its two line memories is filled so while the
// other is shown.
//
// Time is its own clock of 7.16 MHz, of which a dot of its finer modes takes one. The machine counts a line's 454
// clocks, calls next_line() at the start of each, gives it the bus from kDmaClock on with dma(), and before every write
// to its registers has it draw up to the present clock.
class Maria {
public:
  static constexpr int kLineClocks = 454;
  static constexpr int kDmaClock = 28;
  static constexpr int kFirstDot = 133; // the clock of the picture's first dot
  static constexpr int kDots = 320;
  static constexpr int kBorder = 16; // shown on either side
  static constexpr int kVisibleWidth = kDots + 2 * kBorder;
  static constexpr int kBlankLines = 20;
  static constexpr int kFirstLine = kBlankLines + 1; // of those that show

  void reset();

  // Its registers are at 20h to 3Fh.
  void write(std::uint8_t reg, std::uint8_t value);
  [[nodiscard]] std::uint8_t read(std::uint8_t reg) const;
  static constexpr std::uint8_t kWaitRegister = 0x04; // a write holds the processor until the next line

  // True when the frame is over: the line is then the first of the next.
  bool next_line(int lines);
  [[nodiscard]] int line() const { return line_; }

  // Whether it wants the bus in this line. It then reads its lists by `read`, a function of an address, from a `clock`
  // on, and gives how many clocks that takes.
  [[nodiscard]] bool wants_bus() const { return line_ >= kBlankLines && (registers_[kControl] & 0x60) == 0x40; }
  template <typename Read>
  [[nodiscard]] int dma(int clock, const Read& read);
  // Once for a zone that asks for an interrupt when the one before is done.
  [[nodiscard]] bool take_interrupt() {
    const bool wanted = interrupt_;
    interrupt_ = false;
    return wanted;
  }

  // Draws the line up to a clock into `row`, its kVisibleWidth dots, and the end of the last line's into `last`; either
  // may be empty.
  void draw(int clock, std::span<std::uint8_t> row, std::span<std::uint8_t> last);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kStatus = 0x08;
  static constexpr std::size_t kListHigh = 0x0C;
  static constexpr std::size_t kListLow = 0x10;
  static constexpr std::size_t kCharacters = 0x14;
  static constexpr std::size_t kControl = 0x1C;

  static constexpr int kCells = 160; // of a line's memory, two dots each

  template <typename Read>
  void next_zone(const Read& read);
  [[nodiscard]] bool in_hole(int address) const {
    return address >= 0x8000 &&
           (((holes_ & 2) != 0 && (address & 0x1000) != 0) || ((holes_ & 1) != 0 && (address & 0x0800) != 0));
  }
  // Puts a byte's dots into the line from a place on, and gives the next place.
  std::uint8_t put(std::uint8_t place, std::uint8_t palette, std::uint8_t data);
  void put_cell(std::uint8_t place, unsigned cell);
  [[nodiscard]] std::uint8_t colour(int dot) const;

  std::array<std::uint8_t, 32> registers_{};
  int line_ = 0;

  // ---- the lists ----
  std::uint16_t zones_ = 0; // where the next zone's entry is
  std::uint16_t list_ = 0;  // the present zone's list
  std::uint8_t offset_ = 0; // its lines to come
  std::uint8_t holes_ = 0;
  bool wide_ = false; // each cell has four bits of its own
  bool interrupt_ = false;

  std::array<std::array<std::uint8_t, kCells>, 2> cells_{};
  std::uint8_t filled_ = 0; // which of them
  std::uint8_t mode_ = 0;   // of the line being shown
  int drawn_ = 0;
};

template <typename Read>
void Maria::next_zone(const Read& read) {
  const std::uint8_t header = read(zones_);
  list_ = static_cast<std::uint16_t>(read(static_cast<std::uint16_t>(zones_ + 1)) << 8 |
                                     read(static_cast<std::uint16_t>(zones_ + 2)));
  zones_ = static_cast<std::uint16_t>(zones_ + 3);
  offset_ = header & 0x0F;
  holes_ = header >> 5 & 3;
  interrupt_ = (header & 0x80) != 0;
}

template <typename Read>
int Maria::dma(int clock, const Read& read) {
  constexpr int kStart = 2;
  constexpr int kHeader = 8;
  constexpr int kLongHeader = 10;
  constexpr int kByte = 3;
  constexpr int kEnd = 6;
  constexpr int kZoneEnd = 12;
  const auto word = [&](int address) { return static_cast<std::uint8_t>(read(static_cast<std::uint16_t>(address))); };

  int clocks = kStart;
  if (line_ == kBlankLines) { // before the picture it only looks up the first zone
    zones_ = static_cast<std::uint16_t>(registers_[kListHigh] << 8 | registers_[kListLow]);
    wide_ = false;
    next_zone(read);
    return clocks + kZoneEnd;
  }

  // What it hasn't read by the line's end isn't shown.
  const int room = kLineClocks - 1 - clock;
  const bool two_bytes = (registers_[kControl] & 0x10) != 0;
  int list = list_;
  while (clocks < room) {
    const std::uint8_t second = word(list + 1);
    const bool is_long = (second & 0x1F) == 0;
    if (is_long && (second & 0x40) == 0) {
      clocks += kHeader;
      break;
    }
    const int address = word(list) | word(list + 2) << 8;
    const std::uint8_t size = is_long ? word(list + 3) : second;
    std::uint8_t place = word(list + (is_long ? 4 : 3));
    const bool indirect = is_long && (second & 0x20) != 0;
    if (is_long) {
      wide_ = (second & 0x80) != 0;
    }
    list += is_long ? 5 : 4;
    clocks += is_long ? kLongHeader : kHeader;

    const int width = 32 - (size & 0x1F);
    const std::uint8_t palette = size >> 5;
    const int bytes = indirect && two_bytes ? 2 : 1;
    for (int index = 0; index < width && clocks < room; ++index) {
      const int data = indirect ? ((registers_[kCharacters] + offset_) << 8 | word(address + index)) & 0xFFFF
                                : (address + (offset_ << 8) + index) & 0xFFFF;
      const bool hole = in_hole(data);
      if (hole) { // the first one of an object takes its time all the same
        clocks += index == 0 ? (indirect ? kByte : 0) + bytes * kByte : 0;
        place = static_cast<std::uint8_t>(place + bytes * (wide_ ? 2 : 4));
        continue;
      }
      clocks += indirect ? kByte : 0;
      for (int byte = 0; byte < bytes; ++byte) {
        place = put(place, palette, word(data + byte));
        clocks += kByte;
      }
    }
  }
  clocks = std::min(clocks, room);
  if (offset_ == 0) {
    next_zone(read);
    return clocks + kZoneEnd;
  }
  --offset_;
  return clocks + kEnd;
}

} // namespace vitrine::devices
