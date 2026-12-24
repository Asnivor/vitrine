// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/dvk/graphics.h"

namespace vitrine::cores::dvk {
namespace {

constexpr std::uint8_t kShowGraphics = 0x80; // of the control register's high byte
constexpr std::uint8_t kHideText = 0x40;

} // namespace

void Graphics::power_on() {
  memory_.fill(0);
  reset();
}

void Graphics::reset() {
  address_ = 0;
  shown_ = false;
  hides_text_ = false;
}

std::uint16_t Graphics::read(int offset, std::uint16_t beam) const {
  switch (offset) {
  case 0:
    return static_cast<std::uint16_t>(((shown_ ? kShowGraphics : 0) | (hides_text_ ? kHideText : 0)) << 8);
  case 2:
    return memory_[address_];
  case 4:
    return address_;
  default:
    return beam;
  }
}

void Graphics::write_low(int offset, std::uint8_t value) {
  if (offset == 2) {
    memory_[address_] = value;
  } else if (offset == 4) {
    address_ = static_cast<std::uint16_t>((address_ & 0x3F00) | value);
  }
}

void Graphics::write_high(int offset, std::uint8_t value) {
  if (offset == 0) {
    shown_ = (value & kShowGraphics) != 0;
    hides_text_ = (value & kHideText) != 0;
  } else if (offset == 4) {
    address_ = static_cast<std::uint16_t>((address_ & 0x00FF) | ((value & 0x3F) << 8));
  }
}

void Graphics::draw(std::span<std::uint8_t> dots, int pitch) const {
  constexpr int kLineBytes = kWidth / 8;
  for (int y = 0; y < kHeight; ++y) {
    std::uint8_t* out = dots.data() + static_cast<std::ptrdiff_t>(y) * pitch;
    for (int column = 0; column < kLineBytes; ++column) {
      const std::uint8_t byte = memory_[static_cast<std::size_t>(y * kLineBytes + column)];
      for (int bit = 0; bit < 8; ++bit) {
        const auto dot = static_cast<std::uint8_t>((byte >> bit) & 1);
        *out = static_cast<std::uint8_t>(*out | dot);
        ++out;
        *out = static_cast<std::uint8_t>(*out | dot);
        ++out;
      }
    }
  }
}

void Graphics::sync_state(emu::StateArchive& archive) {
  archive.section("kgd", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("address", address_);
    archive.sync("shown", shown_);
    archive.sync("hides_text", hides_text_);
  });
}

} // namespace vitrine::cores::dvk
