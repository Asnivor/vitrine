// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/mc68901/mc68901.h"
#include "devices/sound/lmc1992/lmc1992.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/types.h"

namespace vitrine::cores::atarist {

// STE 8-bit sample DMA. The RAM address and end compare advance at the
// selected sample rate. Microwire shifts one bit per eight 68000 clocks.
class DmaSound {
public:
  explicit DmaSound(int frequency);
  void reset();
  std::uint8_t access(int reg, bool write, std::uint8_t value);
  // True on a falling XSINT edge, including a looping buffer reload.
  bool advance(int cycles, int time, std::span<const std::uint8_t> ram, devices::Mc68901& mfp);
  bool playing() const { return (registers_[kControl] & 1) != 0; }
  emu::AudioView finish(int cycles, emu::AudioView psg);
  void sync_state(emu::StateArchive& archive);

private:
  enum Register { kControl = 1, kStart = 3, kCounter = 9, kEnd = 15, kMode = 0x21, kData = 0x22, kMask = 0x24 };
  unsigned address(int reg) const;
  void reload();
  void output(int time, int left, int right);
  void shift_wire(int cycles);

  int frequency_;
  std::array<std::uint8_t, 0x26> registers_{};
  unsigned position_ = 0;
  unsigned end_ = 0;
  unsigned command_ = 0;
  unsigned mask_ = 0;
  unsigned data_ = 0;
  int wire_cycles_ = 0;
  int phase_ = 0;
  int left_ = 0;
  int right_ = 0;
  devices::StereoSynth synth_;
  devices::Lmc1992 mixer_;
  std::array<std::int16_t, 4096> samples_{};
};
} // namespace vitrine::cores::atarist
