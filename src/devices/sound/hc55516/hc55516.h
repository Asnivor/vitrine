// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Aaron Giles, Jonathan Gevaryahu
// Derived from: MAME @ db241df3f0 src/devices/sound/hc55516.cpp (thanks to Zonn Moore)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// Harris's HC-55516, a delta modulation codec (CVSD): one bit a clock, which moves its output up or down by a step that
// grows while the bits stay the same. Only the decoder.
class Hc55516 {
public:
  void reset();
  // The clock and data pins. The data counts as the clock rises.
  void set_clock(bool high, bool bit);
  // The output, -512 to 511.
  [[nodiscard]] int sample() const { return integrator_; }

  void sync_state(emu::StateArchive& archive);

private:
  void clock_edge(bool rising, bool bit);

  bool clock_ = false;
  std::uint8_t recent_ = 0;      // the last bits
  std::int32_t syllabic_ = 0x3F; // the step's size, 12 bits
  std::int32_t integrator_ = 0;  // 10 bits, signed
};

} // namespace vitrine::devices
