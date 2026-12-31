// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::host {

// What a printer of dots printed (emu::Printer::printed_dots: the ZX Printer), kept row by row and made into a
// picture: a PNG, the dots black on white paper, one pixel each.
class DotPrintout {
public:
  // `rows` is whole rows of `width` dots, width / 8 bytes each, the high bit leftmost. A width other than the first
  // is ignored.
  void add(int width, std::span<const std::uint8_t> rows);
  void add_text(std::span<const char> text);
  [[nodiscard]] bool empty() const { return dots_.empty(); }
  [[nodiscard]] const std::string& text() const { return text_; }
  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] std::size_t rows() const { return width_ == 0 ? 0 : dots_.size() / static_cast<std::size_t>(width_ / 8); }
  [[nodiscard]] std::vector<std::byte> png() const;

private:
  int width_ = 0;
  std::vector<std::uint8_t> dots_;
  std::string text_;
};

// A whole picture that a machine has printed (emu::Printer::printed_picture), as a PNG.
[[nodiscard]] std::vector<std::byte> printed_png(const emu::Printer::PrintedPicture& picture);

} // namespace vitrine::host
