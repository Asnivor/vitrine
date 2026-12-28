// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/BBCMicro_Update.inl (the
//               parasite's bus and its boot mode), GPL-3.0

#pragma once

#include "devices/cpu/m6502/m6502.h"
#include "devices/io/tube/tube_ula.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <vector>

namespace vitrine::cores::bbc {

// Acorn's 6502 Second Processor: a 65C02 at 3 MHz with 64K of RAM, on the far side of the Tube ULA. Its
// bus: the Tube's parasite registers at &FEF0-&FEFF (A0-A2), RAM everywhere else. At reset it is in boot
// mode: reads from &F000-&FFFF come from its 2K client ROM (mirrored), so it starts in the ROM; the first
// access to the Tube leaves boot mode and the RAM shows through. (b2's model.)
class SecondProcessor {
public:
  SecondProcessor(std::vector<std::uint8_t> rom, devices::TubeUla& tube);
  SecondProcessor(const SecondProcessor&) = delete;
  SecondProcessor& operator=(const SecondProcessor&) = delete;

  void power_on();
  // One of its clocks: the Tube's lines in, a cycle run.
  void tick();
  // Held in reset by the Tube's P flag (the host's BREAK resets the ULA, which resets it too).
  void hold_reset();

  [[nodiscard]] std::vector<std::uint8_t>& ram() { return ram_; }
  [[nodiscard]] std::uint16_t pc() const { return cpu_.PC; }

  void sync_state(emu::StateArchive& ar);

private:
  struct Bus {
    SecondProcessor* p = nullptr;
    std::uint8_t read(std::uint16_t a);
    void write(std::uint16_t a, std::uint8_t v);
  };

  std::vector<std::uint8_t> rom_;
  devices::TubeUla& tube_;
  Bus bus_{this};
  devices::M6502<Bus> cpu_{bus_, devices::M6502Variant::Cmos65C12};
  std::vector<std::uint8_t> ram_ = std::vector<std::uint8_t>(0x10000, 0);
  bool boot_ = true;
};

} // namespace vitrine::cores::bbc
