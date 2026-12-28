// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Carl
// Derived from: MAME @ db241df3f0
//               src/devices/video/scn2674.cpp and scn2674.h (the registers, the commands and the row table)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace vitrine::devices {

// Signetics' SCN2674 advanced video display controller, in its independent buffer mode: it has a display memory of its
// own, which the processor reaches only by its commands. See README.md.
//
// The machine gives it the scan lines: start_line() for each, which draws it, and end_line() where its blanking starts.
// Board is the machine's own type, and has
//   std::uint16_t avdc_read(std::uint16_t address)               the character, and its attributes in the high byte
//   void avdc_write(std::uint16_t address, std::uint16_t value)
//   void avdc_character(int column, int line, const Scn2674Character& character)
struct Scn2674Character {
  std::uint8_t code = 0;
  std::uint8_t attributes = 0;
  int scan = 0; // the line of the character's shape, as a double height row changes it
  bool cursor = false;
  bool underline = false; // this is the underline's scan line
  bool blink = false;     // the character blink rate's present half
  bool double_width = false;
};

class Scn2674 {
public:
  enum Interrupt : std::uint8_t {
    kSplit2 = 0x01,
    kReady = 0x02,
    kSplit1 = 0x04,
    kLineZero = 0x08,
    kVerticalBlank = 0x10
  };
  static constexpr std::uint8_t kReadyFlag = 0x20; // of the status register only

  void reset();
  [[nodiscard]] std::uint8_t read(int reg) const;
  template <class Board>
  void write(int reg, std::uint8_t value, Board& board);

  // The latch between the processor and the display memory.
  void write_character(std::uint8_t value) { set_latch(static_cast<std::uint16_t>((latch_ & 0xFF00) | value)); }
  void write_attributes(std::uint8_t value) { set_latch(static_cast<std::uint16_t>((latch_ & 0xFF) | value << 8)); }
  [[nodiscard]] std::uint8_t character() const { return static_cast<std::uint8_t>(latch_); }
  [[nodiscard]] std::uint8_t attributes() const { return static_cast<std::uint8_t>(latch_ >> 8); }

  // The next scan line. With an external frame, the picture's last lines go on until start_frame().
  template <class Board>
  void start_line(Board& board);
  template <class Board>
  void end_line(Board& board);
  void set_external_frame(bool on) { external_frame_ = on; } // wiring, not state
  void start_frame() { frame_asked_ = true; }

  // The line that start_line() drew, from the first of the picture; -1 in the vertical blanking.
  [[nodiscard]] int line() const { return line_ < active_lines() ? line_ : -1; }
  [[nodiscard]] int columns() const { return ir_[5] + 1; }
  [[nodiscard]] int scans_per_row() const { return (ir_[0] >> 3 & 15) + 1; }
  [[nodiscard]] int active_lines() const { return set_up_ ? ((ir_[4] & 0x7F) + 1) * scans_per_row() : 0; }
  [[nodiscard]] int total_lines() const;
  // A line with its blanking: twice the equalizing constant and four times the sync's width (IR1 and IR2).
  [[nodiscard]] int characters_per_line() const { return 2 * (ir_[1] & 0x7F) + 2 + 4 * (2 * (ir_[2] >> 3 & 15) + 2); }
  [[nodiscard]] bool displaying() const { return display_; }
  // The last scan line of a row: the row table is about to be read, and the processor should keep off.
  [[nodiscard]] bool last_scan() const;
  [[nodiscard]] bool interrupt() const { return interrupts_ != 0; }
  [[nodiscard]] std::uint16_t cursor_address() const { return cursor_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint16_t kAddressMask = 0x3FFF;
  static constexpr int kRegisters = 15;

  void set_latch(std::uint16_t value) { latch_ = value; }
  void write_register(std::uint8_t value);
  void raise(std::uint8_t condition);
  template <class Board>
  void command(std::uint8_t value, Board& board);
  template <class Board>
  void run_delayed(int characters, Board& board);
  template <class Board>
  void fetch_row(Board& board);
  [[nodiscard]] std::uint16_t pointer() const { return static_cast<std::uint16_t>((ir_[11] & 0x3F) << 8 | ir_[10]); }
  [[nodiscard]] std::uint16_t next_address(std::uint16_t address) const;
  [[nodiscard]] bool blanked() const { return in_blank_ || !display_ || line() < 0; }
  // A row's last scan line: a partial row is a smooth scroll's last one, which shows only so many lines.
  [[nodiscard]] int row_end() const { return (partial_ != 0 ? partial_ : scans_per_row()) - 1; }

  std::array<std::uint8_t, kRegisters> ir_{};
  std::uint8_t register_ = 0;
  std::uint8_t interrupts_ = 0;
  std::uint8_t status_ = 0;
  std::uint8_t mask_ = 0;
  std::uint16_t latch_ = 0;
  std::uint16_t start1_ = 0; // with the row's size in its two high bits
  std::uint16_t start2_ = 0; // with the split bits in its two high bits
  std::uint16_t cursor_ = 0;
  std::uint16_t row_ = 0;  // where the present row starts
  std::uint16_t next_ = 0; // and the one after it
  // Where the row table goes on. The data sheet has the software set its start again in each vertical retrace, but the
  // Partner's system does so once and for all: the chip keeps what was written.
  std::uint16_t table_ = 0;
  std::uint8_t size_ = 0; // 1 double width, 2 its double height's upper half, 3 the lower
  bool start1_changed_ = false;
  bool set_up_ = false; // the registers up to the row's length were written
  bool graphics_ = false;
  bool cursor_on_ = false;
  bool display_ = false;
  bool display_next_line_ = false;
  bool display_next_field_ = false;
  bool in_blank_ = false;
  bool frame_asked_ = false;
  bool external_frame_ = false;
  std::uint8_t delayed_ = 0; // the command that waits, or 0
  std::int32_t line_ = 0;
  std::int32_t row_number_ = 0;
  std::int32_t scan_ = 0;    // of the present row
  std::int32_t partial_ = 0; // the lines that the present row has, or 0: all of them
  std::uint32_t fields_ = 0;
};

template <class Board>
void Scn2674::write(int reg, std::uint8_t value, Board& board) {
  switch (reg & 7) {
  case 0:
    write_register(value);
    break;
  case 1:
    command(value, board);
    break;
  case 2:
    start1_ = static_cast<std::uint16_t>((start1_ & 0xFF00) | value);
    start1_changed_ = true;
    break;
  case 3:
    start1_ = static_cast<std::uint16_t>((start1_ & 0xFF) | value << 8);
    start1_changed_ = true;
    break;
  case 4:
    cursor_ = static_cast<std::uint16_t>((cursor_ & 0xFF00) | value);
    break;
  case 5:
    cursor_ = static_cast<std::uint16_t>((cursor_ & 0xFF) | (value & 0x3F) << 8);
    break;
  case 6:
    start2_ = static_cast<std::uint16_t>((start2_ & 0xFF00) | value);
    break;
  default:
    start2_ = static_cast<std::uint16_t>((start2_ & 0xFF) | value << 8);
    break;
  }
}

template <class Board>
void Scn2674::command(std::uint8_t value, Board& board) {
  switch (value >> 5) {
  case 0:
    if ((value & 0x10) != 0) {
      register_ = value & 15;
      break;
    }
    register_ = interrupts_ = mask_ = delayed_ = 0;
    status_ = kReadyFlag;
    graphics_ = cursor_on_ = display_ = display_next_line_ = display_next_field_ = false;
    ir_[2] &= 0x7F;
    break;
  case 1: { // any of the three at once, on or off
    const bool on = (value & 1) != 0;
    graphics_ = (value & 0x02) != 0 ? on : graphics_;
    cursor_on_ = (value & 0x10) != 0 ? on : cursor_on_;
    if ((value & 0x08) != 0) {
      display_ = display_ && on;
      display_next_field_ = on && (value & 0x04) != 0;
      display_next_line_ = on && (value & 0x04) == 0;
    }
    break;
  }
  case 2:
    interrupts_ &= static_cast<std::uint8_t>(~value | 0xE0);
    status_ &= static_cast<std::uint8_t>(~value | 0xE0);
    break;
  case 3:
    mask_ |= value & 0x1F;
    break;
  case 4:
    mask_ &= static_cast<std::uint8_t>(~value);
    break;
  case 5:
    delayed_ = value;
    status_ &= static_cast<std::uint8_t>(~(kReadyFlag | kReady));
    if (value == 0xA9 || blanked()) {
      constexpr int kAtOnce = 24; // a blanking's worth: how much is left of the present one isn't followed
      run_delayed(kAtOnce, board);
    }
    break;
  default:
    break;
  }
}

// What a blanking interval of so many characters has time for.
template <class Board>
void Scn2674::run_delayed(int characters, Board& board) {
  if (delayed_ == 0) {
    return;
  }
  // The low bits say what: 01 step the cursor, 02 write, 04 read, 08 at the cursor and not the pointer, 10 up to the
  // pointer.
  if ((delayed_ & 0x10) != 0) {
    for (; characters > 0; --characters) {
      if ((delayed_ & 0x02) != 0) {
        board.avdc_write(cursor_, latch_);
      } else {
        latch_ = board.avdc_read(cursor_);
      }
      if (cursor_ == pointer()) {
        break;
      }
      cursor_ = (cursor_ + 1) & kAddressMask;
    }
    if (characters == 0) {
      return; // the rest in the next one
    }
  } else {
    const std::uint16_t address = (delayed_ & 0x08) != 0 ? cursor_ : pointer();
    if ((delayed_ & 0x02) != 0) {
      board.avdc_write(address, latch_);
    } else if ((delayed_ & 0x04) != 0) {
      latch_ = board.avdc_read(address);
    }
    cursor_ = (delayed_ & 0x01) != 0 ? (cursor_ + 1) & kAddressMask : cursor_;
  }
  delayed_ = 0;
  status_ |= kReadyFlag;
  raise(kReady);
}

// The start of a row: the row table's address for it, in the row table mode.
template <class Board>
void Scn2674::fetch_row(Board& board) {
  if ((ir_[2] & 0x80) != 0 && display_) {
    const auto low = board.avdc_read(table_) & 0xFF;
    const auto high = board.avdc_read((table_ + 1) & kAddressMask) & 0xFF;
    start1_ = static_cast<std::uint16_t>(high << 8 | low);
    table_ = (table_ + 2) & kAddressMask;
    next_ = start1_ & kAddressMask;
    start1_changed_ = false;
  }
}

template <class Board>
void Scn2674::start_line(Board& board) {
  in_blank_ = false;
  const bool last = line_ + 1 >= total_lines();
  if (external_frame_ ? frame_asked_ : last) {
    line_ = 0;
    frame_asked_ = false;
    ++fields_;
    next_ = start1_ & kAddressMask;
    table_ = start2_ & kAddressMask;
    start1_changed_ = false;
    display_ = display_ || display_next_field_;
    display_next_field_ = false;
  } else if (line_ < 0xFFFF) {
    ++line_;
  }
  display_ = display_ || display_next_line_;
  display_next_line_ = false;
  if (line_ == active_lines()) {
    raise(kVerticalBlank);
  }
  if (line_ >= active_lines()) {
    return;
  }

  const int scans = scans_per_row();
  const bool starts_row = line_ == 0 || scan_ >= row_end();
  ++scan_;
  if (starts_row) {
    row_number_ = line_ == 0 ? 0 : row_number_ + 1;
    const int row = row_number_;
    // A smooth scroll: the first row of the region starts so many lines down, and as many of a further row follow the
    // region's last.
    const int offset = (ir_[12] & ir_[13] & 0x80) != 0 ? ir_[14] & 15 : 0;
    scan_ = offset != 0 && row == (ir_[12] & 0x7F) ? std::min(offset, scans - 1) : 0;
    partial_ = row == (ir_[13] & 0x7F) + 1 ? offset : 0;
    raise(kLineZero);
    fetch_row(board);
    if (start1_changed_) {
      next_ = start1_ & kAddressMask;
      start1_changed_ = false;
    }
    const bool by_row = (ir_[0] & 0x80) != 0;
    size_ = by_row ? static_cast<std::uint8_t>(start1_ >> 14) : size_;
    for (int split = 0; split < 2; ++split) {
      // the first split is the row itself, the second the row after the one it names
      if (row != (ir_[split == 0 ? 12 : 13] & 0x7F) + split) {
        continue;
      }
      raise(split == 0 ? kSplit1 : kSplit2);
      if ((start2_ & (split == 0 ? 0x4000 : 0x8000)) != 0 && (ir_[2] & 0x80) == 0 && partial_ == 0) {
        next_ = start2_ & kAddressMask;
      }
      size_ = by_row ? size_ : ir_[14] >> (split == 0 ? 6 : 4) & 3;
    }
    if (offset != 0 && row == (ir_[13] & 0x7F) + 2 && (start2_ & 0x8000) != 0 && (ir_[2] & 0x80) == 0) {
      next_ = start2_ & kAddressMask; // the split comes after the partial row
    }
    row_ = next_;
  }
  if (!display_) {
    return;
  }

  // The row that comes in can be shown as its scan line zero throughout, which is blank in most shapes.
  const bool first = (ir_[12] & ir_[13] & 0x80) != 0 && (ir_[14] & 15) != 0 && row_number_ == (ir_[12] & 0x7F);
  const bool hidden = (partial_ != 0 && (ir_[11] & 0x40) != 0) || (first && (ir_[11] & 0x80) != 0);
  const int scan = hidden ? 0 : scan_;
  Scn2674Character character;
  character.scan = size_ == 2 ? scan / 2 : size_ == 3 ? (scan + scans) / 2 : scan;
  character.double_width = size_ != 0;
  character.underline = scan == (ir_[7] & 15);
  character.blink = (fields_ & ((ir_[4] & 0x80) != 0 ? 64 : 32)) != 0;
  const bool cursor_scan = cursor_on_ && scan >= ir_[6] >> 4 && scan <= (ir_[6] & 15) &&
                           ((ir_[7] & 0x20) == 0 || (fields_ & ((ir_[7] & 0x10) != 0 ? 32 : 16)) != 0);
  std::uint16_t address = row_;
  for (int column = 0; column < columns(); ++column) {
    const auto cell = board.avdc_read(address);
    character.code = static_cast<std::uint8_t>(cell);
    character.attributes = static_cast<std::uint8_t>(cell >> 8);
    character.cursor = cursor_scan && address == cursor_;
    board.avdc_character(column, line_, character);
    address = next_address(address);
  }
  if (graphics_) {
    row_ = address;
  }
  next_ = address;
}

template <class Board>
void Scn2674::end_line(Board& board) {
  in_blank_ = true;
  const int whole = characters_per_line();
  const int free = line() < 0 || !display_ ? whole : whole - columns();
  run_delayed(free > 1 ? free : 1, board);
}

} // namespace vitrine::devices
