// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Nigel Barnes
// Derived from: MAME @ db241df3f0 src/devices/bus/bbc/tube/tube_zep100.cpp (the Torch Z80 Communicator)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/bbcmicro/torch_card.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::bbc {

namespace {

constexpr int kZ80CyclesPerTick = 2;   // 4 MHz beside the host's 2 MHz
constexpr int kResetAddress = 0x10;    // &FEF0: A4
constexpr std::uint8_t kRomOut = 0x04; // the port address bit that takes the ROM out
// port C in mode 1, as the Z80 reads it
constexpr std::uint8_t kNotOutputFull = 0x80, kInputFull = 0x02;

} // namespace

TorchCard::TorchCard(std::vector<std::uint8_t> rom) : rom_(std::move(rom)) {
  if (rom_.size() != 0x2000) {
    throw std::runtime_error("The Torch Z80 Communicator's ROM is 8K");
  }
  power_on();
}

void TorchCard::power_on() {
  std::fill(ram_.begin(), ram_.end(), std::uint8_t{0xFF}); // (MAME's pattern)
  cpu_.Reset();
  reset();
}

void TorchCard::reset() {
  via_.reset();
  ca2_ = via_.a.c2 != 0;
  cb2_ = via_.b.c2 != 0;
  ppi_ = {};
  reset_z80();
  drive_via();
}

void TorchCard::reset_z80() {
  cpu_.ResetLine();
  rom_in_ = true;
}

std::uint8_t TorchCard::host_read(int address) {
  if ((address & kResetAddress) != 0) {
    reset_z80();
    return 0xFF;
  }
  return via_.read(address & 15);
}

void TorchCard::host_write(int address, std::uint8_t value) {
  if ((address & kResetAddress) != 0) {
    reset_z80();
    return;
  }
  via_.write(address & 15, value);
}

// The 8255's lines on the VIA's: /OBF (PC7) on CA1, IBF (PC1) on CB1, port A on port A.
void TorchCard::drive_via() {
  if (ppi_.a_strobed()) {
    via_.a.p = static_cast<std::uint8_t>(via_.a.p & (ppi_.port_a | via_.a.ddr));
  }
  via_.a.c1 = ppi_.a_strobed() && ppi_.a_full ? 0 : 1;
  via_.b.c1 = ppi_.b_strobed() && !ppi_.b_full ? 0 : 1;
}

void TorchCard::tick() {
  // the VIA's outputs: CB2 is the 8255's /STB for port B (PC2), CA2 its /ACK for port A (PC6)
  const bool cb2 = via_.b.c2 != 0;
  if (cb2_ && !cb2 && ppi_.b_strobed()) {
    ppi_.port_b = static_cast<std::uint8_t>((via_.b.or_ & via_.b.ddr) | ~via_.b.ddr);
    ppi_.b_full = true;
  }
  cb2_ = cb2;
  const bool ca2 = via_.a.c2 != 0;
  if (ca2_ && !ca2) {
    ppi_.a_full = false;
  }
  ca2_ = ca2;

  // the VIA runs at 2 MHz, a whole cycle of its own between two of the host's accesses
  drive_via();
  via_.phi2_trailing();
  drive_via();
  via_.phi2_leading();

  for (int i = 0; i < kZ80CyclesPerTick; ++i) {
    cpu_.ExecuteOne();
  }
}

std::uint8_t TorchCard::status() const {
  std::uint8_t value = ppi_.port_c;
  if (ppi_.a_strobed()) {
    value = static_cast<std::uint8_t>(value | (ppi_.a_full ? 0 : kNotOutputFull) | (ppi_.a_interrupts ? 0x40 : 0) |
                                      (ppi_.a_interrupts && !ppi_.a_full ? 0x08 : 0));
  }
  if (ppi_.b_strobed()) {
    value = static_cast<std::uint8_t>(value | (ppi_.b_interrupts ? 0x04 : 0) | (ppi_.b_full ? kInputFull : 0) |
                                      (ppi_.b_interrupts && ppi_.b_full ? 0x01 : 0));
  }
  return value;
}

std::uint8_t TorchCard::port_read(std::uint16_t port) {
  if ((port & 0xF8) != 0) {
    return 0xFF;
  }
  rom_in_ = (port & kRomOut) == 0;
  switch (port & 3) {
  case 0: return ppi_.port_a;
  case 1:
    ppi_.b_full = false;
    return ppi_.port_b;
  case 2: return status();
  default: return ppi_.control;
  }
}

void TorchCard::port_write(std::uint16_t port, std::uint8_t value) {
  if ((port & 0xF8) != 0) {
    return;
  }
  switch (port & 3) {
  case 0:
    ppi_.port_a = value;
    ppi_.a_full = true;
    break;
  case 1: break; // port B is an input
  case 2: ppi_.port_c = static_cast<std::uint8_t>(value & 0x30); break;
  default:
    if ((value & 0x80) != 0) {
      ppi_ = {}; // a mode word clears the latches and the handshake
      ppi_.control = value;
      break;
    }
    // a bit of port C set or cleared: PC2 and PC6 are the interrupt enables in mode 1
    const auto bit = static_cast<std::uint8_t>(1 << ((value >> 1) & 7));
    const bool on = (value & 1) != 0;
    if (bit == 0x40) {
      ppi_.a_interrupts = on;
    } else if (bit == 0x04) {
      ppi_.b_interrupts = on;
    } else if ((bit & 0x30) != 0) {
      ppi_.port_c = static_cast<std::uint8_t>(on ? ppi_.port_c | bit : ppi_.port_c & ~bit);
    }
    break;
  }
}

void TorchCard::sync_state(emu::StateArchive& ar) {
  ar.section("TorchCard", 1, [&] {
    cpu_.sync_state(ar);
    via_.sync_state(ar);
    ar.sync_vector("ram", ram_);
    ar.sync("rom_in", rom_in_);
    ar.sync("ca2", ca2_);
    ar.sync("cb2", cb2_);
    ar.sync("control", ppi_.control);
    ar.sync("port_a", ppi_.port_a);
    ar.sync("port_b", ppi_.port_b);
    ar.sync("port_c", ppi_.port_c);
    ar.sync("a_full", ppi_.a_full);
    ar.sync("b_full", ppi_.b_full);
    ar.sync("a_interrupts", ppi_.a_interrupts);
    ar.sync("b_interrupts", ppi_.b_interrupts);
  });
}

} // namespace vitrine::cores::bbc
