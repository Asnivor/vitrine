// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/gamate_video/gamate_video.h"

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kBlank = 0x80;
constexpr std::uint8_t kStepByRow = 0x40;
constexpr std::uint8_t kWindow = 0x20;
constexpr std::uint8_t kSwapPlanes = 0x10;
constexpr std::uint8_t kStopped = 0x01;

constexpr int kRowBytes = 32;
constexpr int kScrolledRows = 200;
constexpr int kWindowLines = 16;
constexpr int kWindowRow = 0xD0;
constexpr int kStillRow = 0xF8;

} // namespace

void GamateVideo::power_on() {
  vram_.fill(0);
  reset();
}

void GamateVideo::reset() {
  control_ = 0;
  scroll_x_ = 0;
  scroll_y_ = 0;
  second_plane_ = false;
  address_ = 0;
}

void GamateVideo::step() { address_ = (address_ + ((control_ & kStepByRow) != 0 ? kRowBytes : 1)) & (kPlaneSize - 1); }

std::uint8_t GamateVideo::read_data() {
  const std::uint8_t value = byte_at_address();
  step();
  return value;
}

void GamateVideo::write_register(int reg, std::uint8_t value) {
  switch (reg) {
  case Control:
    control_ = value;
    break;
  case XScroll:
    scroll_x_ = value;
    break;
  case YScroll:
    scroll_y_ = value;
    break;
  case AddressLow:
    second_plane_ = (value & 0x80) != 0;
    address_ = (address_ & ~0x1F) | (value & 0x1F);
    break;
  case AddressHigh:
    address_ = (address_ & 0x1F) | (value << 5);
    break;
  case Write:
    byte_at_address() = value;
    step();
    break;
  default:
    break;
  }
}

void GamateVideo::draw_line(int line, std::span<std::uint32_t> out) const {
  if ((control_ & kStopped) != 0) {
    return;
  }
  int row = line;
  int left = scroll_x_;
  if ((control_ & kWindow) != 0 && line < kWindowLines) {
    row = kWindowRow + line;
    left = 0;
  } else if (scroll_y_ < kScrolledRows) {
    row = (line + scroll_y_) % kScrolledRows;
  } else if (const int skipped = scroll_y_ & 7; (scroll_y_ & 8) == 0 && line < 8 - skipped) {
    row = kStillRow + skipped + line;
    left = 0;
  }
  const bool swapped = (control_ & kSwapPlanes) != 0;
  for (int x = 0; x < kWidth; ++x) {
    const int column = (left + x) & 0xFF;
    const auto at = static_cast<std::size_t>(row * kRowBytes + column / 8);
    const int bit = 7 - (column & 7);
    const int first = (vram_[at] >> bit) & 1;
    const int second = (vram_[kPlaneSize + at] >> bit) & 1;
    const int tone = (control_ & kBlank) != 0 ? 0 : swapped ? second | (first << 1) : first | (second << 1);
    out[static_cast<std::size_t>(x)] = kTones[static_cast<std::size_t>(tone)];
  }
}

void GamateVideo::sync_state(emu::StateArchive& archive) {
  archive.section("gamate_video", 1, [&] {
    archive.sync_array("vram", std::span(vram_));
    archive.sync("control", control_);
    archive.sync("scroll_x", scroll_x_);
    archive.sync("scroll_y", scroll_y_);
    archive.sync("second_plane", second_plane_);
    archive.sync("address", address_);
  });
}

} // namespace vitrine::devices
