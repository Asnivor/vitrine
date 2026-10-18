// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The 6510's (and 8500's) I/O port at $00 (the data direction register: 1 an output) and $01 (the
// data). The CPU core is the plain 6502; the machine's bus sends accesses to $00 and $01 here, as
// floooh's m6510_iorq does. What it models (VICE's c64 processor port, the C64's wiring):
// - an output pin drives the latch's bit; an input pin reads what drives it from outside;
// - `pullup` bits read 1 as inputs (on the C64 LORAM, HIRAM, CHAREN and the cassette sense: bits 0-2
//   and 4), `pulldown` bits 0 (the cassette motor, bit 5), unless the machine drives them
//   (`set_input`: the cassette sense goes low while a key is down);
// - other unconnected bits keep the level they last drove, as charge on the pin (bit 3); the `fading`
//   ones (bits 6 and 7, not bonded out on the C64) lose a 1 some time after they become inputs:
//   `fade_cycles` (about 350 000 on the 6510, 1.5 million on the 8500).
// The machine sees `outputs()`: each pin as it is driven or pulled.
class M6510Port {
public:
  struct Wiring {
    std::uint8_t pullup = 0x17;
    std::uint8_t pulldown = 0x20;
    std::uint8_t fading = 0xC0;
    std::uint64_t fade_cycles = 350'000;
  };

  M6510Port() : M6510Port(Wiring()) {}
  explicit M6510Port(Wiring wiring) : w_(wiring) {}

  void power_on() {
    ddr_ = data_ = 0;
    kept_ = 0;
    fade_at_[0] = fade_at_[1] = 0;
    driven_low_ = 0;
  }

  // An input driven from outside: `mask` pins pulled low (0) or released (1).
  void set_input_low(std::uint8_t mask, bool low) {
    driven_low_ = low ? static_cast<std::uint8_t>(driven_low_ | mask) : static_cast<std::uint8_t>(driven_low_ & ~mask);
  }

  [[nodiscard]] std::uint8_t read(int addr, std::uint64_t now) const {
    if ((addr & 1) == 0) {
      return ddr_;
    }
    return static_cast<std::uint8_t>((data_ & ddr_) | (input_pins(now) & ~ddr_));
  }

  void write(int addr, std::uint8_t value, std::uint64_t now) {
    const std::uint8_t was_out = ddr_;
    if ((addr & 1) == 0) {
      ddr_ = value;
    } else {
      data_ = value;
    }
    // the pins driven now keep their level; a fading pin that drove 1 and became an input starts to fade
    const auto driven = static_cast<std::uint8_t>(data_ & ddr_);
    kept_ = static_cast<std::uint8_t>((kept_ & ~ddr_) | (driven & ddr_));
    for (int b = 0; b < 2; ++b) {
      const auto bit = static_cast<std::uint8_t>(0x40 << b);
      if ((w_.fading & bit) != 0 && (was_out & bit) != 0 && (ddr_ & bit) == 0 && (kept_ & bit) != 0) {
        fade_at_[b] = now + w_.fade_cycles;
      }
    }
  }

  // The pins as the machine sees them: driven, else pulled up or down, else as last driven.
  [[nodiscard]] std::uint8_t outputs() const {
    return static_cast<std::uint8_t>((data_ & ddr_) | (w_.pullup & ~ddr_ & ~driven_low_));
  }
  [[nodiscard]] std::uint8_t ddr() const { return ddr_; }
  [[nodiscard]] std::uint8_t data() const { return data_; }

  void sync_state(emu::StateArchive& ar) {
    ar.section("M6510Port", 1, [&] {
      ar.sync("ddr", ddr_);
      ar.sync("data", data_);
      ar.sync("kept", kept_);
      ar.sync("fade_at6", fade_at_[0]);
      ar.sync("fade_at7", fade_at_[1]);
      ar.sync("driven_low", driven_low_);
    });
  }

private:
  [[nodiscard]] std::uint8_t input_pins(std::uint64_t now) const {
    std::uint8_t v = 0;
    for (int b = 0; b < 8; ++b) {
      const auto bit = static_cast<std::uint8_t>(1 << b);
      if ((driven_low_ & bit) != 0 || (w_.pulldown & bit) != 0) {
        continue;  // 0
      }
      if ((w_.pullup & bit) != 0) {
        v |= bit;
      } else if ((w_.fading & bit) != 0) {
        if ((kept_ & bit) != 0 && now < fade_at_[b - 6]) {
          v |= bit;
        }
      } else if ((kept_ & bit) != 0) {
        v |= bit;
      }
    }
    return v;
  }

  Wiring w_;
  std::uint8_t ddr_ = 0, data_ = 0;
  std::uint8_t kept_ = 0;        // each pin's last driven level
  std::uint64_t fade_at_[2] = {};  // when bits 6 and 7 lose their 1
  std::uint8_t driven_low_ = 0;  // inputs pulled low from outside
};

} // namespace vitrine::devices
