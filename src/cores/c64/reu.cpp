// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (C) the VICE team (Andreas Boose, Spiro Trikaliotis, Jouko Valta, Richard Hable, Ettore Perazzoli)
// Derived from: VICE @ 24875d3bab src/c64/cart/reu.c (GPL-2.0-or-later), and src/ram.c's ram_init_with_pattern for the
// power-on pattern
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/c64/reu.h"

#include <algorithm>

namespace vitrine::cores::c64 {

Reu::Reu(int size_kb) : size_kb_(size_kb) {
  const auto bytes = static_cast<unsigned>(size_kb) << 10;
  ram_.assign(bytes, 0);
  backed_ = bytes;
  if (size_kb == 128) {
    // the 1700: 64K chips, and its own wrap at 128K
    status_preset_ = 0;
    wrap_ = dram_wrap_ = 0x20000;
  } else if (size_kb > 512) {
    // larger units: the bank register's upper bits a latch on the DRAM's upper address lines
    bank_unused_ = 0;
    dram_wrap_ = bytes;
    store_mask_ = bytes - 1;
  }
  power_on();
}

void Reu::power_on() {
  // a 1764's power-on contents (VICE's measurement): 255, inverted every other byte (offset by one), every other
  // 256 bytes inverted again; then some odd blocks inverted (observed by x1541)
  for (unsigned i = 0; i < ram_.size(); ++i) {
    const std::uint8_t j = (((i + 1) / 2) & 1) != 0 ? 0xFF : 0x00;
    const std::uint8_t k = ((i / 0x100) & 1) != 0 ? 0xFF : 0x00;
    ram_[i] = static_cast<std::uint8_t>(0xFF ^ j ^ k);
  }
  const auto invert = [&](unsigned addr, unsigned len) {
    for (unsigned a = addr; a < addr + len && a < ram_.size(); ++a) {
      ram_[a] ^= 0xFF;
    }
  };
  for (unsigned b = 0; b < (static_cast<unsigned>(ram_.size()) >> 16); b += 4) {
    for (unsigned i = 0; i < 2; ++i) {
      invert(0x002a00 + ((i + b) << 16), 0x2a00);
      invert(0x008000 + ((i + b) << 16), 0x2c00);
      invert(0x00d600 + ((i + b) << 16), 0x2a00);
    }
    for (unsigned i = 0; i < 2; ++i) {
      invert(0x020000 + ((i + b) << 16), 0x2a00);
      invert(0x025400 + ((i + b) << 16), 0x2c00);
      invert(0x02ac00 + ((i + b) << 16), 0x2a00);
    }
  }
  reset();
  floating_ = 0xFF;
}

void Reu::reset() {
  status_ = status_preset_;
  command_ = 0x10;  // the $FF00 trigger off
  base_c64_ = shadow_c64_ = 0;
  base_reu_ = shadow_reu_ = 0;
  length_ = shadow_length_ = 0xFFFF;
  bank_ = shadow_bank_ = bank_unused_;
  int_mask_ = 0x1F;
  addr_control_ = 0x3F;
  pending_ = active_ = false;
  phase_ = 0;
  tail_ = ending_ = false;
  ba_before_ = false;
  wrote_ = false;
}

std::uint8_t Reu::peek(int reg) const {
  switch (reg & 0x1F) {
  case 0x00: return status_;
  case 0x01: return command_;
  case 0x02: return static_cast<std::uint8_t>(base_c64_ & 0xFF);
  case 0x03: return static_cast<std::uint8_t>(base_c64_ >> 8);
  case 0x04: return static_cast<std::uint8_t>(base_reu_ & 0xFF);
  case 0x05: return static_cast<std::uint8_t>(base_reu_ >> 8);
  case 0x06: return static_cast<std::uint8_t>(bank_ | bank_unused_);
  case 0x07: return static_cast<std::uint8_t>(length_ & 0xFF);
  case 0x08: return static_cast<std::uint8_t>(length_ >> 8);
  case 0x09: return int_mask_;
  case 0x0A: return addr_control_;
  default: return 0xFF;
  }
}

std::uint8_t Reu::read(int reg) {
  reg &= 0x1F;
  std::uint8_t v = peek(reg);
  if (reg == 0x00) {
    status_ &= static_cast<std::uint8_t>(~0xE0);  // interrupt, end of block and verify error clear as read
  } else if (reg == 0x06) {
    v |= 0xF8;  // (a larger unit's upper bank bits can't be read back from its latch)
  }
  return v;
}

void Reu::write(int reg, std::uint8_t v) {
  if (active_) {
    return;
  }
  switch (reg & 0x1F) {
  case 0x01:
    // execute with the $FF00 trigger off: at once, from the next cycle; with it on, at the next write to $FF00 while
    // the command still says so (a command written without execute disarms it: VICE's rmw-trigger does so)
    command_ = v;
    if ((v & 0x90) == 0x90) {
      pending_ = true;
    }
    break;
  case 0x02: base_c64_ = shadow_c64_ = static_cast<std::uint16_t>((shadow_c64_ & 0xFF00) | v); break;
  case 0x03: base_c64_ = shadow_c64_ = static_cast<std::uint16_t>((shadow_c64_ & 0x00FF) | v << 8); break;
  case 0x04: base_reu_ = shadow_reu_ = static_cast<std::uint16_t>((shadow_reu_ & 0xFF00) | v); break;
  case 0x05: base_reu_ = shadow_reu_ = static_cast<std::uint16_t>((shadow_reu_ & 0x00FF) | v << 8); break;
  case 0x06: bank_ = shadow_bank_ = static_cast<std::uint8_t>(v & ~bank_unused_); break;
  case 0x07: length_ = shadow_length_ = static_cast<std::uint16_t>((shadow_length_ & 0xFF00) | v); break;
  case 0x08: length_ = shadow_length_ = static_cast<std::uint16_t>((shadow_length_ & 0x00FF) | v << 8); break;
  case 0x09:
    int_mask_ = static_cast<std::uint8_t>(v | 0x1F);
    // a pending end of block or verify error interrupts as soon as it's enabled
    if ((int_mask_ & 0xC0) == 0xC0 && (status_ & 0x40) != 0) {
      status_ |= 0x80;
    }
    if ((int_mask_ & 0xA0) == 0xA0 && (status_ & 0x20) != 0) {
      status_ |= 0x80;
    }
    break;
  case 0x0A: addr_control_ = static_cast<std::uint8_t>(v | 0x3F); break;
  default: break;
  }
}

void Reu::ff00_written() {
  if ((command_ & 0x90) == 0x80 && !active_) {
    pending_ = true;
  }
}

std::uint8_t Reu::read_ram(unsigned addr) const {
  addr &= dram_wrap_ - 1;
  return addr < backed_ ? ram_[addr] : floating_;
}

void Reu::write_ram(unsigned addr, std::uint8_t value) {
  addr &= dram_wrap_ - 1;
  if (addr < backed_) {
    ram_[addr] = value;
  }
}

// The REU address on: the REC's 19 bits count and wrap (at 512K, the 1700's 128K); the upper bits stay.
unsigned Reu::next_reu(unsigned addr) const {
  unsigned next = (addr & 0x0007FFFF) + 1;
  if (next == wrap_) {
    next = 0;
  }
  return (addr & 0x00F80000) | next;
}

void Reu::start() {
  host_ = base_c64_;
  reu_ = base_reu_ | static_cast<unsigned>(bank_) << 16;
  length_left_ = length_ != 0 ? length_ : 0x10000;
  phase_ = 0;
  wrote_ = false;
  active_ = true;
}

void Reu::finish(std::uint8_t status_bits) {
  active_ = false;
  ending_ = true;
  const unsigned reu = reu_ & store_mask_;
  status_ |= status_bits;
  if ((command_ & 0x20) == 0) {
    // no autoload: the registers where it stopped (unless fixed), the length left (1 at the end)
    if ((addr_control_ & 0x80) == 0) {
      base_c64_ = host_;
    }
    if ((addr_control_ & 0x40) == 0) {
      base_reu_ = static_cast<std::uint16_t>(reu & 0xFFFF);
      bank_ = static_cast<std::uint8_t>((reu >> 16) & 0xFF);
    }
    length_ = static_cast<std::uint16_t>(std::max(length_left_, 1) & 0xFFFF);
  } else {
    base_c64_ = shadow_c64_;
    base_reu_ = shadow_reu_;
    bank_ = shadow_bank_;
    length_ = shadow_length_;
  }
  if ((status_bits & 0x40) != 0 && (int_mask_ & 0xC0) == 0xC0) {
    status_ |= 0x80;
  }
  if ((status_bits & 0x20) != 0 && (int_mask_ & 0xA0) == 0xA0) {
    status_ |= 0x80;
  }
  command_ = static_cast<std::uint8_t>((command_ & ~0x80) | 0x10);
}

void Reu::sync_state(emu::StateArchive& ar) {
  ar.section("Reu", 2, [&] {
    ar.sync_vector("ram", ram_);
    ar.sync("status", status_);
    ar.sync("command", command_);
    ar.sync("base_c64", base_c64_);
    ar.sync("base_reu", base_reu_);
    ar.sync("length", length_);
    ar.sync("bank", bank_);
    ar.sync("int_mask", int_mask_);
    ar.sync("addr_control", addr_control_);
    ar.sync("shadow_c64", shadow_c64_);
    ar.sync("shadow_reu", shadow_reu_);
    ar.sync("shadow_length", shadow_length_);
    ar.sync("shadow_bank", shadow_bank_);
    ar.sync("pending", pending_);
    ar.sync("active", active_);
    ar.sync("host", host_);
    ar.sync("reu", reu_);
    ar.sync("length_left", length_left_);
    ar.sync("phase", phase_);
    ar.sync("swap_c64", swap_c64_);
    ar.sync("ba_before", ba_before_);
    ar.sync("wrote", wrote_);
    ar.sync("tail", tail_);
    ar.sync("ending", ending_);
    ar.sync("verify_eob", verify_eob_);
    ar.sync("floating", floating_);
    if (ar.section_version() >= 2) {
      ar.sync("read_in_ba", read_in_ba_);
      ar.sync("swap_read_in_ba", swap_read_in_ba_);
      ar.sync("swap_held", swap_held_);
    }
  });
}

} // namespace vitrine::cores::c64
