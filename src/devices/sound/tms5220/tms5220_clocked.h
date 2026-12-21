// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "devices/sound/tms5220/tms5220.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <vector>

namespace vitrine::devices {

// A TMS5220 or TMS5200 on a machine's bus (README.md): the chip run on its own clock against the CPU's cycles,
// its /READY timer counted in chip clocks, and each 8 kHz sample stepped into the machine's stereo synth at the
// cycle it falls. The machine drives /RS and /WS and the data bus, and reads /READY and /INT.
class Tms5220Clocked {
public:
  // The speech output's level against the machine's other sound: MAME routes the BBC's speech at half its full
  // scale beside the SN76489's four channels, about two of them at full volume (7/16 of the chip's range here).
  static constexpr int kLevelNum = 7, kLevelDen = 16;

  Tms5220Clocked(std::vector<std::uint8_t> vsm_rom, std::int64_t chip_hz, std::int64_t cpu_hz,
                 Tms5220::Variant variant = Tms5220::Variant::kTms5220)
      : chip_(std::move(vsm_rom), variant), chip_hz_(chip_hz), cpu_hz_(cpu_hz) {}

  // `cycle`: CPU cycles into the frame. The chip as it stands then.
  Tms5220& at(int cycle, StereoSynth& out) {
    run_to(cycle, out);
    return chip_;
  }
  [[nodiscard]] const Tms5220& chip() const { return chip_; }
  [[nodiscard]] Tms5220& chip() { return chip_; }
  void end_frame(int frame_cycles, StereoSynth& out) {
    run_to(frame_cycles, out);
    cycle_ = 0;
  }
  void reset() {
    chip_.reset();
    phase_ = 0;
    divider_ = 0;
  }
  void sync_fields(emu::StateArchive& ar) {
    ar.sync("cycle", cycle_);
    ar.sync("phase", phase_);
    ar.sync("divider", divider_);
    ar.sync("level", level_);
    chip_.sync_state(ar);
  }

private:
  void run_to(int cycle, StereoSynth& out) {
    if (cycle <= cycle_) {
      return;
    }
    for (int c = cycle_; c < cycle; ++c) {
      phase_ += chip_hz_;
      while (phase_ >= cpu_hz_) {
        phase_ -= cpu_hz_;
        chip_.io_clock();
        if (++divider_ < Tms5220::kClockDivider) {
          continue;
        }
        divider_ = 0;
        const int level = chip_.sample() * kLevelNum / kLevelDen;
        if (level != level_) {
          out.add_delta(static_cast<std::uint32_t>(c), level - level_, level - level_);
          level_ = level;
        }
      }
    }
    cycle_ = cycle;
  }

  Tms5220 chip_;
  std::int64_t chip_hz_, cpu_hz_;
  int cycle_ = 0;
  std::int64_t phase_ = 0;
  int divider_ = 0;
  int level_ = 0;
};

} // namespace vitrine::devices
