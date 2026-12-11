// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// Motorola's MC6821 PIA (README.md): two 8-bit ports, each with a data direction register and a control register,
// and the control lines. Written from Motorola's data sheet.
//
// - **Registers** (RS1, RS0): 0 port A's data (with CRA bit 2 set) or its DDR (bit 2 clear), 1 CRA, 2 and 3 the same
//   for port B.
// - **Port A** reads its pins (an output pin as driven, an input pin as the outside world holds it: `input_a`);
//   **port B** reads its output register where it is an output.
// - **CA1 and CB1** are interrupt inputs: the edge CRx bit 1 picks (1 rising, 0 falling) sets CRx bit 7, and pulls
//   IRQA/IRQB while CRx bit 0 enables it. Reading the port's data register (read_access, the bus's read) clears
//   the flags.
// - **CA2 and CB2 as outputs** (CRx bit 5 set): bit 4 set, they follow CRx bit 3. CB2 with bit 4 clear: a write of
//   port B's data takes it low (bit 3 set: for one cycle, a pulse; bit 3 clear: until CB1's active edge).
//   `cb2_fell()` reports each high-to-low step since the last call, so a printer can take port B's byte.
// - **Not modelled:** CA2 and CB2 as interrupt inputs; CA2's read strobe.
class Mc6821 {
public:
  void reset();
  // A register as the bus would read it, without side effects.
  [[nodiscard]] std::uint8_t read(int reg) const;
  // The bus's read: a data register read clears its port's interrupt flags.
  [[nodiscard]] std::uint8_t read_access(int reg);
  void write(int reg, std::uint8_t value);

  // The pins as the outside world holds them where they are inputs (port A has pull-ups: &FF with nothing there).
  std::uint8_t input_a = 0xFF;
  std::uint8_t input_b = 0xFF;

  // The ports as driven: an output pin's level, an input pin pulled high.
  [[nodiscard]] std::uint8_t a_output() const { return static_cast<std::uint8_t>((ora_ & ddra_) | ~ddra_); }
  [[nodiscard]] std::uint8_t b_output() const { return static_cast<std::uint8_t>((orb_ & ddrb_) | ~ddrb_); }
  // The registers as written (for tools).
  [[nodiscard]] std::uint8_t cra() const { return cra_; }
  [[nodiscard]] std::uint8_t crb() const { return crb_; }
  [[nodiscard]] bool ca2() const { return ca2_; }
  [[nodiscard]] bool cb2() const { return cb2_; }
  // Whether CB2 has gone from high to low since the last call.
  bool cb2_fell() {
    const bool f = cb2_fell_;
    cb2_fell_ = false;
    return f;
  }

  // The interrupt inputs' levels.
  void set_ca1(bool level);
  void set_cb1(bool level);
  // IRQA and IRQB (true: asserted).
  [[nodiscard]] bool irq_a() const { return (cra_ & 0x81) == 0x81; }
  [[nodiscard]] bool irq_b() const { return (crb_ & 0x81) == 0x81; }

  void sync_state(emu::StateArchive& ar);

private:
  void set_cb2(bool level);
  void update_ca2();

  std::uint8_t ora_ = 0, ddra_ = 0, cra_ = 0;  // (CRx bits 6-7 are the flags)
  std::uint8_t orb_ = 0, ddrb_ = 0, crb_ = 0;
  bool ca1_ = true, cb1_ = true;
  bool ca2_ = true;
  bool cb2_ = true;
  bool cb2_fell_ = false;
};

} // namespace vitrine::devices
