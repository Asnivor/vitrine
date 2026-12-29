// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Peter Trauner
// Derived from: MAME @ db241df3f0 src/devices/machine/6525tpi.h and 6525tpi.cpp (the 6525 TPI)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <functional>

namespace vitrine::devices {

// The MOS 6525 TPI (Tri Port Interface): three 8-bit ports (A, B, C) with data direction registers, a
// configuration register and the interrupt machinery, as the Commodore CBM-II has two of (TPI1 for the
// IEEE-488 bus, cassette and graphics select; TPI2 for the keyboard matrix and the model's strap bits).
//
// Port C has two modes (CR bit 0, MC):
// - 0 normal: PC is an ordinary port; lines 0-4 are interrupt inputs when their DDRC bit is 1; an active
//   edge latches a bit in AIR and, while the pin's interrupt is enabled, raises IRQ. Bit 5 of CR's
//   intermediate latch marks the IRQ output.
// - 1 interrupt mode: reading PC returns the interrupt latch (lines 0-4 latched events, bit 5 IRQ, bits
//   6 and 7 the CA and CB handshake outputs); writing PC clears the latched events whose bits are 0.
//   Reading AIR (register 7) clears them: with CR bit 1 set, the highest-priority pending source only,
//   otherwise all of them.
// CR bits 2 and 3 pick the active edge for interrupt inputs 3 and 4 (1 rising, 0 falling); inputs 0-2
// are falling-edge. CR bits 4-5 and 6-7 are the CA and CB handshake controls: 00 edge handshake, 01
// pulse, 10 manual low, 11 manual high (when CR bit 5/7 is set, the level is CR bit 4/6).
//
// The machine connects the ports through the callbacks below; none is called per CPU cycle (only on a
// register write or an outside line edge). The callback data follows MAME's: an output pin is driven
// with its port latch bit where DDR is 1 and pulled high where DDR is 0.
class Tpi6525 {
public:
  // Callbacks: the outside world's inputs (pull-ups: &FF when nothing pulls a pin low), the driven port
  // values, the CA/CB handshake outputs and the IRQ line (true = asserted).
  std::function<std::uint8_t()> in_pa, in_pb, in_pc;
  std::function<void(std::uint8_t)> out_pa, out_pb, out_pc;
  std::function<void(bool)> out_ca, out_cb;
  std::function<void(bool)> out_irq;

  Tpi6525() { reset(); }

  // Power-on state (MAME's constructor): all registers clear and the input latches pulled high.
  void reset();

  // A bus access at register 0-7. read() has the AIR read's clearing side effect; peek() has none.
  std::uint8_t read(int offset);
  [[nodiscard]] std::uint8_t peek(int offset) const;
  void write(int offset, std::uint8_t value);

  // Outside lines pulled high or low (0 = low). Port B's inputs are normally external, port C's lines 0-4
  // are the interrupt inputs and (in the CBM-II) come from the TOD clock, the IEEE-488 SRQ, the CIA and
  // the ACIA.
  void set_pb_line(int line, bool state);
  void set_pc_line(int line, bool state);
  // The CA/CB output lines as currently driven (manual modes update them on a CR write).
  [[nodiscard]] bool ca() const { return ca_; }
  [[nodiscard]] bool cb() const { return cb_; }
  // The interrupt output (true = asserted; latch bit 5).
  [[nodiscard]] bool irq() const { return (irq_latch_ & 0x20) != 0; }

  [[nodiscard]] std::uint8_t port_a() const { return port_a_; }
  [[nodiscard]] std::uint8_t port_b() const { return port_b_; }
  [[nodiscard]] std::uint8_t port_c() const { return port_c_; }
  [[nodiscard]] std::uint8_t ddr_a() const { return ddr_a_; }
  [[nodiscard]] std::uint8_t ddr_b() const { return ddr_b_; }
  [[nodiscard]] std::uint8_t ddr_c() const { return ddr_c_; }
  [[nodiscard]] std::uint8_t cr() const { return cr_; }
  [[nodiscard]] std::uint8_t air() const { return air_; }
  [[nodiscard]] std::uint8_t irq_latch() const { return irq_latch_; }

  // What a port's output pins drive: the latch where the DDR bit is 1, high where it is 0.
  [[nodiscard]] std::uint8_t driven_pa() const { return static_cast<std::uint8_t>((port_a_ & ddr_a_) | ~ddr_a_); }
  [[nodiscard]] std::uint8_t driven_pb() const { return static_cast<std::uint8_t>((port_b_ & ddr_b_) | ~ddr_b_); }
  [[nodiscard]] std::uint8_t driven_pc() const { return static_cast<std::uint8_t>((port_c_ & ddr_c_) | ~ddr_c_); }

  void sync_state(emu::StateArchive& ar);

private:
  void set_interrupt();
  void clear_interrupt();
  void portc_line_w(int line, bool state);
  void update_manual_outputs();

  std::uint8_t port_a_ = 0, ddr_a_ = 0, in_a_ = 0xFF;
  std::uint8_t port_b_ = 0, ddr_b_ = 0, in_b_ = 0xFF;
  std::uint8_t port_c_ = 0, ddr_c_ = 0, in_c_ = 0xFF;
  std::uint8_t cr_ = 0;
  std::uint8_t air_ = 0;
  std::uint8_t irq_latch_ = 0;
  bool ca_ = true, cb_ = true;
};

} // namespace vitrine::devices
