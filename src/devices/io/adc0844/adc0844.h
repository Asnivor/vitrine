// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/machine/adc0844.cpp by Dirk Best (the multiplexer's table), BSD-3-Clause

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The National Semiconductor ADC0844: four analogue inputs through a multiplexer into an 8-bit successive-
// approximation converter (the Acorn Electron's Plus 1, for its joysticks). Writing the multiplexer address (MA0-
// MA3) starts a conversion and raises INTR; 40 us later the result is ready and INTR falls. Reading the result
// raises INTR again. The machine sets each input's level (0-255).
//
// The multiplexer address (the data sheet's table): 0-3 (and 8-11) differential pairs (CH1-CH2, CH2-CH1, CH3-CH4,
// CH4-CH3), 4-7 single-ended CH1-CH4, 12-14 pseudo-differential against CH4, 15 undefined (zero).
class Adc0844 {
public:
  Adc0844() { reset(); }

  void reset() {
    channel_ = 0x0F;
    result_ = 0xFF;
    timer_ = 0;
    intr_ = false;
  }

  // The multiplexer address; the conversion begins.
  void write(std::uint8_t value) {
    channel_ = static_cast<std::uint8_t>(value & 0x0F);
    timer_ = kConversionUs;
    intr_ = false;
  }
  std::uint8_t read() {
    intr_ = false;
    return result_;
  }
  [[nodiscard]] std::uint8_t peek() const { return result_; }
  // INTR, active low: true when a conversion has ended and its result not yet been read.
  [[nodiscard]] bool ready() const { return intr_; }

  // One microsecond.
  void tick() {
    if (timer_ > 0 && --timer_ == 0) {
      result_ = convert();
      intr_ = true;
    }
  }

  std::array<std::uint8_t, 4> inputs{128, 128, 128, 128};

  void sync_state(emu::StateArchive& ar) {
    ar.section("ADC0844", 1, [&] {
      ar.sync("channel", channel_);
      ar.sync("result", result_);
      ar.sync("timer", timer_);
      ar.sync("intr", intr_);
    });
  }

  static constexpr int kConversionUs = 40;

private:
  [[nodiscard]] std::uint8_t convert() const {
    const auto in = [&](int i) { return static_cast<int>(inputs[static_cast<std::size_t>(i - 1)]); };
    const auto diff = [](int plus, int minus) {
      const int v = 0xFF - (minus - plus);
      return static_cast<std::uint8_t>(v < 0 ? 0 : v > 0xFF ? 0xFF : v);
    };
    switch (channel_) {
    case 0x00:
    case 0x08: return diff(in(1), in(2));
    case 0x01:
    case 0x09: return diff(in(2), in(1));
    case 0x02:
    case 0x0A: return diff(in(3), in(4));
    case 0x03:
    case 0x0B: return diff(in(4), in(3));
    case 0x04: return static_cast<std::uint8_t>(in(1));
    case 0x05: return static_cast<std::uint8_t>(in(2));
    case 0x06: return static_cast<std::uint8_t>(in(3));
    case 0x07: return static_cast<std::uint8_t>(in(4));
    case 0x0C: return diff(in(1), in(4));
    case 0x0D: return diff(in(2), in(4));
    case 0x0E: return diff(in(3), in(4));
    default: return 0x00;
    }
  }

  std::uint8_t channel_ = 0x0F;
  std::uint8_t result_ = 0xFF;
  int timer_ = 0;
  bool intr_ = false;
};

} // namespace vitrine::devices
