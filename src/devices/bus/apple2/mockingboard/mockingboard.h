// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/via6522/via6522.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Sweet Micro Systems' Mockingboard for the Apple II's slots: two 6522s, each with an AY-3-8913 on its ports, one heard
// on the left and one on the right. It has no ROM: the 6522s are in the slot's page, the second from $80, and their
// timers interrupt the processor.
class Mockingboard {
public:
  // `chip_hz`: the bus's clock, which the sound chips run on. `host_hz`: the clock that `time` is counted in.
  Mockingboard(int chip_hz, int host_hz);

  void reset();

  // The bus cycle's two edges, round the processor's access.
  void begin_cycle() {
    for (auto& half : halves_) {
      static_cast<void>(half.via.phi2_leading());
    }
  }
  void end_cycle() {
    for (auto& half : halves_) {
      static_cast<void>(half.via.phi2_trailing());
      if (half.mode == kRead && half.selected) {
        auto& port = half.via.a;
        port.p = static_cast<std::uint8_t>(port.p & (half.ay.read() | port.ddr));
      }
    }
  }
  [[nodiscard]] bool irq() const { return halves_[0].via.irq() || halves_[1].via.irq(); }

  // `offset`: in the slot's page. `time`: in the frame, for the sound.
  [[nodiscard]] std::uint8_t read(std::uint8_t offset) { return half(offset).via.read(offset & 15); }
  [[nodiscard]] std::uint8_t peek(std::uint8_t offset) const { return half(offset).via.peek(offset & 15); }
  void write(std::uint8_t offset, std::uint8_t value, StereoSynth& synth, int time);

  void end_frame(StereoSynth& synth, int frame_length);

  // (0: the first, on the left)
  [[nodiscard]] const Ay3891x& chip(std::size_t index) const { return halves_[index].ay; }

  void sync_state(emu::StateArchive& ar);

private:
  // Port B's lines to the sound chip: BC1, BDIR and /RESET.
  enum Mode : std::uint8_t { kIdle = 0, kRead = 1, kWrite = 2, kLatch = 3 };

  struct Half {
    Via6522 via;
    Ay3891x ay;
    std::uint8_t mode = kIdle;
    std::uint8_t data = 0;
    bool selected = false; // the last address was one of the chip's
  };

  [[nodiscard]] Half& half(std::uint8_t offset) { return halves_[offset >> 7]; }
  [[nodiscard]] const Half& half(std::uint8_t offset) const { return halves_[offset >> 7]; }

  std::array<Half, 2> halves_;
};

} // namespace vitrine::devices
