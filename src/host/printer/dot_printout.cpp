// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/printer/dot_printout.h"

#include "host/state/codec.h"

namespace vitrine::host {

void DotPrintout::add(int width, std::span<const std::uint8_t> rows) {
  if (width <= 0 || width % 8 != 0 || (width_ != 0 && width != width_)) {
    return;
  }
  width_ = width;
  const auto row_bytes = static_cast<std::size_t>(width / 8);
  dots_.insert(dots_.end(), rows.begin(), rows.begin() + static_cast<std::ptrdiff_t>(rows.size() / row_bytes * row_bytes));
}

void DotPrintout::add_text(std::span<const char> text) {
  text_.append(text.begin(), text.end());
}

std::vector<std::byte> DotPrintout::png() const {
  if (empty()) {
    return {};
  }
  const auto height = static_cast<int>(rows());
  std::vector<std::uint32_t> pixels(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height));
  for (std::size_t i = 0; i < pixels.size(); ++i) {
    const bool dot = ((dots_[i / 8] >> (7 - i % 8)) & 1) != 0;
    pixels[i] = dot ? 0xFF000000u : 0xFFFFFFFFu;
  }
  return printed_png({pixels.data(), width_, height});
}

std::vector<std::byte> printed_png(const emu::Printer::PrintedPicture& picture) {
  emu::VideoView view;
  view.pixels = picture.pixels;
  view.width = picture.width;
  view.height = picture.height;
  view.pitch = picture.width;
  view.virtual_width = picture.width;
  view.virtual_height = picture.height;
  return encode_png(view);
}

} // namespace vitrine::host
