// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/tube.cpp, GPL-3.0

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The Tube ULA: Acorn's link between a BBC Micro (the host) and a second processor (the parasite). Four
// FIFOs, each with a host side and a parasite side, eight registers on each side:
//   0  the control register (host: write the flags; both: read them with FIFO 1's status)
//   1  FIFO 1: 1 byte host to parasite, 24 bytes parasite to host (the OS's characters)
//   2/3  FIFO 2: 1 byte each way (commands)
//   4/5  FIFO 3: 1 or 2 bytes each way (the V flag), the fast transfers: its parasite NMI
//   6/7  FIFO 4: 1 byte each way, its interrupts (host IRQ, parasite IRQ)
// A status register reads with bit 7 "data available" and bit 6 "not full". The control flags
// (written by the host with bit 7 set to set, clear to clear, the mask in bits 0-6): Q host IRQ from
// FIFO 4, I and J parasite IRQ from FIFOs 1 and 4, M parasite NMI from FIFO 3, V FIFO 3 two-byte, P the
// parasite's reset, T the ULA's own reset. b2's model; reading an empty FIFO gives the last byte that
// crossed.
class TubeUla {
public:
  static constexpr std::size_t kFifo1Size = 24;

  void reset();

  // The host's registers (A0-A2) and the parasite's.
  std::uint8_t host_read(int reg);
  void host_write(int reg, std::uint8_t value);
  std::uint8_t parasite_read(int reg);
  void parasite_write(int reg, std::uint8_t value);
  [[nodiscard]] std::uint8_t host_peek(int reg) const;

  [[nodiscard]] bool host_irq() const { return hirq_; }
  [[nodiscard]] bool parasite_irq() const { return pirq_; }
  [[nodiscard]] bool parasite_nmi() const { return pnmi_out_; }
  // the control register's P (hold the parasite in reset) and T (clear the ULA's registers)
  [[nodiscard]] bool parasite_reset() const { return (status_ & kP) != 0; }
  [[nodiscard]] bool clearing() const { return (status_ & kT) != 0; }

  void sync_state(emu::StateArchive& ar);

private:
  static constexpr std::uint8_t kQ = 0x01, kI = 0x02, kJ = 0x04, kM = 0x08, kV = 0x10, kP = 0x20, kT = 0x40;
  static constexpr std::uint8_t kAvailable = 0x80, kNotFull = 0x40;

  // a FIFO side's status: the two flags
  struct Side {
    bool available = false, not_full = true;
    [[nodiscard]] std::uint8_t value() const { return static_cast<std::uint8_t>((available ? kAvailable : 0) | (not_full ? kNotFull : 0)); }
  };
  static void latch_read(Side& self, Side& other);
  static void latch_write(Side& self, Side& other);
  std::uint8_t read3(Side& self, Side& other, std::array<std::uint8_t, 2>& fifo, std::uint8_t& n, std::uint8_t dummy);
  void write3(Side& self, Side& other, std::array<std::uint8_t, 2>& fifo, std::uint8_t& n, std::uint8_t value);
  void update_hirq() { hirq_ = (status_ & kQ) != 0 && h4_.available; }
  void update_pirq() { pirq_ = ((status_ & kI) != 0 && p1_.available) || ((status_ & kJ) != 0 && p4_.available); }
  void update_pnmi() { pnmi_out_ = (status_ & kM) != 0 && pnmi_; }

  std::uint8_t status_ = 0;
  bool hirq_ = false, pirq_ = false, pnmi_ = false, pnmi_out_ = false;

  Side h1_, p1_;
  std::uint8_t h2p1_ = 0;
  std::array<std::uint8_t, kFifo1Size> p2h1_{};
  std::uint8_t p2h1_w_ = 0, p2h1_r_ = 0, p2h1_n_ = 0;

  Side h2_, p2_;
  std::uint8_t h2p2_ = 0, p2h2_ = 0;

  Side h3_, p3_;
  std::array<std::uint8_t, 2> p2h3_{}, h2p3_{};
  std::uint8_t p2h3_n_ = 0, h2p3_n_ = 0;

  Side h4_, p4_;
  std::uint8_t h2p4_ = 0, p2h4_ = 0;

  std::uint8_t last_p2h_ = 0, last_h2p_ = 0;
};

} // namespace vitrine::devices
