// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont, Vas Crabb
// Derived from: MAME @ db241df3f0 src/devices/bus/nubus/nubus_48gc.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/bus/nubus/nubus.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Apple's Macintosh Display Card 8*24 (and, with half the memory and another ROM, the 4*8): the JMFB controller, a clock
// synthesiser and a palette, for 1 to 8 bits a pixel, or 24, on whichever of Apple's monitors it finds on its cable. See
// README.md.
class Mdc824Card {
public:
  enum class Monitor : std::uint8_t {
    kRgb12,    // 512 x 384
    kRgb13,    // 640 x 480
    kPortrait, // 640 x 870, monochrome
    kRgb16,    // 832 x 624
    kRgb21,    // 1152 x 870
  };
  static constexpr std::size_t kFullMemory = 0x100000;
  static constexpr std::size_t kHalfMemory = 0x80000;

  Mdc824Card(std::span<const std::uint8_t> rom, Monitor monitor, std::size_t memory);
  void reset();

  [[nodiscard]] const NubusRaster& raster() const;

  [[nodiscard]] std::uint32_t read(std::uint32_t address, int bytes, const NubusBeam& beam) const;
  void write(std::uint32_t address, std::uint32_t value, int bytes);
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;

  // The picture has ended: the card asks for an interrupt if the program wants them.
  void start_blanking() { interrupt_ = interrupt_ || !interrupt_disabled_; }
  [[nodiscard]] bool interrupt() const { return interrupt_; }
  // Draws one line of the picture.
  void draw(int row, std::span<std::uint32_t> pixels) const;
  [[nodiscard]] int bits_per_pixel() const;

  void sync_state(emu::StateArchive& archive);

private:
  // The palette chip's modes.
  enum Depth : std::uint8_t { kOneBit = 0x0, kTwoBits = 0x4, kFourBits = 0x8, kEightBits = 0xc, kTrueColour = 0xd };
  // The control register.
  static constexpr std::uint16_t kSenseMask = 0x0e00;
  static constexpr std::uint16_t kTransfer = 0x0040;   // the picture is shown
  static constexpr std::uint16_t kConvolution = 0x0020;
  static constexpr std::uint16_t kPackedRgb = 0x0004;  // the memory appears as longwords of 24 bits
  static constexpr std::size_t kTimings = 16;

  [[nodiscard]] std::uint32_t register_read(std::uint32_t address, const NubusBeam& beam) const;
  void register_write(std::uint32_t address, std::uint32_t value);
  [[nodiscard]] std::uint16_t sense() const;
  [[nodiscard]] std::uint8_t beam_status(const NubusBeam& beam) const;
  [[nodiscard]] bool monochrome() const { return monitor_ == Monitor::kPortrait; }

  Monitor monitor_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> memory_;
  std::uint16_t control_ = 0;
  std::uint16_t preload_ = 0;
  std::uint16_t base_ = 0;
  std::uint16_t stride_ = 0;
  std::array<std::uint16_t, kTimings> timings_{};  // the controller's registers from 0x100, kept for reading back
  std::array<std::uint32_t, 256> palette_{};
  std::array<std::uint8_t, 3> colour_{};           // the one being written
  std::uint8_t palette_index_ = 0;
  std::uint8_t palette_part_ = 0;
  std::uint8_t depth_ = 0;
  bool interrupt_disabled_ = true;
  bool interrupt_ = false;
};

} // namespace vitrine::devices
