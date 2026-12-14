// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The Intel 8255 programmable peripheral interface in mode 0: three 8-bit ports (C as two nibbles),
// each input or output by the control word, port C's bits set and reset one at a time. What hangs off
// the ports is the machine's, through `Listener`:
//
//   void ppi_port_a_output(int value);       // port A written while an output (the CPC's PSG bus)
//   int ppi_port_a_input();                  // port A's pins as an input
//   int ppi_port_b_input();                  // port B's pins
//   void ppi_port_b_output(int value);       // optional: port B written while an output
//   void ppi_port_c_output(int latch, bool lower_out, bool upper_out);  // port C's latch changed
//   int ppi_port_c_pins();                   // port C's pins where they are inputs
//
// `asic_quirks`: the Plus range's AMS40489 emulates the PPI in its ASIC, with differences programs
// detect it by (ACCC p. 295, Kevin Thacker's asicppi): a mode write leaves port C alone, port B reads
// its inputs whatever its direction, port C reads back its latch, and the control port answers a read.
template <class Listener>
class Ppi8255 {
public:
  explicit Ppi8255(Listener& l) : l_(l) { reset(); }

  bool asic_quirks = false;

  // The CPC's decode: bits 9-8 of the address pick the port; bit 11 low selects the chip.
  [[nodiscard]] int read(int function) {
    switch (function & 3) {
    case 0: return port_a_in();
    case 1: return port_b_in();
    case 2: return port_c_in();
    default: return asic_quirks ? (dir_a_input() ? port_a_in() : 0) : 0;
    }
  }
  void write(int function, int value) {
    switch (function & 3) {
    case 0:
      regs_[0] = static_cast<std::uint8_t>(value);
      if (!dir_a_input()) {
        l_.ppi_port_a_output(value);
      }
      break;
    case 1:
      regs_[1] = static_cast<std::uint8_t>(value);
      if (!dir_b_input()) {
        if constexpr (requires(Listener& listener) { listener.ppi_port_b_output(0); }) {
          l_.ppi_port_b_output(regs_[1]);
        }
      }
      break;
    case 2:
      regs_[2] = static_cast<std::uint8_t>(value);
      l_.ppi_port_c_output(regs_[2], !dir_cl_input(), !dir_cu_input());
      break;
    default: write_control(value); break;
    }
  }

  // The bus the port A latch presents, or the pulled-up &FF of an undriven bus when it is an input
  // (Arnold's psg test).
  [[nodiscard]] int port_a_bus() const { return dir_a_input() ? 0xFF : regs_[0]; }
  [[nodiscard]] std::uint8_t port_c_latch() const { return regs_[2]; }
  [[nodiscard]] bool dir_a_input() const { return (regs_[3] & 0x10) != 0; }
  [[nodiscard]] bool dir_b_input() const { return (regs_[3] & 0x02) != 0; }
  [[nodiscard]] bool dir_cl_input() const { return (regs_[3] & 0x01) != 0; }
  [[nodiscard]] bool dir_cu_input() const { return (regs_[3] & 0x08) != 0; }

  void reset() { regs_.fill(0xFF); }

  void sync_state(emu::StateArchive& ar) {
    ar.section("ppi8255", 1, [&] { ar.sync_array("regs", std::span(regs_)); });
  }

private:
  void write_control(int data) {
    if ((data & 0x80) != 0) {
      // a mode word: every port to 0 (not port C on the ASIC)
      regs_[3] = static_cast<std::uint8_t>(data);
      regs_[0] = 0;
      regs_[1] = 0;
      if (!asic_quirks) {
        regs_[2] = 0;
      }
      return;
    }
    // bit set/reset on port C
    const int mask = 1 << ((data >> 1) & 7);
    regs_[2] = static_cast<std::uint8_t>((data & 1) != 0 ? regs_[2] | mask : regs_[2] & ~mask);
    l_.ppi_port_c_output(regs_[2], !dir_cl_input(), !dir_cu_input());
  }

  [[nodiscard]] int port_a_in() { return dir_a_input() ? l_.ppi_port_a_input() : regs_[0]; }
  [[nodiscard]] int port_b_in() { return dir_b_input() || asic_quirks ? l_.ppi_port_b_input() : regs_[1]; }
  [[nodiscard]] int port_c_in() {
    if (asic_quirks) {
      return regs_[2];
    }
    int in_mask = (dir_cu_input() ? 0xF0 : 0) | (dir_cl_input() ? 0x0F : 0);
    return (regs_[2] & ~in_mask) | (l_.ppi_port_c_pins() & in_mask);
  }

  Listener& l_;
  std::array<std::uint8_t, 4> regs_{};
};

} // namespace vitrine::devices
