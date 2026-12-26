// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Sandro Ronco
// Derived from: MAME src/devices/machine/lh5810.cpp (`lh5810_device`)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Sharp's LH5810 (and LH5811) input/output port chip, the LH5801's companion (README.md): ports A and B of eight
// lines each with a direction register, eight outputs of port C, an interrupt mask and flags, and a serial part whose
// registers are kept. The machine gives the ports' inputs when it reads, and asks for the interrupt line's level.
class Lh5810 final {
public:
  enum Register : int {
    kReset = 4,
    kU = 5,   // serial: received byte
    kL = 6,   // serial: byte to send
    kF = 7,   // serial: the two modulation clocks
    kOpc = 8, // port C
    kG = 9,   // serial: the clocks' control
    kMsk = 10,
    kIf = 11,
    kDda = 12,
    kDdb = 13,
    kOpa = 14,
    kOpb = 15,
  };

  void reset() { reg_ = {}; }

  [[nodiscard]] std::uint8_t read(int address, std::uint8_t a_in, std::uint8_t b_in) {
    const int reg = address & 0x0F;
    switch (reg) {
    case kIf:
      return static_cast<std::uint8_t>((reg_[kIf] & 0xFD) | (pb7(b_in) ? 2 : 0));
    case kMsk: // the interrupt line and PB7 are read with the mask
      return static_cast<std::uint8_t>((reg_[kMsk] & 0x0F) | (interrupt(b_in) ? 0x10 : 0) | (pb7(b_in) ? 0x20 : 0));
    case kOpa:
      return static_cast<std::uint8_t>((reg_[kOpa] & reg_[kDda]) | (a_in & ~reg_[kDda]));
    case kOpb:
      return static_cast<std::uint8_t>((reg_[kOpb] & reg_[kDdb]) | (b_in & ~reg_[kDdb]));
    case kU:
    case kL:
    case kF:
    case kOpc:
    case kG:
    case kDda:
    case kDdb:
      return reg_[static_cast<std::size_t>(reg)];
    default:
      return 0;
    }
  }

  void write(int address, std::uint8_t value) {
    const int reg = address & 0x0F;
    switch (reg) {
    case kU: // writing U takes the "received" flag away
      reg_[kIf] &= 0xFB;
      reg_[kU] = value;
      break;
    case kL: // and writing L the "sent" flag
      reg_[kIf] &= 0xF7;
      reg_[kL] = value;
      break;
    case kMsk:
      reg_[kMsk] = value & 0x0F;
      break;
    case kIf: // only the two lowest flags can be written
      reg_[kIf] = static_cast<std::uint8_t>((reg_[kIf] & 0xFC) | (value & 0x03));
      break;
    case kOpa:
      reg_[kOpa] = static_cast<std::uint8_t>((value & reg_[kDda]) | (reg_[kOpa] & ~reg_[kDda]));
      break;
    case kOpb:
      reg_[kOpb] = static_cast<std::uint8_t>((value & reg_[kDdb]) | (reg_[kOpb] & ~reg_[kDdb]));
      break;
    case kF:
    case kOpc:
    case kG:
    case kDda:
    case kDdb:
      reg_[static_cast<std::size_t>(reg)] = value;
      break;
    default:
      break;
    }
  }

  // The pins: a line that is an input reads as high from outside.
  [[nodiscard]] std::uint8_t port_a() const { return static_cast<std::uint8_t>(reg_[kOpa] | ~reg_[kDda]); }
  [[nodiscard]] std::uint8_t port_b() const { return static_cast<std::uint8_t>(reg_[kOpb] | ~reg_[kDdb]); }
  [[nodiscard]] std::uint8_t port_c() const { return reg_[kOpc]; }
  [[nodiscard]] std::uint8_t reg(int number) const { return reg_[static_cast<std::size_t>(number & 0x0F)]; }

  // The INT pin: PB7 as an input, or one of the other flags, where the mask lets it through.
  [[nodiscard]] bool interrupt(std::uint8_t b_in) const {
    return (pb7(b_in) && (reg_[kMsk] & 0x02) != 0) || (reg_[kIf] & reg_[kMsk] & 0x0D) != 0;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("lh5810", 1, [&] { archive.sync_array("reg", std::span(reg_)); });
  }

private:
  [[nodiscard]] bool pb7(std::uint8_t b_in) const { return (b_in & ~reg_[kDdb] & 0x80) != 0; }

  std::array<std::uint8_t, 16> reg_{};
};

} // namespace vitrine::devices
