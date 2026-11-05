// SPDX-License-Identifier: BSD-3-Clause
// Copyright-holders: Nigel Barnes (thanks to Darren Izzard)
// Derived from: MAME src/devices/bus/bbc/1mhzbus/m5000.cpp @ d0f1c15a0f6df2dd51a754cb46e6175b7079c8f2 (htmusic_device)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Hybrid Technology's music synthesiser (README.md): the DSP of the Music 500 (Acorn's ANV02), the Music 5000
// and the Music 3000 expander. Sixteen channels, each a 24-bit phase accumulator stepping through one of
// fourteen 128-byte waveforms in a 2K wave RAM that the host writes, an 8-bit log-domain amplitude, an antilog
// to 12 bits (as the Am6070 DAC), and a pan position. Each channel has two register sets (the second for
// modulation and "synchronisation"). The DSP takes eight steps of its 6 MHz clock a channel, so every channel
// once in 128 clocks: a stereo sample at 46,875 Hz.
//
// The registers live in the wave RAM's top page (&700-&7FF): per channel frequency (three bytes, bit 0 of the
// low one disabling it), waveform, amplitude and control (modulate, invert, pan).
class HtMusic {
public:
  static constexpr int kClocksPerChannel = 8;
  static constexpr int kChannels = 16;

  HtMusic();

  void reset();
  void ram_write(int address, std::uint8_t value) { wave_ram_[static_cast<std::size_t>(address & 0x7FF)] = value; }
  [[nodiscard]] std::uint8_t ram(int address) const { return wave_ram_[static_cast<std::size_t>(address & 0x7FF)]; }

  // One channel's eight DSP steps; true at the end of a sample (all sixteen channels done).
  bool step_channel();
  // The sample as the channels stand: left and right, each up to +-128,496 (all sixteen at full scale).
  [[nodiscard]] int left() const;
  [[nodiscard]] int right() const;

  void sync_state(emu::StateArchive& ar);

private:
  std::array<std::uint16_t, 128> antilog_{};
  std::array<std::uint8_t, 0x800> wave_ram_{};
  std::array<std::uint32_t, kChannels> phase_{};
  std::uint8_t counter_ = 0;  // the channel (4 bits) of the 128-clock cycle, times 8
  bool modulate_ = false;
  std::array<std::int32_t, kChannels> sam_l_{}, sam_r_{};
};

} // namespace vitrine::devices
