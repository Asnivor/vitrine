// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/devices/bus/nubus/nubus_m2video.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/bus/nubus/nubus.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Apple's Macintosh II Video Card (630-0153, "Toby"): 512 KB of video memory, the TFB chip (344-0001) and a Bt453
// palette, for 640 x 480 in 2, 4, 16 or 256 of 16 million colours. See README.md.
//
// Every data line of the card is inverted: what a program writes is kept, and read back, through the same inverters.
class TobyCard {
public:
  static constexpr NubusRaster kRaster{30240000, 640, 480, 864, 525};

  explicit TobyCard(std::span<const std::uint8_t> rom);
  void reset();

  [[nodiscard]] std::uint32_t read(std::uint32_t address, int bytes, const NubusBeam& beam);
  void write(std::uint32_t address, std::uint32_t value, int bytes);
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;

  // The picture has ended: the card asks for an interrupt if the program wants them.
  void start_blanking() { interrupt_ = interrupt_ || !interrupt_disabled_; }
  [[nodiscard]] bool interrupt() const { return interrupt_; }
  // Draws one line of the picture.
  void draw(int row, std::span<std::uint32_t> pixels) const;
  [[nodiscard]] int bits_per_pixel() const { return 1 << depth_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kMemorySize = 0x80000;
  // The TFB's last register, whose write puts the others to use.
  static constexpr std::size_t kMisc2 = 15;

  [[nodiscard]] std::uint8_t palette_read(std::uint32_t address);
  void palette_write(std::uint32_t address, std::uint8_t value);

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> memory_;  // as the inverters leave it
  std::array<std::uint8_t, 16> regs_{};
  std::array<std::uint8_t, 3 * 256> palette_{};
  std::uint8_t palette_index_ = 0;
  std::uint8_t palette_part_ = 0;     // red, green or blue next
  std::uint8_t depth_ = 0;            // 0 to 3: 1, 2, 4, 8 bits a pixel
  bool interrupt_disabled_ = true;
  bool interrupt_ = false;
};

} // namespace vitrine::devices
