// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"

#include <array>
#include <cstdint>
#include <memory>

namespace vitrine::devices {

// Yamaha's YM3812 (OPL2) or YMF262 (OPL3), clocked at an integer multiple of the host's sound clock. The host brings
// the chip up to the present before each access. Its times are relative to the start of the frame.
class YmOpl {
public:
  enum class Kind : std::uint8_t { kOpl2, kOpl3 };
  YmOpl(Kind kind, int multiplier);
  ~YmOpl();

  void reset();
  void run_to(int time, StereoSynth& synth);
  // The next frame's time 0 is `length` from this one's.
  void end_frame(int length);
  // For a machine whose clock isn't a part of the chip's: the next sample, left and right, without the gain. It takes
  // the place of run_to() and end_frame(), and comes kOpl2Rate or kOpl3Rate times a second.
  std::array<int, 2> next_sample();
  static constexpr int kOpl2Rate = 49'716;
  static constexpr int kOpl3Rate = 49'716;

  // Ports 0 and 1 are the address and the data; the OPL3 has a second pair for its second half.
  void write(int port, std::uint8_t value);
  std::uint8_t read(int port);
  [[nodiscard]] bool interrupt() const;

  // How loud each side is in the mix, of 256.
  void set_gain(int left, int right);

  void sync_state(emu::StateArchive& archive);

private:
  struct Engine;
  std::unique_ptr<Engine> engine_;
};

} // namespace vitrine::devices
