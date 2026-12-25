// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/parallel_printer.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::mpf2 {

// What is on the printer connector: a printer of characters, or Multitech's own, which prints dots. The MPF-II's ROM
// (C200) draws every line itself. It sends that printer 01 before a line of text or a picture, and for each row of dots
// 05 and forty bytes as the picture has them: seven dots, the lowest bit on the left.
class PrinterPort final : public emu::Printer {
public:
  explicit PrinterPort(bool dots) : dots_(dots) { rows_.reserve(kRoom); }

  void begin_frame() {
    port_.begin_frame();
    rows_.clear();
  }
  void data(std::uint8_t value) { port_.data(value); }
  void strobe(bool active) {
    const std::size_t before = port_.printed().size();
    port_.strobe(active);
    if (dots_ && port_.printed().size() != before) {
      take(port_.printed().back());
    }
  }

  // ---- emu::Printer ----
  [[nodiscard]] std::span<const std::uint8_t> printed() const override {
    return dots_ ? std::span<const std::uint8_t>{} : port_.printed();
  }
  [[nodiscard]] int dot_width() const override { return dots_ ? kColumns * kDots : 0; }
  [[nodiscard]] std::span<const std::uint8_t> printed_dots() const override { return rows_; }

  template <class Archive>
  void sync_state(Archive& archive) {
    port_.sync_state(archive);
    if (dots_) {
      archive.section("dot_printer", 1, [&] {
        archive.sync("column", column_);
        archive.sync_array("row", std::span(row_));
        column_ = column_ > kColumns ? kColumns : column_;
      });
    }
  }

private:
  static constexpr int kColumns = 40;
  static constexpr int kDots = 7;
  static constexpr int kByteDots = 8;
  static constexpr std::size_t kRowBytes = kColumns * kDots / kByteDots;
  static constexpr std::size_t kRoom = 128 * kRowBytes; // more rows than the port can take in a frame
  static constexpr std::uint8_t kRowCode = 0x05;

  void take(std::uint8_t value) {
    if (column_ == kColumns) {
      if (value == kRowCode) {
        column_ = 0;
        row_.fill(0);
      }
      return;
    }
    for (int dot = 0; dot < kDots; ++dot) {
      if (((value >> dot) & 1) != 0) {
        const int at = column_ * kDots + dot;
        row_[static_cast<std::size_t>(at / kByteDots)] |= static_cast<std::uint8_t>(0x80 >> (at % kByteDots));
      }
    }
    if (++column_ == kColumns && rows_.size() + kRowBytes <= kRoom) {
      rows_.insert(rows_.end(), row_.begin(), row_.end());
    }
  }

  bool dots_;
  ParallelPrinter port_;
  std::vector<std::uint8_t> rows_; // finished in this frame
  std::array<std::uint8_t, kRowBytes> row_{};
  std::int32_t column_ = kColumns; // the next byte's, or kColumns between rows
};

} // namespace vitrine::cores::mpf2
