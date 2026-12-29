// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) cam900
// Derived from: MAME @ db241df3f0 src/devices/sound/huc6230.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/huc6280_psg/huc6280_psg.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

class StereoSynth;

// Hudson's HuC6230, the PC-FX's "SoundBox": the HuC6280's six voices, two of ADPCM that the HuC6272 feeds, and the
// disc's sound with a volume that glides. Times are clocks from the frame's beginning, as the synthesiser's. See
// README.md.
class HuC6230 {
public:
  static constexpr int kRegisters = 0x17;
  static constexpr int kStepsALine = 2;

  HuC6230();

  void reset(int time, StereoSynth& synth);
  void write(int address, std::uint8_t value, int time, StereoSynth& synth);
  // Twice a line: the next four bits for each voice, or -1, and how many steps they last as a power of two.
  void step(const std::array<int, 2>& codes, int rate, int time, StereoSynth& synth);
  // The disc's samples, `clocks` after those before.
  void line_in(int left, int right, int clocks, int time, StereoSynth& synth);
  void end_frame(int time, StereoSynth& synth) { psg_.end_frame(time, synth); }

  void sync_state(emu::StateArchive& archive);

private:
  struct Voice {
    int level = 0;
    int step = 0; // of the table
    int change = 0;
    int changes = 0; // yet to come
    std::array<std::uint8_t, 2> volume{};
  };
  struct Glide { // the volume of the disc's sound: 0 to 1023, a step at a time
    int level = 0, target = 0, wait = 0;
    void set(int volume);
    void run(int clocks);
  };

  void output(int time, StereoSynth& synth);

  HuC6280Psg psg_;
  std::array<Voice, 2> voices_{};
  std::uint8_t control_ = 0;
  std::array<Glide, 2> glides_{};
  std::array<int, 2> line_{};
  std::array<int, 2> level_{}; // as the synthesiser has it
};

} // namespace vitrine::devices
