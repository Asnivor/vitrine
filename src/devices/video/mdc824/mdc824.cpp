// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont, Vas Crabb
// Derived from: MAME @ db241df3f0 src/devices/bus/nubus/nubus_48gc.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/video/mdc824/mdc824.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

constexpr std::uint32_t kMemorySpace = 0x200000;
constexpr std::uint32_t kController = 0x200000;
constexpr std::uint32_t kTiming = 0x200100;
constexpr std::uint32_t kPaletteChip = 0x200200;
constexpr std::uint32_t kPaletteEnd = 0x200300; // (the clock synthesiser follows: the monitor's clock is taken as set)
constexpr std::uint32_t kReset = 0x8000;

// The timing registers, by their offset over 4.
constexpr std::uint32_t kVerticalBackPorch = 0x28 / 4;
constexpr std::uint32_t kVerticalSync = 0x2c / 4;
constexpr std::uint32_t kInterruptControl = 0x3c / 4;
constexpr std::uint32_t kInterruptClear = 0x48 / 4;
constexpr std::uint32_t kBeam = 0xc0 / 4;

// What a monitor's plug answers on the three sense lines: by itself, then with each line pulled down in turn (bits 11,
// 10 and 9 of the control register).
struct Plug {
  NubusRaster raster;
  std::array<std::uint8_t, 4> sense;
};
constexpr std::array<Plug, 5> kPlugs = {{
    {{15667200, 512, 384, 640, 407}, {2, 2, 0, 2}},
    {{30240000, 640, 480, 864, 525}, {6, 2, 4, 6}},
    {{57283200, 640, 870, 832, 918}, {1, 1, 1, 0}},
    {{57283200, 832, 624, 1152, 667}, {7, 2, 5, 2}},
    {{100000000, 1152, 870, 1456, 915}, {0, 0, 0, 0}},
}};

} // namespace

Mdc824Card::Mdc824Card(std::span<const std::uint8_t> rom, Monitor monitor, std::size_t memory)
    : monitor_(monitor), rom_(nubus_declaration_rom(rom, false)), memory_(memory) {
  palette_.fill(0xff000000);
  reset();
}

const NubusRaster& Mdc824Card::raster() const { return kPlugs[static_cast<std::size_t>(monitor_)].raster; }

void Mdc824Card::reset() {
  std::ranges::fill(memory_, std::uint8_t{0});
  control_ = 0x0002;
  preload_ = 256 - 8;
  base_ = 0;
  stride_ = 80 / 4;
  timings_.fill(0);
  palette_index_ = 0;
  palette_part_ = 0;
  depth_ = kOneBit;
  interrupt_disabled_ = true;
  interrupt_ = false;
}

int Mdc824Card::bits_per_pixel() const { return depth_ == kTrueColour ? 24 : 1 << (depth_ >> 2); }

std::uint16_t Mdc824Card::sense() const {
  const auto& answers = kPlugs[static_cast<std::size_t>(monitor_)].sense;
  std::uint8_t lines = answers[0];
  for (std::size_t line = 0; line < 3; ++line) {
    if ((control_ & (0x0800 >> line)) != 0) {
      lines &= answers[line + 1];
    }
  }
  return static_cast<std::uint16_t>(lines << 9);
}

// Where the beam is: low for the part of the frame it is in, and bit 5 for the line's blanking.
std::uint8_t Mdc824Card::beam_status(const NubusBeam& beam) const {
  constexpr std::uint8_t kActive = 0x01;
  constexpr std::uint8_t kBackPorch = 0x02;
  constexpr std::uint8_t kSync = 0x04;
  constexpr std::uint8_t kFrontPorch = 0x08;
  constexpr std::uint8_t kLineBlanking = 0x20;
  const NubusRaster& shape = raster();
  const int back_porch = timings_[kVerticalBackPorch] / 2; // these registers count half lines
  const int sync = timings_[kVerticalSync] / 2;
  std::uint8_t part = kFrontPorch;
  if (beam.line < shape.height) {
    part = kActive;
  } else if (beam.line >= shape.lines - back_porch) {
    part = kBackPorch;
  } else if (beam.line >= shape.lines - back_porch - sync) {
    part = kSync;
  }
  return static_cast<std::uint8_t>((0x0f & ~part) | (beam.x >= shape.width ? kLineBlanking : 0));
}

std::uint32_t Mdc824Card::register_read(std::uint32_t address, const NubusBeam& beam) const {
  if (address < kTiming) {
    switch ((address - kController) / 4) {
    case 0:
      return static_cast<std::uint32_t>((control_ & ~kSenseMask) | sense());
    case 1:
      return preload_;
    case 2:
      return base_;
    case 3:
      return stride_;
    default:
      return 0;
    }
  }
  if (address < kPaletteChip) {
    const std::uint32_t reg = (address - kTiming) / 4;
    return reg == kBeam ? beam_status(beam) : reg < kTimings ? timings_[reg] : 0u;
  }
  return 0;
}

// The registers sit on the low lanes and don't look at which were meant: the card's own driver relies on the processor
// repeating a word on both halves of the bus.
void Mdc824Card::register_write(std::uint32_t address, std::uint32_t value) {
  const auto word = static_cast<std::uint16_t>(value);
  if (address < kTiming) {
    switch ((address - kController) / 4) {
    case 0:
      control_ = static_cast<std::uint16_t>(word & ~kReset);
      break;
    case 1:
      preload_ = word & 0xff;
      break;
    case 2:
      base_ = word;
      break;
    case 3:
      stride_ = word;
      break;
    default:
      break;
    }
    return;
  }
  if (address < kPaletteChip) {
    const std::uint32_t reg = (address - kTiming) / 4;
    if (reg < kTimings) {
      timings_[reg] = word & 0x0fff;
    }
    if (reg == kInterruptControl) {
      interrupt_disabled_ = (word & 2) != 0;
    } else if (reg == kInterruptClear) {
      interrupt_ = false;
    }
    return;
  }
  if (address >= kPaletteEnd) {
    return;
  }
  const auto byte = static_cast<std::uint8_t>(value);
  switch ((address - kPaletteChip) / 4) {
  case 0:
    palette_index_ = byte;
    palette_part_ = 0;
    break;
  case 1:
    colour_[palette_part_] = byte;
    if (++palette_part_ == colour_.size()) {
      palette_part_ = 0;
      palette_[palette_index_++] = 0xff000000u | static_cast<std::uint32_t>(colour_[0] << 16) |
                                   static_cast<std::uint32_t>(colour_[1] << 8) | colour_[2];
    }
    break;
  case 2:
    depth_ = (byte >> 1) & 0x0f;
    break;
  default:
    break;
  }
}

std::uint32_t Mdc824Card::read(std::uint32_t address, int bytes, const NubusBeam& beam) const {
  if (address < kMemorySpace) {
    if ((control_ & kPackedRgb) == 0) {
      return nubus_load(memory_, address, bytes);
    }
  } else if (address < kPaletteEnd) {
    return nubus_lanes(register_read(address, beam), address, bytes);
  }
  std::uint32_t value = 0;
  for (int i = 0; i < bytes; ++i) {
    value = (value << 8) | peek(address + static_cast<std::uint32_t>(i));
  }
  return value;
}

std::uint8_t Mdc824Card::peek(std::uint32_t address) const {
  if (address < kMemorySpace) {
    std::size_t at = address;
    if ((control_ & kPackedRgb) != 0) {
      if ((address & 3) == 0) {
        return 0; // a longword's first byte has no memory behind it
      }
      at = std::size_t{address >> 2} * 3 + (address & 3) - 1;
    }
    return at < memory_.size() ? memory_[at] : 0;
  }
  const auto rom_start = static_cast<std::uint32_t>(kNubusSlotSize - rom_.size());
  return address >= rom_start && address < kNubusSlotSize ? rom_[address - rom_start] : 0;
}

void Mdc824Card::write(std::uint32_t address, std::uint32_t value, int bytes) {
  if (address >= kMemorySpace) {
    register_write(address, nubus_smear(value, bytes));
    return;
  }
  if ((control_ & kPackedRgb) == 0) {
    nubus_store(memory_, address, value, bytes);
    return;
  }
  for (int i = 0; i < bytes; ++i) {
    const std::uint32_t place = address + static_cast<std::uint32_t>(i);
    const std::size_t at = std::size_t{place >> 2} * 3 + (place & 3) - 1;
    if ((place & 3) != 0 && at < memory_.size()) {
      memory_[at] = static_cast<std::uint8_t>(value >> (8 * (bytes - 1 - i)));
    }
  }
}

void Mdc824Card::draw(int row, std::span<std::uint32_t> pixels) const {
  constexpr std::uint32_t kBlack = 0xff000000;
  const std::size_t width = std::min(pixels.size(), static_cast<std::size_t>(raster().width));
  if ((control_ & kTransfer) == 0) {
    std::fill_n(pixels.begin(), width, kBlack);
    return;
  }
  // a monochrome monitor is driven by the blue output
  const auto shown = [&](std::uint32_t colour) {
    return monochrome() ? kBlack | (colour & 0xff) * 0x010101u : colour;
  };
  const bool true_colour = depth_ == kTrueColour;
  const std::size_t start = std::size_t{base_} << ((true_colour ? 6 : 5) + ((control_ & kConvolution) != 0 ? 1 : 0));
  std::size_t source = start + static_cast<std::size_t>(row) * (std::size_t{stride_} << (true_colour ? 3 : 2));
  const auto next = [&] { return memory_[source++ % memory_.size()]; };
  if (true_colour) {
    for (std::size_t x = 0; x < width; ++x) {
      const std::uint32_t red = next();
      const std::uint32_t green = next();
      const std::uint32_t blue = next();
      pixels[x] = shown(kBlack | (red << 16) | (green << 8) | blue);
    }
    return;
  }
  const int bits = bits_per_pixel() & 0x0f;
  const int per_byte = 8 / bits;
  const int mask = (1 << bits) - 1;
  for (std::size_t x = 0; x < width;) {
    const int byte = next();
    for (int i = per_byte - 1; i >= 0 && x < width; --i) {
      pixels[x++] = shown(palette_[static_cast<std::size_t>((byte >> (i * bits)) & mask)]);
    }
  }
}

void Mdc824Card::sync_state(emu::StateArchive& archive) {
  archive.section("Mdc824Card", 1, [&] {
    archive.sync_array("Memory", std::span(memory_));
    archive.sync("Control", control_);
    archive.sync("Preload", preload_);
    archive.sync("Base", base_);
    archive.sync("Stride", stride_);
    archive.sync_array("Timings", std::span(timings_));
    archive.sync_array("Palette", std::span(palette_));
    archive.sync_array("Colour", std::span(colour_));
    archive.sync("PaletteIndex", palette_index_);
    archive.sync("PalettePart", palette_part_);
    archive.sync("Depth", depth_);
    archive.sync("InterruptDisabled", interrupt_disabled_);
    archive.sync("Interrupt", interrupt_);
  });
  if (archive.is_reading()) {
    palette_part_ %= 3;
  }
}

} // namespace vitrine::devices
