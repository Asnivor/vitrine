// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/6522.cpp and
//               src/beeb/include/beeb/6522.h, GPL-3.0
//               and, for the shift register's shifting (opt-in): VICE (github.com/VICE-Team/svn-mirror),
//               vice/src/core/viacore.c, GPL-2.0-or-later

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
// The shift register keeps its value but doesn't shift (b2's model; nothing on the BBC uses it), unless the machine
// turns its shifting on (set_shift_register): then VICE's model of it (viacore.c), as the VIC-20 has it.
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

  void reset() {
    const bool sr = shift_register_, pb7 = pb7_on_acr_, external = external_shift_clock_;
    const bool edge_handshake = edge_handshake_;
    *this = Via6522();
    shift_register_ = sr;
    external_shift_clock_ = external;
    pb7_on_acr_ = pb7;
    edge_handshake_ = edge_handshake;
  }
  // The shift register's shifting (off: b2's model, the register holds what is written). On, after VICE's viacore.c:
  // its eight modes (ACR bits 2-4), T2's low byte an 8-bit counter in the T2 modes, the bits on CB2, the SR flag
  // after eight; CB1 as its clock is not driven out. Stays set through reset().
  void set_shift_register(bool on) { shift_register_ = on; }
  // The shift register's two modes with CB1 as its clock (011 and 111), which only do anything with shifting on: the
  // machine drives b.c1; a bit comes in from b.c2 as CB1 rises, or goes out as it falls, and the SR flag is set after
  // each eight. In mode 111 CB2 keeps the last bit shifted out, by any of the output modes. A Macintosh's keyboard is
  // clocked in and out so. Stays set through reset().
  void set_external_shift_clock(bool on) { external_shift_clock_ = on; }
  // T1's PB7 output set high as ACR bit 7 is set (VICE's via_pb7 tests, measured on a VIC-20); off: b2's model, where
  // only starting T1 (low) and its time-outs (a toggle) move it. Stays set through reset().
  void set_pb7_high_on_acr(bool on) { pb7_on_acr_ = on; }
  // The handshake output on Cx2 (mode 100) let go by Cx1's active edge, whichever PCR chooses, as the data sheet has it;
  // off: b2's model, where a low Cx1 lets it go. A Lisa's Cx1 rests low. Stays set through reset().
  void set_edge_handshake(bool on) { edge_handshake_ = on; }

  // A register access (the low four address bits). Reads have side effects (flags cleared, handshakes).
  std::uint8_t read(int reg);
  void write(int reg, std::uint8_t value);
  // A read without side effects (tools).
  [[nodiscard]] std::uint8_t peek(int reg) const;

  bool phi2_leading();
  bool phi2_trailing();

  // For a machine whose clock is many times the usual 1 MHz: after a trailing edge, how many whole cycles there are in
  // which only the timers count, as long as nobody uses the registers or moves a line. skip() passes that many at once,
  // or fewer.
  [[nodiscard]] int quiet_cycles() const;
  // The same for a machine that holds CA1, CA2, CB1 and CB2 as it drove them for the edge before, low ones too: for as
  // many cycles, if none of the four moves.
  [[nodiscard]] int held_cycles() const;
  void skip(int cycles) {
    t1_ = static_cast<std::uint16_t>(t1_ - cycles);
    t2_ = static_cast<std::uint16_t>(t2_ - cycles);
  }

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
  // Whether tick_control() would change nothing: no edge, and Cx2 already as its mode wants it.
  [[nodiscard]] static bool at_rest(const Port& port, int pcr_bits) {
    const int mode = (pcr_bits >> 1) & 7;
    const bool held = mode == kOutPulse ? port.pulse == 0 : (port.c2 != 0) == (mode != kOutLow);
    return port.c1 == port.old_c1 && port.c2 == port.old_c2 && port.c1 <= 1 && port.c2 <= 1 && held;
  }
  // Cx1 is always an input, pulled high until the machine says otherwise.
  static void let_go(Port& port) {
    port.c1 = 1;
    port.p = static_cast<std::uint8_t>(~port.ddr | (port.or_ & port.ddr));
  }
  void tick_control(Port& port, bool latching, int pcr_bits, std::uint8_t cx2_mask);

  std::uint8_t t1ll_ = 250, t1lh_ = 202, t2ll_ = 0, t2lh_ = 0, sr_ = 0, acr_ = 0, pcr_ = 0;
  std::uint16_t t1_ = 0, t2_ = 0;
  bool t1_reload_ = false, t1_pending_ = false, t1_timeout_ = false;
  bool t2_reload_ = false, t2_pending_ = false, t2_timeout_ = false, t2_count_ = true;
  std::uint8_t t1_pb7_ = 0;  // T1's output on PB7
  std::uint8_t old_pb_ = 0;  // for counting PB6 pulses

  // ---- the shift register's shifting (when on) ----
  void setup_shifting();
  void shift();
  void shift_on_cb1(bool falling, bool rising, bool cb2);
  [[nodiscard]] bool t2_eight_bit() const { return (acr_ & 0x0C) == 0x04 || (acr_ & 0x1C) == 0x10; }
  bool shift_register_ = false;
  bool pb7_on_acr_ = false;
  bool external_shift_clock_ = false;
  bool edge_handshake_ = false;
  std::uint8_t sr_state_ = 16;   // 0-15 the half-bits done, 16 finished
  std::uint8_t sr_phi2_delay_ = 0;  // the phi2 modes: the first shift a cycle after the access
  bool t2_reload_low_ = false;   // T2's low byte ran out: reloaded from the latch next, then a shift
  bool sr_t2_shift_ = false;     // a shift due (a cycle after the reload)
  std::uint8_t sr_cb2_ = 1;      // what the shift register drives on CB2
};

} // namespace vitrine::devices
