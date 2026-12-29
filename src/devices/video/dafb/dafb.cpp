// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/dafb.cpp, BSD-3-Clause (see dafb.h)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/video/dafb/dafb.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

constexpr std::uint32_t kBlack = 0xff000000;
constexpr std::uint16_t kRegisterMask = 0xfff;

// The four groups of registers, 256 bytes each.
constexpr std::uint32_t kGroup = 0x300;
constexpr std::uint32_t kController = 0x000;
constexpr std::uint32_t kSwatch = 0x100;
constexpr std::uint32_t kPalette = 0x200;

enum Controller : std::uint32_t {
  kBaseHigh = 0x00,
  kBaseLow = 0x04,
  kStride = 0x08,
  kTiming = 0x0c,
  kConfig = 0x10,
  kBlockWrite = 0x14,
  kSense = 0x1c,
  kScsi = 0x24,
  kSecondScsi = 0x28,
  kTest = 0x2c,
};
enum Swatch : std::uint32_t {
  kMode = 0x100,
  kInterruptEnable = 0x104,
  kInterruptStatus = 0x108,
  kClearCursor = 0x10c,
  kClearBlanking = 0x114,
  kCursorLine = 0x118,
  kFirstTiming = 0x11c,
};
enum PaletteRegister : std::uint32_t { kPaletteAddress = 0x200, kPaletteData = 0x210, kPixelBus = 0x220 };

constexpr std::uint8_t kBlankingInterrupt = 0x01;
constexpr std::uint8_t kCursorInterrupt = 0x04;
constexpr std::uint32_t kLowBase = 0x1e0;
constexpr std::uint32_t kVersion = 1; // with the changes for NTSC and PAL
constexpr int kVersionShift = 9;
constexpr int kScsiRequestShift = 9;
constexpr int kDepthShift = 2;
constexpr int kDepthMask = 7;

struct MonitorTraits {
  NubusRaster raster;
  std::uint8_t sense;    // the three pins
  std::uint8_t extended; // or, for one that joins them together, what each pair reads when the third is driven
};
constexpr std::array<MonitorTraits, 4> kMonitors = {{
    {{30240000, 640, 480, 864, 525}, 6, 0},
    {{57283200, 640, 870, 832, 918}, 1, 0},
    {{57283200, 832, 624, 1152, 667}, 7, 0x2d},
    {{100000000, 1152, 870, 1456, 915}, 0, 0},
}};
const MonitorTraits& traits(Dafb::Monitor monitor) { return kMonitors[static_cast<std::size_t>(monitor)]; }

} // namespace

Dafb::Dafb(Monitor monitor) : monitor_(monitor), memory_(kMemory) { reset(); }

void Dafb::reset() {
  base_ = 0;
  stride_ = 1024;
  timing_ = config_ = block_ = test_ = scsi_control_ = second_scsi_control_ = 0;
  sense_drive_ = 0;
  mode_ = 1;
  enabled_ = interrupts_ = 0;
  cursor_line_ = 0;
  timings_.fill(0);
  palette_.fill(kBlack);
  palette_address_ = palette_part_ = pixel_bus_ = 0;
}

const NubusRaster& Dafb::raster() const { return traits(monitor_).raster; }

std::uint32_t Dafb::memory_read(std::uint32_t address, int bytes) const {
  return nubus_load(memory_, address % kMemory, bytes);
}
void Dafb::memory_write(std::uint32_t address, std::uint32_t value, int bytes) {
  nubus_store(memory_, address % kMemory, value, bytes);
}

// The program sees the pins inverted, and drives one of the three low to see which of the others go with it.
std::uint32_t Dafb::sense() const {
  const MonitorTraits& monitor = traits(monitor_);
  std::uint32_t pins = monitor.sense;
  if (monitor.extended != 0) {
    const std::uint32_t code = monitor.extended;
    const std::uint32_t high = code >> 4;
    const std::uint32_t middle = (code >> 2) & 3;
    const std::uint32_t low = code & 3;
    if (sense_drive_ == 4) {
      pins &= 4 | high;
    } else if (sense_drive_ == 2) {
      pins &= 2 | ((middle & 2) << 1) | (middle & 1);
    } else if (sense_drive_ == 1) {
      pins &= 1 | (low << 1);
    }
  }
  return pins ^ 7;
}

std::uint32_t Dafb::peek(std::uint32_t address) const {
  address &= kRegisterSpace - 4;
  switch (address) {
  case kBaseHigh:
    return (base_ >> 9) & kRegisterMask;
  case kBaseLow:
    return (base_ >> 5) & 0x0f;
  case kStride:
    return stride_ >> 2;
  case kTiming:
    return timing_;
  case kConfig:
    return config_;
  case kSense:
    return sense();
  case kScsi:
    return scsi_control_ | (scsi_request_ ? 1u << kScsiRequestShift : 0u);
  case kSecondScsi:
    return second_scsi_control_;
  case kTest:
    return (test_ & 0x1ffu) | (kVersion << kVersionShift);
  case kInterruptStatus:
    return interrupts_;
  case kPaletteAddress:
    return palette_address_;
  case kPaletteData:
    return palette_part_ < 3 ? (palette_[palette_address_] >> (8 * (2 - palette_part_))) & 0xff : 0;
  case kPixelBus:
    return pixel_bus_;
  default:
    break;
  }
  if ((address & kGroup) == kSwatch && address >= kFirstTiming) {
    return timings_[(address - kSwatch) / 4];
  }
  return 0;
}

std::uint32_t Dafb::read(std::uint32_t address) {
  address &= kRegisterSpace - 4;
  const std::uint32_t value = peek(address);
  switch (address) {
  case kClearCursor:
    interrupts_ &= static_cast<std::uint8_t>(~kCursorInterrupt);
    break;
  case kClearBlanking:
    interrupts_ &= static_cast<std::uint8_t>(~kBlankingInterrupt);
    break;
  case kPaletteAddress:
    palette_part_ = 0;
    break;
  case kPaletteData:
    palette_part_ = static_cast<std::uint8_t>(std::min(palette_part_ + 1, 3));
    break;
  default:
    break;
  }
  return value;
}

void Dafb::write(std::uint32_t address, std::uint32_t value) {
  address &= kRegisterSpace - 4;
  const auto part = static_cast<std::uint16_t>(value & kRegisterMask);
  switch (address) {
  case kBaseHigh:
    base_ = (base_ & kLowBase) | (std::uint32_t{part} << 9);
    return;
  case kBaseLow:
    base_ = (base_ & ~kLowBase) | ((part & 0x0fu) << 5);
    return;
  case kStride:
    stride_ = std::uint32_t{part} << 2;
    return;
  case kTiming:
    timing_ = part;
    return;
  case kConfig:
    config_ = part;
    return;
  case kBlockWrite:
    block_ = part;
    return;
  case kSense: // ones let a pin float
    sense_drive_ = (part & 7) ^ 7;
    return;
  case kScsi:
    scsi_control_ = part & 0x1ff;
    return;
  case kSecondScsi:
    second_scsi_control_ = part & 0x1ff;
    return;
  case kTest:
    test_ = part;
    return;
  case kMode:
    mode_ = part;
    return;
  case kInterruptEnable:
    enabled_ = static_cast<std::uint8_t>(part & (kBlankingInterrupt | kCursorInterrupt));
    interrupts_ &= enabled_;
    return;
  case kClearCursor:
    interrupts_ &= static_cast<std::uint8_t>(~kCursorInterrupt);
    return;
  case kClearBlanking:
    interrupts_ &= static_cast<std::uint8_t>(~kBlankingInterrupt);
    return;
  case kCursorLine:
    cursor_line_ = part;
    return;
  case kPaletteAddress:
    palette_address_ = static_cast<std::uint8_t>(value);
    palette_part_ = 0;
    return;
  case kPaletteData:
    write_palette(static_cast<std::uint8_t>(value));
    return;
  case kPixelBus:
    pixel_bus_ = static_cast<std::uint8_t>(value);
    return;
  default:
    break;
  }
  if ((address & kGroup) == kSwatch && address >= kFirstTiming) {
    timings_[(address - kSwatch) / 4] = part;
  }
}

void Dafb::write_palette(std::uint8_t value) {
  palette_part_ = static_cast<std::uint8_t>(palette_part_ % 3);
  std::uint32_t& entry = palette_[palette_address_];
  if (!monochrome()) {
    const int shift = 8 * (2 - palette_part_);
    entry = kBlack | (entry & ~(0xffu << shift)) | (std::uint32_t{value} << shift);
  } else if (palette_part_ == 2) { // a monochrome monitor is on the blue output
    entry = kBlack | (value * 0x010101u);
  }
  if (++palette_part_ == 3) {
    palette_part_ = 0;
    ++palette_address_;
  }
}

void Dafb::start_line(int line) {
  if (line == raster().height) {
    interrupts_ |= enabled_ & kBlankingInterrupt;
  }
  if (line == cursor_line_) {
    interrupts_ |= enabled_ & kCursorInterrupt;
  }
}

void Dafb::draw(int row, std::span<std::uint32_t> pixels) const {
  if ((mode_ & 1) != 0) {
    std::ranges::fill(pixels, kBlack);
    return;
  }
  // 0, 2, 4, 6: 1, 2, 4 and 8 bits a pixel; 7: 32
  constexpr int kTrueColour = 7;
  const int depth = (pixel_bus_ >> kDepthShift) & kDepthMask;
  std::uint32_t place = base_ + static_cast<std::uint32_t>(row) * stride_;
  if (depth == kTrueColour) {
    for (std::uint32_t& pixel : pixels) {
      pixel = kBlack | nubus_load(memory_, place % kMemory, 4);
      place += 4;
    }
    return;
  }
  const int bits = 1 << (depth / 2);
  const int mask = (1 << bits) - 1;
  int left = 0;
  int byte = 0;
  for (std::uint32_t& pixel : pixels) {
    if (left == 0) {
      byte = memory_[place++ % kMemory];
      left = 8;
    }
    left -= bits;
    pixel = palette_[static_cast<std::size_t>((byte >> left) & mask)];
  }
}

void Dafb::sync_state(emu::StateArchive& archive) {
  archive.section("Dafb", 1, [&] {
    archive.sync_array("Memory", std::span(memory_));
    archive.sync("Base", base_);
    archive.sync("Stride", stride_);
    archive.sync("Timing", timing_);
    archive.sync("Config", config_);
    archive.sync("Block", block_);
    archive.sync("Test", test_);
    archive.sync("SenseDrive", sense_drive_);
    archive.sync("ScsiControl", scsi_control_);
    archive.sync("SecondScsiControl", second_scsi_control_);
    archive.sync("Mode", mode_);
    archive.sync("Enabled", enabled_);
    archive.sync("Interrupts", interrupts_);
    archive.sync("CursorLine", cursor_line_);
    archive.sync_array("Timings", std::span(timings_));
    archive.sync_array("Palette", std::span(palette_));
    archive.sync("PaletteAddress", palette_address_);
    archive.sync("PalettePart", palette_part_);
    archive.sync("PixelBus", pixel_bus_);
  });
}

} // namespace vitrine::devices
