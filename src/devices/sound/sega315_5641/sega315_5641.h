// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/sound/315-5641.{h,cpp} and src/mame/sega/segapico.cpp (the queue, what a
// start puts into it, the control port's bits), copyright-holders Emmanuel Vadot

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "devices/sound/upd7759/upd7759.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <utility>

namespace vitrine::devices {

// Sega's 315-5641 (NEC D77591), the Pico's voice: a uPD7759 at twice the clock, as a slave with a queue of 64 bytes
// between it and the processor. See README.md.
class Sega315_5641 {
public:
  // The clock that run_to() counts in, which is also the synth's.
  void set_clock(int ticks_per_second);
  void set_volume(int percent) { chip_.set_volume(percent); }
  void reset();

  // Makes the sound up to `time`, in ticks from the start of the frame. Call it before anything below.
  void run_to(int time, StereoSynth& synth);
  void end_frame(int time, StereoSynth& synth);
  // Ticks until the chip next does something, or a large number when it is silent.
  [[nodiscard]] int ticks_to_event() const { return chip_.ticks_to_event(); }

  void write_data(std::uint8_t value);
  // Of the control port, the upper byte: 80h empties the queue, 08h lets the chip run, 40h starts it.
  void write_control(std::uint8_t value);
  // Bytes that still fit in the queue.
  [[nodiscard]] std::uint8_t space() const { return static_cast<std::uint8_t>((read_ - write_) & kMask); }
  [[nodiscard]] bool busy() const { return chip_.busy(); }
  // It took a byte and at least half the queue is free: the processor's interrupt.
  [[nodiscard]] bool take_ask() { return std::exchange(asks_, false); }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kMask = 0x3F;

  void feed();

  Upd7759 chip_;
  std::array<std::uint8_t, 64> queue_{};
  std::uint8_t read_ = kMask; // the last byte that was taken
  std::uint8_t write_ = 0;    // the next one's place
  std::uint8_t control_ = 0;
  bool asks_ = false;
  int time_ = 0;
};

} // namespace vitrine::devices
