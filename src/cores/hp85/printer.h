// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:F. Ulivi
// Derived from: MAME @ db241df3f0
//               src/mame/hp/hp80.cpp (the printer's registers, and how a line of characters or of dots becomes
// rows of the print head)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew for Vitrine as a paper roll
// that the host keeps.

#pragma once

#include "emu/services.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::hp85 {

// The HP-85's thermal printer: HP's 1MA9 chip and a head of eight dots that sweeps 224 columns of the paper.
//
//   FF0C  PRTLEN  write: how many characters the line has; 0 feeds the paper
//   FF0D  PRCHAR  write: a character to look up; read: one column of its dots (the ROM draws LABEL's text with them)
//   FF0E  PRTSTS  read: bit 7 paper in, bit 6 a column is ready, bit 0 the printer is ready
//         PRTCTL  write: bit 7 dots (not characters), bit 5 look a character's column up, bits 0-2 which column
//   FF0F  PRTDAT  write: the line's bytes, as a burst
//
// A line of characters is up to 32 cells of 7 by 8 dots from the chip's own character ROM, followed by two rows of
// blank paper. A line of dots is 192 bytes, a column of eight dots each, sixteen columns in from the paper's edge, and
// the next follows at once: the picture on the screen goes out a quarter turn round, 192 bytes a sweep. A sweep takes
// half a second, during which the printer is not ready.
class Printer final : public emu::Printer {
public:
  static constexpr int kWidth = 224;
  static constexpr std::size_t kRowBytes = kWidth / 8;

  explicit Printer(std::span<const std::uint8_t> characters, int clock_hz)
      : characters_(characters), sweep_cycles_(clock_hz / 2) {
    rows_.reserve(kRoom * kRowBytes);
    text_.reserve(kRoom * 4);
  }

  void reset() {
    length_ = 0;
    at_ = kBufferSize;
    column_ = 0;
    character_ = 0;
    status_ = kPaperIn | kReady;
    control_ = 0;
    busy_ = 0;
    buffer_.fill(0);
  }
  void begin_frame() {
    rows_.clear();
    text_.clear();
  }
  void advance(int cycles) {
    if (busy_ > 0) {
      busy_ -= cycles;
      if (busy_ <= 0) {
        status_ |= kReady;
      }
    }
  }

  void write_length(std::uint8_t value) {
    if (value == 0) { // feed the paper: a sweep that prints nothing
      buffer_.fill(0);
      at_ = 0;
      print();
    } else {
      length_ = value;
      if ((control_ & kDots) == 0) {
        at_ = 0;
      }
    }
  }
  [[nodiscard]] std::uint8_t read_character() const { return column_; }
  void write_character(std::uint8_t value) { character_ = value; }
  [[nodiscard]] std::uint8_t read_status() const { return status_; }
  void write_control(std::uint8_t value) {
    control_ = value;
    status_ |= kReady;
    if ((control_ & kLookUp) != 0) {
      column_ = font_column(character_, control_ & 7u);
      status_ |= kColumnReady;
    } else {
      status_ &= static_cast<std::uint8_t>(~kColumnReady);
    }
    if ((control_ & kDots) != 0) {
      at_ = 0;
    }
  }
  void write_data(std::uint8_t value) {
    if (at_ >= kBufferSize) {
      return;
    }
    buffer_[at_++] = value;
    if (at_ == kBufferSize || ((control_ & kDots) == 0 && at_ >= length_)) {
      print();
      at_ = kBufferSize;
    }
  }

  // ---- emu::Printer ----
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return text_; }
  [[nodiscard]] int dot_width() const override { return kWidth; }
  [[nodiscard]] std::span<const std::uint8_t> printed_dots() const override { return rows_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("printer", 1, [&] {
      archive.sync("length", length_);
      archive.sync("at", at_);
      archive.sync("column", column_);
      archive.sync("character", character_);
      archive.sync("status", status_);
      archive.sync("control", control_);
      archive.sync("busy", busy_);
      archive.sync_array("buffer", std::span(buffer_));
      at_ = std::min(at_, kBufferSize);
    });
  }

private:
  static constexpr std::uint32_t kBufferSize = 192;
  static constexpr std::size_t kRoom = 64; // rows a frame: more than the sweeps' time allows
  static constexpr int kHeadDots = 8;
  static constexpr int kCellWidth = 7;
  static constexpr int kBlankRows = 2;   // after a line of characters
  static constexpr int kDotsMargin = 16; // a line of dots starts this far in
  static constexpr std::uint8_t kPaperIn = 0x80;
  static constexpr std::uint8_t kColumnReady = 0x40;
  static constexpr std::uint8_t kReady = 0x01;
  static constexpr std::uint8_t kDots = 0x80;
  static constexpr std::uint8_t kLookUp = 0x20;

  // A column of a character's cell: bit 7 the top dot. Bit 7 of the character underlines it.
  [[nodiscard]] std::uint8_t font_column(std::uint8_t character, unsigned column) const {
    const std::size_t index = (static_cast<std::size_t>(character & 0x7F) << 3 | column) % characters_.size();
    return static_cast<std::uint8_t>(characters_[index] | ((character & 0x80) != 0 ? 0x01 : 0x00));
  }

  void add_row(const std::array<std::uint8_t, kRowBytes>& row) {
    if (rows_.size() + kRowBytes <= kRoom * kRowBytes) {
      rows_.insert(rows_.end(), row.begin(), row.end());
    }
  }

  void print() {
    const bool dots = (control_ & kDots) != 0;
    for (int head = 0; head < kHeadDots; ++head) {
      std::array<std::uint8_t, kRowBytes> row{};
      const auto mark = [&row](int x) {
        row[static_cast<std::size_t>(x / 8)] |= static_cast<std::uint8_t>(0x80 >> (x % 8));
      };
      const std::uint8_t dot = static_cast<std::uint8_t>(0x80 >> head);
      if (dots) {
        for (std::size_t index = 0; index < kBufferSize; ++index) {
          if ((buffer_[index] & dot) != 0) {
            mark(kDotsMargin + static_cast<int>(index));
          }
        }
      } else {
        for (std::size_t index = 0; index < at_ && index < kWidth / kCellWidth; ++index) {
          for (int column = 0; column < kCellWidth; ++column) {
            if ((font_column(buffer_[index], static_cast<unsigned>(column)) & dot) != 0) {
              mark(static_cast<int>(index) * kCellWidth + column);
            }
          }
        }
      }
      add_row(row);
    }
    if (!dots) {
      for (std::size_t index = 0; index < at_ && text_.size() < text_.capacity(); ++index) {
        text_.push_back(static_cast<std::uint8_t>(buffer_[index] & 0x7F));
      }
      if (text_.size() < text_.capacity()) {
        text_.push_back('\n');
      }
      for (int blank = 0; blank < kBlankRows; ++blank) {
        add_row({});
      }
    }
    status_ &= static_cast<std::uint8_t>(~kReady);
    busy_ = sweep_cycles_;
  }

  std::span<const std::uint8_t> characters_;
  const int sweep_cycles_;
  std::uint8_t length_ = 0;
  std::uint32_t at_ = kBufferSize; // the next byte's place in the line; kBufferSize: none is expected
  std::uint8_t column_ = 0;        // PRCHAR as read
  std::uint8_t character_ = 0;     // PRCHAR as written
  std::uint8_t status_ = kPaperIn | kReady;
  std::uint8_t control_ = 0;
  std::int32_t busy_ = 0;
  std::array<std::uint8_t, kBufferSize> buffer_{};
  std::vector<std::uint8_t> rows_; // finished in this frame
  std::vector<std::uint8_t> text_;
};

} // namespace vitrine::cores::hp85
