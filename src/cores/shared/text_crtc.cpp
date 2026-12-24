// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/text_crtc.h"

#include <span>

namespace vitrine::cores {
namespace {

// The bits a 6845 has of each register.
constexpr TextCrtc::Values kBits = {0xFF, 0xFF, 0xFF, 0xFF, 0x7F, 0x1F, 0x7F, 0x7F,
                                    0x03, 0x1F, 0x7F, 0x1F, 0x3F, 0xFF, 0x3F, 0xFF};

} // namespace

void TextCrtc::load(const Values& values) {
  registers_ = values;
  selected_ = 0;
  frame_ = 0;
}

void TextCrtc::write(std::uint8_t value) {
  if (selected_ < registers_.size()) {
    registers_[selected_] = static_cast<std::uint8_t>(value & kBits[selected_]);
  }
}

std::uint8_t TextCrtc::read() const {
  return selected_ == kCursorHigh || selected_ == kCursorLow ? registers_[selected_] : std::uint8_t{0};
}

int TextCrtc::cursor() const {
  const int address = registers_[kCursorHigh] << 8 | registers_[kCursorLow];
  switch ((registers_[kCursorStart] >> 5) & 3) {
  case 0:
    return address;
  case 1:
    return -1;
  case 2:
    return (frame_ & 8) != 0 ? address : -1; // a sixteenth of the frame rate
  default:
    return (frame_ & 16) != 0 ? address : -1; // a thirty-second
  }
}

int TextCrtc::display_left(std::int64_t time) const {
  const std::int64_t line = time / line_length();
  const auto column = static_cast<int>(time % line_length());
  if (time < 0 || line >= static_cast<std::int64_t>(rows()) * lines() || column >= columns()) {
    return 0;
  }
  return columns() - column;
}

void TextCrtc::sync_state(emu::StateArchive& archive) {
  archive.section("text_crtc", 1, [&] {
    archive.sync_array("registers", std::span(registers_));
    archive.sync("selected", selected_);
    archive.sync("frame", frame_);
  });
}

} // namespace vitrine::cores
