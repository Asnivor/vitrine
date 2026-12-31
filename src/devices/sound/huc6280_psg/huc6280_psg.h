// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include <array>
#include <cstdint>

namespace vitrine::devices {
class StereoSynth;

// HuC6280 sound generator. Call run_to before register changes and at frame end,
// with master clocks relative to the beginning of the frame. Writes change the
// level immediately. The host drains the shared stereo synthesiser once per frame.
class HuC6280Psg {
public:
  struct Channel {
    std::array<std::uint8_t, 32> wave{};
    int frequency = 0, position = 0, sample = 0;
    int control = 0, balance = 0, noise = 0;
    int remaining = 0;
    std::uint32_t shift = 1;
    int left = 0, right = 0;
  };
  std::array<Channel, 6> channels_{};
  int selected_ = 0, master_ = 0, lfo_rate_ = 0, lfo_control_ = 0;
  int time_ = 0;
  int gain_ = 256; // in 256ths: how loud the chip it is part of has it; not state

  void run_to(int target, StereoSynth& synth);
  void write(int port, std::uint8_t value, StereoSynth& synth);
  void end_frame(int target, StereoSynth& synth) {
    run_to(target, synth);
    time_ = 0;
  }

private:
  int period(int index) const;
  bool inaudible(int index) const;
  void output(int index, StereoSynth& synth);
  void clock(int index);
};
} // namespace vitrine::devices
