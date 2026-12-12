// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2), src/beeb/src/6522.cpp and
//               src/beeb/include/beeb/6522.h, GPL-3.0

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The Rockwell/Synertek 6522 VIA, clocked at 1 MHz, a half-cycle at a time as b2 models it (and
// measured on the BBC Micro with b2's and Kevin Edwards' timing tests):
//
//   phi2 -> phi1 (phi2_trailing): writes have completed; the timers count and reload; the control
//                                 lines are sampled; the port pins settle
//   phi1 -> phi2 (phi2_leading):  a timeout raises its interrupt flag; PB7 toggles; PB6 is sampled
//                                 for T2's pulse counting
//
// The split is why a timer's first period is N + 1.5 cycles and every later one N + 2.
//
// The machine drives the inputs between the halves: the port pins (a.p, b.p: each half starts them at
// the outputs, inputs pulled high, for the machine to pull low) and CA1/CB1 and the CA2/CB2 inputs
// (reset high after each trailing edge, for the machine to pull low). Both edge functions return
// whether IRQ is asserted.
//
// The shift register keeps its value but doesn't shift (b2's model; nothing on the BBC uses it).
class Via6522 {
public:
  struct Port {
    std::uint8_t or_ = 0;    // the output register
    std::uint8_t ddr = 0;    // 1: an output
    std::uint8_t p = 0xFF;   // the pins
    std::uint8_t p_latch = 0xFF;
    std::uint8_t c1 = 0, old_c1 = 0;
    std::uint8_t c2 = 0, old_c2 = 0;
    std::uint8_t pulse = 0;
  };

  enum Irq : std::uint8_t { kCa2 = 1, kCa1 = 2, kSr = 4, kCb2 = 8, kCb1 = 16, kT2 = 32, kT1 = 64 };

  Port a, b;
  std::uint8_t ifr = 0, ier = 0;

  void reset() { *this = Via6522(); }

  // A register access (the low four address bits). Reads have side effects (flags cleared, handshakes).
  std::uint8_t read(int reg);
  void write(int reg, std::uint8_t value);
  // A read without side effects (tools).
  [[nodiscard]] std::uint8_t peek(int reg) const;

  bool phi2_leading();
  bool phi2_trailing();

  [[nodiscard]] std::uint8_t pcr() const { return pcr_; }
  [[nodiscard]] std::uint8_t acr() const { return acr_; }
  [[nodiscard]] bool irq() const { return (ier & ifr & 0x7F) != 0; }
  [[nodiscard]] std::uint16_t t1() const { return t1_; }
  [[nodiscard]] std::uint16_t t2() const { return t2_; }
  // PB7's level as driven: T1's output with ACR bit 7 set (the pin as an output whatever DDRB says), else the
  // port's (the Oric's tape output: its ROM writes the signal with T1)
  [[nodiscard]] bool pb7() const { return (acr_ & 0x80) != 0 ? t1_pb7_ != 0 : (b.p & 0x80) != 0; }

  void sync_state(emu::StateArchive& ar);

private:
  // the Cx2 control modes (PCR bits 1-3 / 5-7)
  enum Cx2 : int { kInNeg = 0, kInIndNeg = 1, kInPos = 2, kInIndPos = 3, kOutHandshake = 4, kOutPulse = 5,
                   kOutLow = 6, kOutHigh = 7 };

  [[nodiscard]] std::uint8_t read_irb() const;
  [[nodiscard]] std::uint8_t read_ira() const { return (acr_ & 0x01) != 0 ? a.p_latch : a.p; }
  void tick_control(Port& port, bool latching, int pcr_bits, std::uint8_t cx2_mask);

  std::uint8_t t1ll_ = 250, t1lh_ = 202, t2ll_ = 0, t2lh_ = 0, sr_ = 0, acr_ = 0, pcr_ = 0;
  std::uint16_t t1_ = 0, t2_ = 0;
  bool t1_reload_ = false, t1_pending_ = false, t1_timeout_ = false;
  bool t2_reload_ = false, t2_pending_ = false, t2_timeout_ = false, t2_count_ = true;
  std::uint8_t t1_pb7_ = 0;  // T1's output on PB7
  std::uint8_t old_pb_ = 0;  // for counting PB6 pulses
};

} // namespace vitrine::devices
