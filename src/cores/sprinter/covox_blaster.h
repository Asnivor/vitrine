// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Andrei I. Holub
// Derived from: MAME @ db241df3f0 src/mame/sinclair/sprinter.cpp (the Covox Blaster's register, rates and buffer)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::sprinter {

// The Sprinter's sound converters, 16 bits for each side. A byte written goes straight to both (a Covox), or into a
// buffer of 256 samples that is played at a steady rate (the Covox Blaster), with an interrupt at each half of it. The
// accelerator fills the buffer through page &FD.
class CovoxBlaster {
public:
  static constexpr int kTickClocks = 192; // of 42 MHz: 218.75 kHz

  void reset();
  void set_volume(int percent) { full_ = percent * ((32767 / 3) / 100); }

  void write_control(std::uint8_t value, std::int64_t clock);
  [[nodiscard]] std::uint8_t control() const { return control_; }
  void write_data(std::uint8_t value, devices::StereoSynth& synth, std::uint32_t time);
  // A byte from the accelerator: half a sample in the 16-bit mode, the low half first.
  void write_buffer(std::uint8_t value);

  [[nodiscard]] bool buffered() const { return (control_ & 0x80) != 0; }
  // Which half of the buffer it is at, as port &FE shows it.
  [[nodiscard]] bool half() const;

  [[nodiscard]] std::int64_t next_event() const { return next_sample_; }
  // The next sample, at its time. True if it asks for an interrupt.
  bool play(devices::StereoSynth& synth, std::uint32_t time);

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] bool stereo() const { return (control_ & 0x40) != 0; }
  [[nodiscard]] bool sixteen_bit() const { return (control_ & 0x20) != 0; }
  [[nodiscard]] bool interrupts() const { return (control_ & 0x10) != 0; }
  [[nodiscard]] std::int64_t period() const;
  void set_output(std::uint16_t left, std::uint16_t right, devices::StereoSynth& synth, std::uint32_t time);

  int full_ = 0;
  std::uint8_t control_ = 0;
  std::array<std::uint16_t, 256> buffer_{};
  std::uint8_t reading_ = 0;
  std::uint8_t writing_ = 0;
  bool low_half_next_ = false;
  std::int64_t next_sample_ = INT64_MAX;
  std::array<int, 2> output_{}; // as the synthesiser has it
};

} // namespace vitrine::cores::sprinter
