// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (C) Andreas Boose, groepaz and the VICE team
// Derived from: VICE @ 24875d3bab src/c64/cart/actionreplay.c, actionreplay2.c, actionreplay3.c, actionreplay4.c,
// atomicpower.c, final3.c, retroreplay.c, snapshot64.c, supersnapshot.c and supersnapshot4.c (GPL-2.0-or-later), with
// c64cart.c's freeze sequence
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
// - **The Action Replay 2** (CRT type 50, and the first Action Replay; VICE's actionreplay2.c, worked out from its
//   software alone): 16K of ROM in two 8K banks and no register. A capacitor switches it: I/O 1 accessed in a loop
//   brings bank 1 back as 8K, I/O 2 accessed in a loop (the code its last page shows there) takes it away. VICE counts
//   the accesses, 65 and 162, tuned by hand. The C64's RAM shows in ROML's last page. Frozen: Ultimax, bank 0.
// - **The Action Replay 3** (CRT type 35): 16K of ROM in two 8K banks. $DE00: bit 0 the bank, bit 3 EXROM low, bit 2
//   ends a freeze and switches the register off. **The Action Replay 4** (CRT type 30): 32K in four banks, bits 0 and
//   4, and bit 1 GAME high as well. I/O 2 shows the bank's last page. They start with bank 1 as 8K; frozen: Ultimax,
//   bank 0. VICE never lets their NMI go, which leaves one freeze a reset: here bit 2, the freeze's end, does.
// - **The Super Snapshot 4** (CRT type 40, and versions 2 and 3): 32K of ROM in two 16K banks and 8K of RAM, whose
//   page $1E00 is always in I/O 1. $DF00: bits 0, 1 and 7 all clear give Ultimax with the RAM at ROML, else bit 0
//   chooses 8K or 16K; bit 1 releases NMI, bit 2 the bank, bit 3 switches it off. $DF01 holds a value: one less than
//   the last brings the RAM in and Ultimax, one more takes the RAM out (VICE's finding). The rest of I/O 2 reads the
//   bank's last page of ROML. It starts as 16K, bank 1.
// - **The Snapshot 64** (CRT type 47): 4K of ROM, seen all through ROML and ROMH when frozen (Ultimax) and gone at the
//   first write to I/O 2. Nothing of it shows until its button is pressed.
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
  if (action_replay_like() || type_ == Type::RetroReplay || type_ == Type::SuperSnapshot5 ||
      type_ == Type::SuperSnapshot4) {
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
  } else if (type_ == Type::SuperSnapshot4) {
    if (export_ram_ && !cart_ram_.empty()) {
      roml_ = cart_ram_.data();
    }
  } else if (type_ == Type::Snapshot64) {
    roml_ = romh_;
  } else if (early_freezer()) {
    romh_ = roml_; // the same 8K at $E000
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
  } else if (early_freezer()) {
    early_reset();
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
  } else if (early_freezer()) {
    active_ = true;
    discharges_ = charges_ = 0;
    set_mode(3, 0, type_ == Type::SuperSnapshot4);
    if (type_ == Type::ActionReplay2 || type_ == Type::Snapshot64) {
      nmi_ = false; // they have no register to let it go
    }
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
  if (export_ram_ && (action_replay_like() || type_ == Type::SuperSnapshot5 || type_ == Type::SuperSnapshot4) &&
      !cart_ram_.empty()) {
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

void Cartridge::early_reset() {
  discharges_ = charges_ = 0;
  if (type_ == Type::Snapshot64) {
    set_mode(2, 0, false); // nothing until its button
  } else if (type_ == Type::SuperSnapshot4) {
    control_ = 0xFF;          // $DF01's value
    register_ = 1 | (1 << 2); // its setting: the mode, and the bank above it
    set_mode(1, 1, false);
  } else {
    set_mode(0, 1, false);
  }
}

// The Action Replay 2's capacitor, as VICE counts it: each access of I/O 1 discharges it, each of I/O 2 charges it.
void Cartridge::ar2_capacitor(bool io2) {
  constexpr int kEnable = 65;
  constexpr int kDisable = 50 + 7 * 16;
  if (io2) {
    if (++charges_ == kDisable) {
      discharges_ = 0;
      set_mode(2, bank_, false);
    }
    return;
  }
  if (++discharges_ == kEnable) {
    set_mode(0, 1, false);
  }
  charges_ = 0;
}

std::uint8_t Cartridge::early_peek_io(std::uint16_t address, std::uint8_t bus) const {
  const bool io2 = (address & 0x0100) != 0;
  const unsigned reg = address & 0xFF;
  switch (type_) {
  case Type::ActionReplay2: {
    const auto* rom = chip_rom(1); // (bank 1's, and there with the ROM switched off too)
    return io2 && rom != nullptr ? rom[0x1F00 | reg] : bus;
  }
  case Type::ActionReplay3:
  case Type::ActionReplay4: {
    const auto* rom = bank_rom();
    return io2 && active_ && rom != nullptr ? rom[0x1F00 | reg] : bus;
  }
  case Type::SuperSnapshot4: {
    if (!io2) {
      return cart_ram_[0x1E00 | reg];
    }
    const auto* rom = bank_rom();
    return reg == 1 ? control_ : rom != nullptr ? rom[0x1F00 | reg] : bus;
  }
  default:
    return bus;
  }
}

std::uint8_t Cartridge::early_read_io(std::uint16_t address, std::uint8_t bus) {
  if (type_ == Type::ActionReplay2) {
    ar2_capacitor((address & 0x0100) != 0);
  }
  return early_peek_io(address, bus);
}

void Cartridge::early_write_io(std::uint16_t address, std::uint8_t value) {
  const bool io2 = (address & 0x0100) != 0;
  const unsigned reg = address & 0xFF;
  switch (type_) {
  case Type::ActionReplay2:
    ar2_capacitor(io2);
    break;
  case Type::ActionReplay3:
  case Type::ActionReplay4: {
    if (io2 || !active_) {
      break;
    }
    register_ = value;
    const bool four = type_ == Type::ActionReplay4;
    const int bank = (value & 1) | (four ? (value >> 3) & 2 : 0);
    const int mode = ((value & 0x08) != 0 ? 0 : 2) | (four && (value & 0x02) == 0 ? 1 : 0);
    set_mode(mode, bank, false);
    if ((value & 0x04) != 0) {
      active_ = false;
      nmi_ = false;
    }
    break;
  }
  case Type::SuperSnapshot4:
    if (!io2) {
      cart_ram_[0x1E00 | reg] = value;
    } else if (reg == 0) {
      const bool ultimax = (value & 0x83) == 0;
      int mode = ultimax ? 3 : (value & 0x01) != 0 ? 0 : 1;
      int bank = (value >> 2) & 1;
      if ((value & 0x08) != 0) {
        mode = 2;
        bank = 0;
      }
      if ((value & 0x02) != 0) {
        nmi_ = false;
      }
      register_ = static_cast<std::uint8_t>(mode | (bank << 2));
      set_mode(mode, bank, ultimax || control_ == 0);
    } else if (reg == 1) {
      bool ram = false;
      if (value == static_cast<std::uint8_t>(control_ - 1)) {
        control_ = value;
        register_ |= 3;
        ram = true;
      } else if (value == static_cast<std::uint8_t>(control_ + 1)) {
        control_ = value;
        register_ &= 0xFD;
      }
      set_mode(register_ & 3, register_ >> 2, ram);
    }
    break;
  case Type::Snapshot64:
    if (io2) {
      set_mode(2, 0, false);
    }
    break;
  default:
    break;
  }
}

} // namespace vitrine::cores::c64
