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
// - **CA2 and CB2's edge latches** (Acid800's PIA test vectors): CA2 driven low in manual mode ($34) and then put in
//   input mode for a rising edge sets CRA bit 6; CB2 driven low then high ($34, $3C) and then put in any input mode
//   sets CRB bit 6 (the Atari OS meets the latter on every SIO command). Pulse mode cancels the pending edge, handshake
//   mode doesn't; an output mode clears bit 6. With CRx bit 3 in input mode, bit 6 asserts the IRQ.
// - **Not modelled:** edges on CA2 and CB2 from outside as inputs; CA2's read strobe.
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
  // Port B's direction register: a one is an output.
  [[nodiscard]] std::uint8_t b_direction() const { return ddrb_; }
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
  [[nodiscard]] bool irq_a() const { return (cra_ & 0x81) == 0x81 || (cra_ & 0x68) == 0x48; }
  [[nodiscard]] bool irq_b() const { return (crb_ & 0x81) == 0x81 || (crb_ & 0x68) == 0x48; }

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
  bool ca2_pending_ = false;  // CA2 driven low: a rising-edge input mode next sets CRA bit 6
  bool cb2_low_ = false;      // CB2 driven low ...
  bool cb2_pending_ = false;  // ... and then high: any input mode next sets CRB bit 6
};

} // namespace vitrine::devices
