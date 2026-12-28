// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (C) Andreas Boose, groepaz and the VICE team
// Derived from: VICE @ 24875d3bab src/c64/cart/actionreplay.c, atomicpower.c, final3.c, retroreplay.c and
// supersnapshot.c (GPL-2.0-or-later), with c64cart.c's freeze sequence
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
// - **The Atomic Power** (CRT type 9, the Nordic Power; VICE's atomicpower.c): the Action Replay, but for one more
//   mode: $DE00 written with the RAM bit, "off", and bits 2, 6 and 7 clear ((value & $E7) = $22) gives 16K, the
//   bank's ROM at ROML and the RAM's bank 0 at ROMH ($A000, written there too) and in I/O 2.
// - **The Super Snapshot 5** (CRT type 20; VICE's supersnapshot.c): 64K of ROM in four 16K banks and 8K of RAM. One
//   write-only register through $DE00-$DEFF: bit 0 GAME (0 low; 1 also releases NMI), bit 1 EXROM low with the RAM
//   out (0: EXROM high, the RAM at ROML), bits 2 and 4 the bank, bit 3 switches the ROM and the register off. I/O 1
//   reads the bank's $9E00 page. It starts and freezes as a write of 0: Ultimax, bank 0, the RAM at ROML.
// - **The Retro Replay** (CRT type 36; VICE's retroreplay.c, without the flash jumper, as a Retro Replay rather than
//   a Nordic Replay): 64K of ROM in eight 8K banks (ROMH shows the same bank as ROML) and 32K of RAM in four. $DE00
//   as the Action Replay 5's (write-only: bits 0-1 the mode, bits 3, 4 and 7 the bank, bit 5 the RAM at ROML and in
//   I/O 2, bit 6 ends a freeze and releases NMI, bit 2 switches the cartridge off until a reset); $DE01 the extended
//   register (bit 1 AllowBank: I/O 2's RAM follows the bank; bit 2 NoFreeze; bit 6 the REU-compatible map, its I/O
//   in $DE02-$DEFF and none in I/O 2: those three written once after power on; bits 3, 4 and 7 the bank). Both read
//   back the bank, AllowBank and the REU map. Frozen: Ultimax, bank 0's ROM at $E000, nothing at ROML until bit 6;
//   its RAM is written at ROML only in Ultimax.
// - **The Freeze button** pulls NMI at once; three cycles later the cartridge takes over (VICE's timing). NMI stays
//   low until the cartridge's register lets it go.

#include "cores/c64/cartridge.h"

#include <algorithm>

namespace vitrine::cores::c64 {

void Cartridge::power_on() {
  if (flash_lo_) {
    flash_lo_->power_on();
    flash_hi_->power_on();
    flash_update();
  }
  if (action_replay_like() || type_ == Type::RetroReplay || type_ == Type::SuperSnapshot5) {
    // VICE's pattern for the Action Replay's RAM (its note: still to be matched to the hardware)
    cart_ram_.resize(type_ == Type::RetroReplay ? 0x8000 : 0x2000);
    allow_bank_ = no_freeze_ = reu_mapping_ = write_once_ = false;
    for (unsigned i = 0; i < cart_ram_.size(); ++i) {
      const std::uint8_t j = (((i + 1) / 2) & 1) != 0 ? 0xFF : 0x00;
      const std::uint8_t k = ((i / 0x100) & 1) != 0 ? 0xFF : 0x00;
      cart_ram_[i] = static_cast<std::uint8_t>(0xFF ^ j ^ k);
    }
  }
  reset();
}

const std::uint8_t* Cartridge::chip_rom(int bank) const {
  for (const auto& c : chips_) {
    if (c.bank == bank && c.address == 0x8000) {
      return c.data.data();
    }
  }
  return nullptr;
}

void Cartridge::set_mode(int mode, int bank, bool export_ram) {
  export_ram_ = export_ram;
  select(bank);
  if (action_replay_like()) {
    romh_ = roml_;  // the same 8K at $A000 or $E000
    if (export_ram_ && !cart_ram_.empty()) {
      roml_ = cart_ram_.data();
    }
    if (ram_at_a000_ && !cart_ram_.empty()) {
      romh_ = cart_ram_.data();  // the Atomic Power's extra mode
    }
  } else if (type_ == Type::SuperSnapshot5) {
    if (export_ram_ && !cart_ram_.empty()) {
      roml_ = cart_ram_.data();
    } else if (!active_) {
      roml_ = nullptr;  // the ROM off
    }
  } else if (type_ == Type::RetroReplay) {
    // ROMH: the bank's ROM; with the RAM in and AllowBank off, the bank's two low bits don't count
    romh_ = allow_bank_ || !export_ram_ ? chip_rom(bank_) : chip_rom(bank_ & ~3);
    if (frozen_ || (!export_ram_ && (mode & 3) == 1)) {
      roml_ = nullptr;  // frozen, or 16K with the ROM in: nothing at ROML (VICE's open bus)
    } else if (export_ram_) {
      roml_ = cart_ram_.data() + rr_ram_offset(true);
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
  ram_at_a000_ = false;
  vic_off_ = false;
  freeze_cycles_ = 0;
  register_ = 0;
  active_ = true;
  register_visible_ = true;
  if (action_replay_like() || type_ == Type::RetroReplay) {
    frozen_ = false;
    set_mode(0, 0, false);
  } else if (type_ == Type::SuperSnapshot5) {
    freezer_write_io1(0xDE00, 0);  // Ultimax: its own reset vector
  } else {
    set_mode(1, 0, false);
  }
}

void Cartridge::press_freeze() {
  if (!freezer() || freeze_cycles_ > 0 || (type_ == Type::RetroReplay && no_freeze_)) {
    return;
  }
  nmi_ = true;
  freeze_cycles_ = 3;
}

void Cartridge::freeze() {
  if (action_replay_like()) {
    active_ = true;
    ram_at_a000_ = false;
    set_mode(3, 0, true);
  } else if (type_ == Type::RetroReplay) {
    active_ = true;
    frozen_ = true;
    set_mode(3, 0, false);
  } else if (type_ == Type::SuperSnapshot5) {
    active_ = true;
    set_mode(3, 0, true);
  } else if (type_ == Type::FinalCartridge3) {
    register_visible_ = true;
    set_mode(3, bank_, false);
    vic_off_ = true;
  }
}

std::uint8_t Cartridge::freezer_peek_io1(std::uint16_t address, std::uint8_t bus) const {
  if (action_replay_like()) {
    return active_ ? register_ : bus;
  }
  if (type_ == Type::SuperSnapshot5 && !active_) {
    return bus;  // the ROM off
  }
  const auto* rom = bank_rom();
  return rom != nullptr ? rom[0x1E00 | (address & 0xFF)] : bus;
}

std::uint8_t Cartridge::freezer_peek_io2(std::uint16_t address, std::uint8_t bus) const {
  if (action_replay_like()) {
    if (!active_) {
      return bus;
    }
    if ((export_ram_ || ram_at_a000_) && !cart_ram_.empty()) {
      return cart_ram_[0x1F00 | (address & 0xFF)];
    }
  }
  const auto* rom = bank_rom();
  return rom != nullptr ? rom[0x1F00 | (address & 0xFF)] : bus;
}

std::uint8_t Cartridge::freezer_read_io1(std::uint16_t address, std::uint8_t bus) {
  if (action_replay_like()) {
    // R/W isn't decoded: a read writes the register with what the bus held
    if (active_) {
      freezer_write_io1(address, bus);
    }
    return bus;
  }
  return freezer_peek_io1(address, bus);
}

void Cartridge::freezer_write_io1(std::uint16_t, std::uint8_t value) {
  if (type_ == Type::SuperSnapshot5 && active_) {
    register_ = static_cast<std::uint8_t>(value & 0x3F);
    if ((value & 0x01) != 0) {
      nmi_ = false;
    }
    active_ = (value & 0x08) == 0;
    const int mode = ((value & 1) ^ 1) | ((value & 2) ^ 2);
    set_mode(mode, ((value >> 2) & 1) | ((value >> 3) & 2), (value & 0x02) == 0);
    return;
  }
  if (!action_replay_like() || !active_) {
    return;
  }
  register_ = value;
  if ((value & 0x40) != 0) {
    nmi_ = false;
  }
  if ((value & 0x04) != 0) {
    active_ = false;
  }
  if (type_ == Type::AtomicPower && (value & 0xE7) == 0x22) {
    // its extra mode: 16K, the ROM at ROML, the RAM at ROMH and in I/O 2
    ram_at_a000_ = true;
    set_mode(1, (value >> 3) & 3, false);
    return;
  }
  ram_at_a000_ = false;
  // mode "off" with the RAM in is broken on the original Action Replay: VICE treats it as 8K
  const int mode = type_ == Type::ActionReplay && (value & 0x23) == 0x22 ? 0 : value & 3;
  set_mode(mode, (value >> 3) & 3, (value & 0x20) != 0);
}

void Cartridge::freezer_write_io2(std::uint16_t address, std::uint8_t value) {
  if (action_replay_like()) {
    if (active_ && (export_ram_ || ram_at_a000_) && !cart_ram_.empty()) {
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
  if (flash_lo_) {
    flash_lo_->write(flash_address(address), value);  // (the EasyFlash's flash takes it as a command)
    flash_update();
    return;
  }
  if (export_ram_ && (action_replay_like() || type_ == Type::SuperSnapshot5) && !cart_ram_.empty()) {
    cart_ram_[address & 0x1FFF] = value;
  } else if (export_ram_ && type_ == Type::RetroReplay && current_mode() == 3) {
    cart_ram_[(address & 0x1FFF) + rr_ram_offset(true)] = value;
  }
}

bool Cartridge::romh_write(std::uint16_t address, std::uint8_t value) {
  if (flash_hi_) {
    flash_hi_->write(flash_address(address), value);
    flash_update();
    return false;  // (the C64's RAM beneath takes it too, but in Ultimax)
  }
  if (ram_at_a000_ && !cart_ram_.empty()) {
    cart_ram_[address & 0x1FFF] = value;
    return true;
  }
  return false;
}

std::uint8_t Cartridge::rr_peek_io(std::uint16_t address, std::uint8_t bus) const {
  if (!active_) {
    return bus;
  }
  const bool io1 = (address & 0x0100) == 0;
  const unsigned reg = address & 0xFF;
  if (io1 && reg <= 1) {
    // the bank (bits 3, 4, 7), AllowBank, the REU map; no flash jumper, the Freeze button not reported
    return static_cast<std::uint8_t>(((bank_ & 3) << 3) | ((bank_ & 4) << 5) | (allow_bank_ ? 0x02 : 0) |
                                     (reu_mapping_ ? 0x40 : 0));
  }
  // the RAM's or the ROM's last pages: in I/O 2 normally, in I/O 1 with the REU-compatible map
  if (io1 != reu_mapping_ || frozen_) {
    return bus;
  }
  const std::size_t page = io1 ? 0x1E00 : 0x1F00;
  if (export_ram_) {
    return cart_ram_[page + reg + rr_ram_offset(allow_bank_)];
  }
  if (current_mode() == 3 || current_mode() == 1) {
    return bus;  // Ultimax or 16K with the ROM in: nothing there
  }
  const auto* rom = bank_rom();
  return rom != nullptr ? rom[page + reg] : bus;
}

void Cartridge::rr_write_io(std::uint16_t address, std::uint8_t value) {
  if (!active_) {
    return;
  }
  const bool io1 = (address & 0x0100) == 0;
  const unsigned reg = address & 0xFF;
  const int bank = ((value >> 3) & 3) | ((value >> 5) & 4);
  if (io1 && reg == 0) {
    register_ = value;
    if ((value & 0x40) != 0) {
      frozen_ = false;
      nmi_ = false;
    }
    // frozen, the mode bits wait for bit 6
    set_mode(frozen_ ? 3 : value & 3, bank, (value & 0x20) != 0);
    if ((value & 0x04) != 0) {
      active_ = false;
    }
  } else if (io1 && reg == 1) {
    if (!write_once_) {
      allow_bank_ = (value & 0x02) != 0;
      no_freeze_ = (value & 0x04) != 0;
      reu_mapping_ = (value & 0x40) != 0;
      write_once_ = true;
    }
    set_mode(current_mode(), bank, export_ram_);
  } else if (io1 == reu_mapping_ && !frozen_ && export_ram_) {
    cart_ram_[(io1 ? 0x1E00 : 0x1F00) + reg + rr_ram_offset(allow_bank_)] = value;
  }
}

} // namespace vitrine::cores::c64
