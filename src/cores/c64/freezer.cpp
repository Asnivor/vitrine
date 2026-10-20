// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (C) Andreas Boose, groepaz and the VICE team
// Derived from: VICE src/c64/cart/actionreplay.c and final3.c (GPL-2.0-or-later), with c64cart.c's freeze sequence
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// The freezers' parts of Cartridge (cartridge.h):
// - **The Action Replay** (CRT type 1): 32K of ROM in four 8K banks (ROMH shows the same bank as ROML) and 8K of
//   RAM. Its register at $DE00 (repeated through I/O 1; write-only, a read corrupts it with the bus): bits 0-1 the
//   mode (8K, 16K, off, Ultimax: GAME and EXROM), bits 3-4 the bank, bit 5 the RAM at ROML and $DF00 in place of
//   the ROM, bit 6 releases NMI, bit 2 switches the register off until a reset. I/O 2 shows the bank's (or the
//   RAM's) last page. Frozen: Ultimax, bank 0, the RAM in.
// - **The Final Cartridge III** (CRT type 3): 64K of ROM in four 16K banks. I/O 1 and 2 read the bank's $1E00 and
//   $1F00 pages; its register at $DFFF: bits 0-1 the bank, bit 4 EXROM (1 high), bit 5 GAME (1 high), bit 6 NMI
//   (0 pulls it), bit 7 hides the register until a freeze or reset. Frozen: Ultimax for the CPU alone (the VIC-II
//   still sees the C64's own map), the bank kept.
// - **The Freeze button** pulls NMI at once; three cycles later the cartridge takes over (VICE's timing). NMI stays
//   low until the cartridge's register lets it go.

#include "cores/c64/cartridge.h"

#include <algorithm>

namespace vitrine::cores::c64 {

void Cartridge::power_on() {
  if (type_ == Type::ActionReplay) {
    // VICE's pattern for the Action Replay's RAM (its note: still to be matched to the hardware)
    cart_ram_.resize(0x2000);
    for (unsigned i = 0; i < cart_ram_.size(); ++i) {
      const std::uint8_t j = (((i + 1) / 2) & 1) != 0 ? 0xFF : 0x00;
      const std::uint8_t k = ((i / 0x100) & 1) != 0 ? 0xFF : 0x00;
      cart_ram_[i] = static_cast<std::uint8_t>(0xFF ^ j ^ k);
    }
  }
  reset();
}

const std::uint8_t* Cartridge::bank_rom() const {
  for (const auto& c : chips_) {
    if (c.bank == bank_ && c.address == 0x8000) {
      return c.data.data();
    }
  }
  return nullptr;
}

void Cartridge::set_mode(int mode, int bank, bool export_ram) {
  export_ram_ = export_ram;
  select(bank);
  if (type_ == Type::ActionReplay) {
    romh_ = roml_;  // the same 8K at $A000 or $E000
    if (export_ram_ && !cart_ram_.empty()) {
      roml_ = cart_ram_.data();
    }
  }
  switch (mode & 3) {
    case 0: set_lines(true, false); break;   // 8K
    case 1: set_lines(true, true); break;    // 16K
    case 2: set_lines(false, false); break;  // off
    default: set_lines(false, true); break;  // Ultimax
  }
  changed = true;
}

void Cartridge::freezer_reset() {
  nmi_ = false;
  vic_off_ = false;
  freeze_cycles_ = 0;
  register_ = 0;
  active_ = true;
  register_visible_ = true;
  if (type_ == Type::ActionReplay) {
    set_mode(0, 0, false);
  } else {
    set_mode(1, 0, false);
  }
}

void Cartridge::press_freeze() {
  if (!freezer() || freeze_cycles_ > 0) {
    return;
  }
  nmi_ = true;
  freeze_cycles_ = 3;
}

void Cartridge::freeze() {
  if (type_ == Type::ActionReplay) {
    active_ = true;
    set_mode(3, 0, true);
  } else if (type_ == Type::FinalCartridge3) {
    register_visible_ = true;
    set_mode(3, bank_, false);
    vic_off_ = true;
  }
}

std::uint8_t Cartridge::freezer_peek_io1(std::uint16_t address, std::uint8_t bus) const {
  if (type_ == Type::ActionReplay) {
    return active_ ? register_ : bus;
  }
  const auto* rom = bank_rom();
  return rom != nullptr ? rom[0x1E00 | (address & 0xFF)] : bus;
}

std::uint8_t Cartridge::freezer_peek_io2(std::uint16_t address, std::uint8_t bus) const {
  if (type_ == Type::ActionReplay) {
    if (!active_) {
      return bus;
    }
    if (export_ram_ && !cart_ram_.empty()) {
      return cart_ram_[0x1F00 | (address & 0xFF)];
    }
  }
  const auto* rom = bank_rom();
  return rom != nullptr ? rom[0x1F00 | (address & 0xFF)] : bus;
}

std::uint8_t Cartridge::freezer_read_io1(std::uint16_t address, std::uint8_t bus) {
  if (type_ == Type::ActionReplay) {
    // R/W isn't decoded: a read writes the register with what the bus held
    if (active_) {
      freezer_write_io1(address, bus);
    }
    return bus;
  }
  return freezer_peek_io1(address, bus);
}

void Cartridge::freezer_write_io1(std::uint16_t, std::uint8_t value) {
  if (type_ != Type::ActionReplay || !active_) {
    return;
  }
  register_ = value;
  if ((value & 0x40) != 0) {
    nmi_ = false;
  }
  if ((value & 0x04) != 0) {
    active_ = false;
  }
  // mode "off" with the RAM in is broken on the original: VICE treats it as 8K
  const int mode = (value & 0x23) == 0x22 ? 0 : value & 3;
  set_mode(mode, (value >> 3) & 3, (value & 0x20) != 0);
}

void Cartridge::freezer_write_io2(std::uint16_t address, std::uint8_t value) {
  if (type_ == Type::ActionReplay) {
    if (active_ && export_ram_ && !cart_ram_.empty()) {
      cart_ram_[0x1F00 | (address & 0xFF)] = value;
    }
    return;
  }
  if (!register_visible_ || (address & 0xFF) != 0xFF) {
    return;
  }
  register_ = value;
  register_visible_ = (value & 0x80) == 0;
  nmi_ = (value & 0x40) == 0;
  vic_off_ = false;
  int banks = 0;
  for (const auto& c : chips_) {
    banks = std::max(banks, c.bank + 1);
  }
  const int mode = ((value >> 3) & 2) | (((value >> 5) & 1) ^ 1);
  set_mode(mode, value & (banks > 0 ? banks - 1 : 0), false);
}

void Cartridge::roml_write(std::uint16_t address, std::uint8_t value) {
  if (export_ram_ && type_ == Type::ActionReplay && !cart_ram_.empty()) {
    cart_ram_[address & 0x1FFF] = value;
  }
}

} // namespace vitrine::cores::c64
