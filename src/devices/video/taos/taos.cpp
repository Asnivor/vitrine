// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2018-26 The DingusPPC Development Team
// Derived from: DingusPPC @ 82aa59be4a devices/video/taos.h and taos.cpp (what each register is), GPL-3.0-or-later
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/video/taos/taos.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

enum Register : std::size_t {
  kBase = 0x00,
  kRowBytes = 0x01,
  kColourMode = 0x02,
  kVideoMode = 0x03,
  kControl = 0x08,
  kActiveLine = 0x0d, // where a line's picture begins
  kFrontPorch = 0x0f, // and ends
  kLinePixels = 0x10,
  kActiveLines = 0x15, // the same for the picture's lines
  kLastLine = 0x16,
  kHalfLines = 0x19,
  kPinsIn = 0x1a,
  kPinsConfig = 0x1b,
  kInterruptLevels = 0x1e,
  kInterruptEnables = 0x1f,
  kInterruptClear = 0x20,
  kVersion = 0x23,
  kInterruptSet = 0x24
};

constexpr std::uint32_t kVersionNumber = 0xa500'0000;
constexpr std::uint32_t kDeep = 0x8000'0000;      // of the colour mode
constexpr std::uint32_t kPictureOn = 0x0100'0000; // of the control register
constexpr std::uint32_t kBlankInterrupt = 0x2000'0000;
constexpr int kOutputPins = 29;
constexpr std::uint32_t kTrayPin = 0x0800'0000;
constexpr std::uint32_t kBlankPin = 0x0200'0000; // low in the blanking
constexpr int kValueShift = 20;                  // the timing registers hold their numbers at the top

} // namespace

Taos::Taos() : memory_(kMemory) {}

void Taos::reset(std::uint64_t /*now*/) {
  registers_.fill(0);
  levels_ = enables_ = 0;
  blank_ = false;
  timing_ = {};
}

std::uint32_t Taos::read(std::size_t index) const {
  switch (index) {
  case kPinsIn:
    return (static_cast<std::uint32_t>(output_) << kOutputPins) | (tray_closed_ ? kTrayPin : 0) |
           (blank_ ? 0 : kBlankPin);
  case kInterruptLevels:
    return levels_;
  case kInterruptEnables:
    return enables_;
  case kInterruptClear:
    return 0;
  case kVersion:
    return kVersionNumber;
  default:
    return index < kRegisters ? registers_[index] : 0;
  }
}

void Taos::write(std::size_t index, std::uint32_t value) {
  if (index >= kRegisters) {
    return;
  }
  registers_[index] = value;
  switch (index) {
  case kInterruptEnables:
    enables_ = value;
    break;
  case kInterruptClear:
    levels_ &= ~value;
    break;
  case kInterruptSet:
    levels_ |= value;
    break;
  default:
    find_timing();
    break;
  }
}

void Taos::write_colour(std::size_t index, std::uint32_t value) { palette_[index % kColours] = value >> 8; }

bool Taos::showing() const { return (registers_[kControl] & kPictureOn) != 0; }

void Taos::set_blank(bool on) {
  if (on && !blank_) {
    levels_ |= kBlankInterrupt;
  }
  blank_ = on;
}

void Taos::find_timing() {
  const auto value = [this](Register index) { return static_cast<int>(registers_[index] >> kValueShift); };
  const int width = value(kFrontPorch) - value(kActiveLine);
  const int height = value(kLastLine) - value(kActiveLines);
  const int line = value(kLinePixels);
  const int lines = value(kHalfLines);
  // Half way through being set the numbers make no picture: the last that did stays.
  if (width <= 0 || width > kMaxWidth || height <= 0 || height > kMaxHeight || line <= width || lines <= height) {
    return;
  }
  timing_ = {.width = width,
             .height = height,
             .line_pixels = line,
             .lines = lines,
             .interlaced = (registers_[kVideoMode] >> 30) != 0};
}

void Taos::draw(std::span<std::uint32_t> pixels, std::size_t stride) const {
  constexpr std::uint32_t kOpaque = 0xff00'0000;
  constexpr std::size_t kMask = kMemory - 1;
  const std::size_t base = registers_[kBase] >> 12;
  const std::size_t row = registers_[kRowBytes] >> kValueShift;
  const bool deep = (registers_[kColourMode] & kDeep) != 0;
  for (int y = 0; y < timing_.height; ++y) {
    const auto line = pixels.subspan(static_cast<std::size_t>(y) * stride, static_cast<std::size_t>(timing_.width));
    if (!showing()) {
      std::ranges::fill(line, kOpaque);
      continue;
    }
    std::size_t at = base + static_cast<std::size_t>(y) * row;
    if (!deep) {
      for (auto& pixel : line) {
        pixel = kOpaque | palette_[memory_[at++ & kMask]];
      }
      continue;
    }
    // Each part of a colour goes through the palette by itself.
    for (auto& pixel : line) {
      const unsigned colour = static_cast<unsigned>(memory_[at & kMask] << 8) | memory_[(at + 1) & kMask];
      pixel = kOpaque | (palette_[(colour >> 10) & 0x1f] & 0xff0000) | (palette_[(colour >> 5) & 0x1f] & 0xff00) |
              (palette_[colour & 0x1f] & 0xff);
      at += 2;
    }
  }
}

void Taos::sync_state(emu::StateArchive& archive) {
  archive.section("Taos", 1, [&] {
    archive.sync_array("Memory", std::span(memory_));
    archive.sync_array("Registers", std::span(registers_));
    archive.sync_array("Palette", std::span(palette_));
    archive.sync("Blank", blank_);
    archive.sync("Levels", levels_);
    archive.sync("Enables", enables_);
    archive.sync("TrayClosed", tray_closed_);
    archive.sync("Width", timing_.width);
    archive.sync("Height", timing_.height);
    archive.sync("LinePixels", timing_.line_pixels);
    archive.sync("Lines", timing_.lines);
    archive.sync("Interlaced", timing_.interlaced);
  });
  if (archive.is_reading() &&
      (timing_.width <= 0 || timing_.width > kMaxWidth || timing_.height <= 0 || timing_.height > kMaxHeight ||
       timing_.line_pixels <= timing_.width || timing_.lines <= timing_.height)) {
    throw emu::StateError("Taos state out of range");
  }
}

} // namespace vitrine::devices
