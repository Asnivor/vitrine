// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Derived from: VICE src/vic20/cart/megacart.c, behrbonz.c, vic-fp.c, ultimem.c, finalexpansion.c, rabbit.c,
// superexpander.c, mikroassembler.c and writenow.c (GPL-2.0-or-later):
//   Copyright (C) 2009-2011 Daniel Kahlin, Marko Makela, groepaz and the VICE team.
// The mapping of each cartridge's registers, RAM and ROM onto the VIC-20's blocks is VICE's; the flash chips are
// Vitrine's own model (devices/nvram/am29f040).

// The VIC-20's cartridges that aren't plain ROM (cartridge.h): their registers, RAM and flash, and how each maps
// them onto the port's areas. Each read and write names its area by the address: RAM1-3 $0400-$0FFF, BLK1-3
// $2000-$7FFF, BLK5 $A000-$BFFF, I/O 2 $9800-$9BFF, I/O 3 $9C00-$9FFF. `open` is the bus as nothing drives it.

#include "cores/vic20/cartridge.h"
#include "devices/nvram/am29f040/am29f040.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace vitrine::cores::vic20 {

namespace {

// RAM's power-on contents: runs of $00 and $FF, as the machine's own (VICE's ramparam patterns differ by board)
void fill_ram(std::vector<std::uint8_t>& ram) {
  for (std::size_t a = 0; a < ram.size(); ++a) {
    ram[a] = (a & 0x40) != 0 ? 0xFF : 0x00;
  }
}

enum class Area : std::uint8_t { Ram123, Blk1, Blk2, Blk3, Blk5, Io2, Io3, None };

Area area_of(std::uint16_t a) {
  if (a >= 0x0400 && a < 0x1000) {
    return Area::Ram123;
  }
  if (a >= 0x2000 && a < 0x8000) {
    return static_cast<Area>(static_cast<int>(Area::Blk1) + ((a >> 13) - 1));
  }
  if (a >= 0xA000 && a < 0xC000) {
    return Area::Blk5;
  }
  if (a >= 0x9800 && a < 0x9C00) {
    return Area::Io2;
  }
  if (a >= 0x9C00 && a < 0xA000) {
    return Area::Io3;
  }
  return Area::None;
}

// The Vic Flash Plugin's board swaps the flash's A0 and A1: the chip sees the CPU's address so.
constexpr std::uint32_t swap01(std::uint32_t a) { return (a & ~3u) | ((a & 1) << 1) | ((a >> 1) & 1); }

} // namespace

struct Cartridge::Banked {
  CartType type;
  std::vector<std::uint8_t> rom;   // the ROM (Mega-Cart, Behr Bonz, the small ones)
  std::vector<std::uint8_t> ram;   // the cartridge's RAM
  std::vector<std::uint8_t> nvram; // the Mega-Cart's battery RAM
  std::unique_ptr<devices::Am29f040> flash;
  std::uint64_t flash_clock = 0; // the cycle the flash was last caught up to
  ResetRequest request = ResetRequest::None;
  bool soft_reset = false; // the coming reset is the cartridge's own (Mega-Cart, Behr Bonz)

  // Mega-Cart
  bool oe_flop = false, nvram_en = true;
  std::uint8_t bank_low = 0, bank_high = 0;
  // Behr Bonz
  std::uint8_t bank = 0;
  bool write_once = true;
  // Vic Flash Plugin
  std::uint8_t fp_bank = 0, fp_cfg = 0x40;
  // UltiMem: 16 registers at $9FF0 and the unlock sequence's state (VICE's ultimem[16])
  std::array<std::uint8_t, 17> um{};
  // Final Expansion 3
  std::uint8_t reg_a = 0, reg_b = 0;
  bool lock_bit = true;

  void catch_up(std::uint64_t now) {
    if (flash && now > flash_clock) {
      flash->advance(now - flash_clock);
    }
    flash_clock = now;
  }
  std::uint8_t flash_read(std::uint32_t a) { return flash->read(type == CartType::VicFlashPlugin ? swap01(a) : a); }
  std::uint8_t flash_peek(std::uint32_t a) const {
    return flash->peek(type == CartType::VicFlashPlugin ? swap01(a) : a);
  }
  void flash_write(std::uint32_t a, std::uint8_t v) {
    flash->write(type == CartType::VicFlashPlugin ? swap01(a) : a, v);
  }

  // ---- Mega-Cart (megacart.c) ----
  // ROM low $000000-$0FFFFF, high $100000-$1FFFFF, 128 banks of 8K each; the bank registers ($9C80 high, $9D00
  // low; bit 7 RAM, bit 6 of high RAM writable) count only once the output-enable flop is set (a reset through
  // $9E00 toggles it), $7F each until then. NvRAM at $0400-$0FFF and in I/O 2 and 3 while enabled ($9D80 bit 0).
  [[nodiscard]] std::uint8_t mc_low() const { return oe_flop ? bank_low : 0x7F; }
  [[nodiscard]] std::uint8_t mc_high() const { return oe_flop ? bank_high : 0x7F; }
  std::uint8_t mc_read(Area area, std::uint16_t a, std::uint8_t open) const {
    const std::uint8_t lo = mc_low(), hi = mc_high();
    const bool ram_lo = (lo & 0x80) != 0, ram_hi = (hi & 0x80) != 0;
    switch (area) {
    case Area::Ram123:
      return nvram_en ? nvram[a & 0x0FFF] : open;
    case Area::Blk1:
    case Area::Blk2:
    case Area::Blk3:
      if (!ram_lo) {
        return rom[(a & 0x1FFF) | ((lo & 0x7F) * 0x2000u)];
      }
      return ram_hi ? ram[a] : open;
    case Area::Blk5:
      if (!ram_hi) {
        return rom[0x100000 + ((a & 0x1FFF) | ((hi & 0x7F) * 0x2000u))];
      }
      if (!ram_lo) {
        return rom[(a & 0x1FFF) | ((lo & 0x7F) * 0x2000u)];
      }
      return ram[a & 0x1FFF];
    case Area::Io2:
      return nvram_en ? nvram[0x1800 + (a & 0x3FF)] : open;
    case Area::Io3:
      return nvram_en ? nvram[0x1C00 + (a & 0x3FF)] : open;
    default:
      return open;
    }
  }
  void mc_write(Area area, std::uint16_t a, std::uint8_t v) {
    const std::uint8_t lo = mc_low(), hi = mc_high();
    const bool ram_rw = (lo & 0x80) != 0 && (hi & 0x80) != 0 && (hi & 0x40) != 0;
    switch (area) {
    case Area::Ram123:
      if (nvram_en) {
        nvram[a & 0x0FFF] = v;
      }
      break;
    case Area::Blk1:
    case Area::Blk2:
    case Area::Blk3:
      if (ram_rw) {
        ram[a] = v;
      }
      break;
    case Area::Blk5:
      if (ram_rw) {
        ram[a & 0x1FFF] = v;
      }
      break;
    case Area::Io2:
      if (nvram_en) {
        nvram[0x1800 + (a & 0x3FF)] = v;
      }
      break;
    case Area::Io3:
      if (nvram_en) {
        nvram[0x1C00 + (a & 0x3FF)] = v;
      }
      if ((a & 0x180) == 0x080) {
        bank_high = v;
      }
      if ((a & 0x180) == 0x100) {
        bank_low = v;
      }
      if ((a & 0x180) == 0x180) {
        nvram_en = (v & 1) == 0;
        bank_high = bank_low = v;
      }
      if ((a & 0x200) != 0) {
        soft_reset = true;
        request = ResetRequest::Cpu;
      }
      break;
    default:
      break;
    }
  }

  // ---- Behr Bonz (behrbonz.c) ----
  // 128 banks of 16K: BLK1 and BLK3 the bank's upper 8K, BLK2 and BLK5 its lower. A write to I/O 3 picks the bank
  // (once after the power) and resets the machine.
  std::uint8_t bb_read(Area area, std::uint16_t a, std::uint8_t open) const {
    switch (area) {
    case Area::Blk1:
    case Area::Blk3:
      return rom[(a & 0x1FFF) | (bank * 0x4000u + 0x2000)];
    case Area::Blk2:
    case Area::Blk5:
      return rom[(a & 0x1FFF) | (bank * 0x4000u)];
    default:
      return open; // (I/O 3 is write only)
    }
  }
  void bb_write(Area area, std::uint8_t v) {
    if (area == Area::Io3 && write_once) {
      bank = v & 0x7F;
      soft_reset = true;
      request = ResetRequest::Cpu;
      write_once = false;
    }
  }

  // ---- Vic Flash Plugin (vic-fp.c) ----
  // $9800 the bank (A13-A20), $9801 the configuration: bit 7 the registers off, 6 BLK5 write-protected, 5 RAM at
  // BLK5, 4-3 BLK1 RAM (11) or RAM1-3 RAM (01), 0 A21. RAM: BLK5 $0000, RAM1-3 $2400-$2FFF, BLK1-3 their own.
  [[nodiscard]] bool fp_regs() const { return (fp_cfg & 0x80) == 0; }
  [[nodiscard]] std::uint32_t fp_flash(std::uint16_t a) const {
    return (a & 0x1FFFu) | ((fp_bank | ((fp_cfg & 1u) << 8)) << 13);
  }
  std::uint8_t fp_read(Area area, std::uint16_t a, std::uint8_t open) {
    switch (area) {
    case Area::Ram123:
      return (fp_cfg & 0x18) == 0x08 ? ram[(a & 0x1FFF) + 0x2000] : open;
    case Area::Blk1:
      return (fp_cfg & 0x18) == 0x18 ? ram[a] : open;
    case Area::Blk2:
    case Area::Blk3:
      return ram[a];
    case Area::Blk5:
      return (fp_cfg & 0x20) != 0 ? ram[a & 0x1FFF] : flash_read(fp_flash(a));
    case Area::Io2:
      if (!fp_regs()) {
        return open;
      }
      return (a & 1) != 0 ? fp_cfg : fp_bank;
    default:
      return open;
    }
  }
  void fp_write(Area area, std::uint16_t a, std::uint8_t v) {
    switch (area) {
    case Area::Ram123:
      if ((fp_cfg & 0x18) == 0x08) {
        ram[(a & 0x1FFF) + 0x2000] = v;
      }
      break;
    case Area::Blk1:
      if ((fp_cfg & 0x18) == 0x18) {
        ram[a] = v;
      }
      break;
    case Area::Blk2:
    case Area::Blk3:
      ram[a] = v;
      break;
    case Area::Blk5:
      if ((fp_cfg & 0x40) != 0) {
        break; // write-protected
      }
      if ((fp_cfg & 0x20) != 0) {
        ram[a & 0x1FFF] = v;
      } else {
        flash_write(fp_flash(a), v);
      }
      break;
    case Area::Io2:
      if (fp_regs()) {
        if ((a & 1) != 0) {
          fp_cfg = v & 0xF9;
        } else {
          fp_bank = v;
        }
      }
      break;
    default:
      break;
    }
  }

  // ---- UltiMem (ultimem.c) ----
  // $9FF0: bit 7 the registers off (back on with $9F55, $9FAA, $9F01 in a row), 6 a power cycle; $9FF1 RAM1-3, I/O 2
  // and I/O 3's states, $9FF2 BLK1, 2, 3 and 5's, two bits each (off, ROM, RAM read only, RAM); $9FF3 the board's ID;
  // $9FF4-$9FFF each area's 8K bank, low then high (A13-A23).
  static constexpr std::array<std::uint8_t, 16> kUmMask = {0xC7, 0x3F, 0xFF, 0, 0xFF, 7, 0xFF, 7,
                                                           0xFF, 7,    0xFF, 7, 0xFF, 7, 0xFF, 7};
  static constexpr std::array<std::uint8_t, 17> kUmReset = {6, 0, 64, 0x11, 1, 0, 2, 0, 3, 0, 4, 0, 5, 0, 0, 0, 0};
  [[nodiscard]] std::uint32_t um_bank(int reg) const {
    return static_cast<std::uint32_t>(um[static_cast<std::size_t>(reg + 1)]) << 21 |
           static_cast<std::uint32_t>(um[static_cast<std::size_t>(reg)]) << 13;
  }
  // an area's state and its address in the flash or RAM
  struct UmMap {
    int state; // 0 off, 1 ROM, 2 RAM read only, 3 RAM
    std::uint32_t at;
  };
  [[nodiscard]] UmMap um_map(Area area, std::uint16_t a) const {
    switch (area) {
    case Area::Ram123:
      return {um[1] & 3, (a & 0x1FFFu) + um_bank(4)};
    case Area::Io2:
      return {(um[1] >> 2) & 3, (a | 0x1800u) + um_bank(6)};
    case Area::Io3:
      return {(um[1] >> 4) & 3, (a | 0x1C00u) + um_bank(6)};
    case Area::Blk1:
      return {um[2] & 3, (a & 0x1FFFu) + um_bank(8)};
    case Area::Blk2:
      return {(um[2] >> 2) & 3, (a & 0x1FFFu) + um_bank(10)};
    case Area::Blk3:
      return {(um[2] >> 4) & 3, (a & 0x1FFFu) + um_bank(12)};
    case Area::Blk5:
      return {(um[2] >> 6) & 3, (a & 0x1FFFu) + um_bank(14)};
    default:
      return {0, 0};
    }
  }
  void um_unlock_step(std::uint16_t a) {
    const std::uint16_t r = a & 0x3FF;
    if (r == 0x355) {
      um[16] = um[16] == 0 ? 1 : 0;
    } else if (r == 0x3AA) {
      um[16] = um[16] == 1 ? 2 : 0;
    } else if (r == 0x301) {
      if (um[16] == 2) {
        um[0] &= 0x7F;
      }
      um[16] = 0;
    } else if (r >= 0x300) {
      um[16] = 0;
    }
  }
  std::uint8_t um_read(Area area, std::uint16_t a, std::uint8_t open) {
    if (area == Area::Io3) {
      if ((um[0] & 0x80) != 0) {
        um_unlock_step(a);
        if ((a & 0x3FF) >= 0x3F0) {
          return open;
        }
      } else if ((a & 0x3FF) >= 0x3F0) {
        return um[a & 0xF];
      }
    }
    const auto m = um_map(area, a);
    switch (m.state) {
    case 1:
      return flash_read(m.at & (flash->size() - 1));
    case 2:
    case 3:
      return ram[m.at & (ram.size() - 1)];
    default:
      return open;
    }
  }
  std::uint8_t um_peek(Area area, std::uint16_t a, std::uint8_t open) const {
    if (area == Area::Io3 && (a & 0x3FF) >= 0x3F0) {
      return (um[0] & 0x80) != 0 ? open : um[a & 0xF];
    }
    const auto m = um_map(area, a);
    switch (m.state) {
    case 1:
      return flash_peek(m.at & (flash->size() - 1));
    case 2:
    case 3:
      return ram[m.at & (ram.size() - 1)];
    default:
      return open;
    }
  }
  void um_write(Area area, std::uint16_t a, std::uint8_t v) {
    if (area == Area::Io3) {
      if ((um[0] & 0x80) != 0) {
        um_unlock_step(a);
        if ((a & 0x3FF) >= 0x3F0) {
          return;
        }
      } else if ((a & 0x3FF) >= 0x3F0) {
        const std::size_t r = a & 0xF;
        v &= kUmMask[r];
        const bool small = um[3] == 0x12; // (the 512K board's banks are fewer)
        switch (r) {
        case 0:
          v |= kUmReset[0];
          if ((v & 0x40) != 0) {
            request = ResetRequest::Power;
          }
          break;
        case 3:
          return; // (read only)
        case 7:
        case 9:
        case 11:
        case 13:
        case 15:
          if (small) {
            v = 0;
          }
          break;
        case 6:
        case 8:
        case 10:
        case 12:
        case 14:
          if (small) {
            v &= (512 * 1024 >> 13) - 1;
          }
          break;
        default:
          break;
        }
        um[r] = v;
        return;
      }
    }
    const auto m = um_map(area, a);
    if (m.state == 1) {
      flash_write(m.at & (flash->size() - 1), v);
    } else if (m.state == 3) {
      ram[m.at & (ram.size() - 1)] = v;
    }
  }

  // ---- Final Expansion 3 (finalexpansion.c) ----
  // $9C02 register A: bits 7-5 the mode, 4-1 BLK5-BLK1's select, 0 RAM1-3 read only (3-0 the flash bank in the
  // flash and super modes); $9C03 register B: bits 4-0 BLK5-BLK0 off, 5 and 6 A13 and A14 inverted, 7 the registers
  // off. In the start mode the registers answer only after a write to BLK5 (lock bit), until a read of it.
  enum : std::uint8_t {
    kStart = 0x00,
    kFlash = 0x20,
    kSuperRom = 0x40,
    kRomRam = 0x60,
    kRam1 = 0x80,
    kSuperRam = 0xA0,
    kRam2 = 0xC0,
  };
  [[nodiscard]] bool fe_locked() const {
    if ((reg_b & 0x80) != 0) {
      return true;
    }
    return (reg_a & 0xE0) == kStart && lock_bit;
  }
  [[nodiscard]] std::uint32_t fe_addr(std::uint16_t a, int fbank, std::uint32_t base) const {
    std::uint32_t f = (a & 0x1FFFu) | (static_cast<std::uint32_t>(fbank) * 0x8000u) | base;
    f ^= (reg_b & 0x20) != 0 ? 0x2000 : 0;
    f ^= (reg_b & 0x40) != 0 ? 0x4000 : 0;
    return f;
  }
  static std::uint32_t fe_base(Area area) {
    switch (area) {
    case Area::Blk2:
      return 0x2000;
    case Area::Blk3:
      return 0x4000;
    case Area::Blk5:
      return 0x6000;
    default:
      return 0; // RAM1-3 (BLK0) and BLK1
    }
  }
  [[nodiscard]] bool fe_sel(Area area) const {
    switch (area) {
    case Area::Blk1:
      return (reg_a & 0x02) != 0;
    case Area::Blk2:
      return (reg_a & 0x04) != 0;
    case Area::Blk3:
      return (reg_a & 0x08) != 0;
    case Area::Blk5:
      return (reg_a & 0x10) != 0;
    default:
      return false;
    }
  }
  [[nodiscard]] bool fe_off(Area area) const {
    switch (area) {
    case Area::Ram123:
      return (reg_b & 0x01) != 0;
    case Area::Blk1:
      return (reg_b & 0x02) != 0;
    case Area::Blk2:
      return (reg_b & 0x04) != 0;
    case Area::Blk3:
      return (reg_b & 0x08) != 0;
    case Area::Blk5:
      return (reg_b & 0x10) != 0;
    default:
      return true;
    }
  }
  std::uint8_t fe_read(Area area, std::uint16_t a, std::uint8_t open, bool side_effects) {
    if (area == Area::Io3) {
      if (fe_locked()) {
        return open;
      }
      switch (a & 3) {
      case 2:
        return reg_a;
      case 3:
        return reg_b;
      default:
        return open;
      }
    }
    if (area == Area::Blk5 && side_effects) {
      lock_bit = true;
    }
    if (fe_off(area)) {
      return open;
    }
    const std::uint8_t mode = reg_a & 0xE0;
    if (area == Area::Ram123) {
      switch (mode) {
      case kRomRam:
      case kRam1:
      case kRam2:
      case kSuperRom:
      case kSuperRam:
        return ram[fe_addr(a, 0, 0)];
      default:
        return open;
      }
    }
    const bool sel = fe_sel(area);
    int fbank = 0;
    switch (mode) {
    case kFlash:
    case kSuperRom:
    case kSuperRam:
      fbank = reg_a & 0x0F;
      break;
    case kRomRam:
      fbank = sel ? 0 : 1;
      break;
    case kRam1:
      fbank = 1;
      break;
    case kRam2:
      fbank = sel ? 2 : 1;
      break;
    default:
      fbank = 0;
      break;
    }
    const auto f = fe_addr(a, fbank, fe_base(area));
    const auto flash_at = [&](std::uint32_t at) { return side_effects ? flash->read(at) : flash->peek(at); };
    switch (mode) {
    case kStart:
      return area == Area::Blk5 ? flash_at(f) : open;
    case kFlash:
    case kSuperRom:
      return flash_at(f);
    case kRomRam:
      return sel ? flash_at(f) : ram[f];
    case kRam1:
    case kRam2:
    case kSuperRam:
      return ram[f];
    default:
      return open;
    }
  }
  void fe_write(Area area, std::uint16_t a, std::uint8_t v) {
    if (area == Area::Io3) {
      if (!fe_locked()) {
        if ((a & 3) == 2) {
          reg_a = v;
        } else if ((a & 3) == 3) {
          reg_b = v;
        }
      }
      return;
    }
    if (area == Area::Blk5) {
      lock_bit = false;
    }
    if (fe_off(area)) {
      return;
    }
    const std::uint8_t mode = reg_a & 0xE0;
    if (area == Area::Ram123) {
      const auto f = fe_addr(a, 0, 0);
      switch (mode) {
      case kRomRam:
      case kRam1:
      case kRam2:
        if ((reg_a & 0x01) == 0) {
          ram[f] = v;
        }
        break;
      case kSuperRom:
      case kSuperRam:
        ram[f] = v;
        break;
      default:
        break;
      }
      return;
    }
    const bool sel = fe_sel(area);
    int fbank = 0;
    switch (mode) {
    case kFlash:
    case kSuperRam:
      fbank = reg_a & 0x0F;
      break;
    case kSuperRom:
    case kStart:
      fbank = 1;
      break;
    case kRomRam:
    case kRam1:
      fbank = sel ? 2 : 1;
      break;
    case kRam2:
      fbank = 1;
      break;
    default:
      fbank = 0;
      break;
    }
    const auto f = fe_addr(a, fbank, fe_base(area));
    switch (mode) {
    case kFlash:
      flash->write(f, v);
      break;
    case kRomRam:
    case kStart:
    case kRam1:
    case kRam2:
    case kSuperRom:
    case kSuperRam:
      ram[f] = v;
      break;
    default:
      break;
    }
  }

  // ---- the small ones: ROM in I/O 2 and 3, RAM at RAM1-3 ----
  std::uint8_t small_read(Area area, std::uint16_t a, std::uint8_t open) const {
    switch (type) {
    case CartType::Rabbit:
      if (area == Area::Io2) {
        return rom[a & 0x3FF];
      }
      return area == Area::Io3 ? rom[0x400 + (a & 0x3FF)] : open;
    case CartType::WriteNow:
      if (area == Area::Io2) {
        return rom[0x1800 + (a & 0x3FF)];
      }
      return area == Area::Blk5 ? rom[a & 0x1FFF] : open;
    case CartType::SuperExpander:
      if (area == Area::Ram123) {
        return ram[(a & 0x0FFF) - 0x400];
      }
      return area == Area::Blk5 ? rom[a & 0x0FFF] : open;
    case CartType::MikroAssembler:
      if (area == Area::Ram123) {
        return ram[(a & 0x0FFF) - 0x400];
      }
      if (area == Area::Blk3) {
        return rom[a & 0x0FFF];
      }
      return area == Area::Blk5 ? rom[0x1000 + (a & 0x0FFF)] : open;
    default:
      return open;
    }
  }
  void small_write(Area area, std::uint16_t a, std::uint8_t v) {
    if (area == Area::Ram123 && (type == CartType::SuperExpander || type == CartType::MikroAssembler)) {
      ram[(a & 0x0FFF) - 0x400] = v;
    }
  }

  std::uint8_t read(Area area, std::uint16_t a, std::uint8_t open) {
    switch (type) {
    case CartType::MegaCart:
      return mc_read(area, a, open);
    case CartType::BehrBonz:
      return bb_read(area, a, open);
    case CartType::VicFlashPlugin:
      return fp_read(area, a, open);
    case CartType::UltiMem:
      return um_read(area, a, open);
    case CartType::FinalExpansion:
      return fe_read(area, a, open, true);
    default:
      return small_read(area, a, open);
    }
  }
  [[nodiscard]] std::uint8_t peek(Area area, std::uint16_t a, std::uint8_t open) const {
    switch (type) {
    case CartType::MegaCart:
      return mc_read(area, a, open);
    case CartType::BehrBonz:
      return bb_read(area, a, open);
    case CartType::VicFlashPlugin:
      if (area == Area::Blk5 && (fp_cfg & 0x20) == 0) {
        return flash_peek(fp_flash(a));
      }
      return const_cast<Banked*>(this)->fp_read(area, a, open); // (no side effects but the flash's, above)
    case CartType::UltiMem:
      return um_peek(area, a, open);
    case CartType::FinalExpansion:
      return const_cast<Banked*>(this)->fe_read(area, a, open, false);
    default:
      return small_read(area, a, open);
    }
  }
  void write(Area area, std::uint16_t a, std::uint8_t v) {
    switch (type) {
    case CartType::MegaCart:
      mc_write(area, a, v);
      break;
    case CartType::BehrBonz:
      bb_write(area, v);
      break;
    case CartType::VicFlashPlugin:
      fp_write(area, a, v);
      break;
    case CartType::UltiMem:
      um_write(area, a, v);
      break;
    case CartType::FinalExpansion:
      fe_write(area, a, v);
      break;
    default:
      small_write(area, a, v);
      break;
    }
  }

  void power_on() {
    fill_ram(ram);
    soft_reset = false;
    request = ResetRequest::None;
    switch (type) {
    case CartType::MegaCart:
      oe_flop = false;
      nvram_en = true;
      break;
    case CartType::BehrBonz:
      bank = 0;
      write_once = true;
      break;
    default:
      break; // (the UltiMem's bit 6, its own power cycle, is for reset() to see)
    }
  }
  void reset() {
    if (flash) {
      flash->power_on(); // (its reset line: back to reading the array)
    }
    switch (type) {
    case CartType::MegaCart:
      oe_flop = soft_reset ? !oe_flop : false;
      break;
    case CartType::BehrBonz:
      if (!soft_reset) {
        bank = 0;
        write_once = true;
      }
      break;
    case CartType::VicFlashPlugin:
      fp_bank = 0;
      fp_cfg = 0x40;
      break;
    case CartType::UltiMem:
      if ((um[0] & 0x40) != 0) {
        um[0] &= static_cast<std::uint8_t>(~0x40); // (its own power cycle: the registers stay)
      } else {
        um = kUmReset;
        um[3] = flash->size() == 512 * 1024 ? 0x12 : 0x11;
      }
      break;
    case CartType::FinalExpansion:
      reg_a = reg_b = 0;
      lock_bit = true;
      break;
    default:
      break;
    }
    soft_reset = false;
  }

  void sync_state(emu::StateArchive& ar) {
    ar.section("Vic20Cart", 1, [&] {
      ar.sync_vector("ram", ram);
      ar.sync_vector("nvram", nvram);
      if (flash) {
        flash->sync_state(ar, "flash");
      }
      ar.sync("flash_clock", flash_clock);
      ar.sync("request", request);
      ar.sync("soft_reset", soft_reset);
      ar.sync("oe_flop", oe_flop);
      ar.sync("nvram_en", nvram_en);
      ar.sync("bank_low", bank_low);
      ar.sync("bank_high", bank_high);
      ar.sync("bank", bank);
      ar.sync("write_once", write_once);
      ar.sync("fp_bank", fp_bank);
      ar.sync("fp_cfg", fp_cfg);
      ar.sync_array("um", std::span(um));
      ar.sync("reg_a", reg_a);
      ar.sync("reg_b", reg_b);
      ar.sync("lock_bit", lock_bit);
    });
  }
};

Cartridge::Cartridge() = default;
Cartridge::~Cartridge() = default;
Cartridge::Cartridge(Cartridge&&) noexcept = default;
Cartridge& Cartridge::operator=(Cartridge&&) noexcept = default;

// The ROM (or flash) of a cartridge of type_, as one image: its RAM, flash and areas.
void Cartridge::make_banked(std::span<const std::uint8_t> rom, std::uint32_t cpu_hz) {
  auto b = std::make_unique<Banked>();
  b->type = type_;
  const auto need = [&](std::size_t size, const char* what) {
    if (rom.size() != size) {
      throw std::runtime_error(name_ + ": a " + what + " image is " + std::to_string(size / 1024) + "K; this is " +
                               std::to_string(rom.size()) + " bytes");
    }
  };
  constexpr std::uint8_t kAll = kRam123 | 0x02 | 0x04 | 0x08 | 0x20;
  switch (type_) {
  case CartType::MegaCart:
    need(0x200000, "Mega-Cart");
    b->rom.assign(rom.begin(), rom.end());
    b->ram.resize(0x8000);
    b->nvram.assign(0x2000, 0xFF);
    areas_ = kAll | kIo2 | kIo3;
    break;
  case CartType::BehrBonz:
    need(0x200000, "Behr Bonz");
    b->rom.assign(rom.begin(), rom.end());
    areas_ = 0x02 | 0x04 | 0x08 | 0x20 | kIo3;
    break;
  case CartType::VicFlashPlugin: {
    need(0x400000, "Vic Flash Plugin");
    b->flash = std::make_unique<devices::Am29f040>(cpu_hz, devices::Am29f040::Chip::Am29F032B);
    // the chip holds each byte where its swapped lines put it
    std::vector<std::uint8_t> chip(rom.size());
    for (std::uint32_t i = 0; i < rom.size(); ++i) {
      chip[swap01(i)] = rom[i];
    }
    b->flash->load(chip);
    b->ram.resize(0x8000);
    areas_ = kAll | kIo2;
    break;
  }
  case CartType::UltiMem: {
    if (rom.size() != 0x800000 && rom.size() != 0x80000) {
      throw std::runtime_error(name_ + ": an UltiMem image is 8M (or 512K); this is " + std::to_string(rom.size()) +
                               " bytes");
    }
    const bool small = rom.size() == 0x80000;
    b->flash = std::make_unique<devices::Am29f040>(cpu_hz, small ? devices::Am29f040::Chip::Am29F040B
                                                                 : devices::Am29f040::Chip::S29GL064N);
    b->flash->load(rom);
    b->ram.resize(small ? 0x80000 : 0x100000);
    b->um = Banked::kUmReset;
    b->um[3] = small ? 0x12 : 0x11;
    areas_ = kAll | kIo2 | kIo3;
    break;
  }
  case CartType::FinalExpansion: {
    if (rom.size() > 0x80000) {
      throw std::runtime_error(name_ + ": a Final Expansion 3 image is at most 512K");
    }
    b->flash = std::make_unique<devices::Am29f040>(cpu_hz, devices::Am29f040::Chip::Am29F040B);
    // (VICE: an image under 32K ends at the 32K mark, in 4K steps; a longer one from the start)
    std::uint32_t at = 0;
    if (rom.size() < 0x8000) {
      at = 0x8000 - static_cast<std::uint32_t>((rom.size() + 0x0FFF) & ~std::size_t{0x0FFF});
    }
    b->flash->load(rom, at);
    b->ram.resize(0x80000);
    areas_ = kAll | kIo3;
    break;
  }
  case CartType::Rabbit:
    need(0x800, "Rabbit");
    b->rom.assign(rom.begin(), rom.end());
    areas_ = kIo2 | kIo3;
    break;
  case CartType::WriteNow:
    need(0x2000, "Write Now");
    b->rom.assign(rom.begin(), rom.end());
    areas_ = 0x20 | kIo2;
    break;
  case CartType::SuperExpander:
    need(0x1000, "Super Expander");
    b->rom.assign(rom.begin(), rom.end());
    b->ram.resize(0xC00);
    areas_ = kRam123 | 0x20;
    break;
  case CartType::MikroAssembler:
    need(0x2000, "Mikro Assembler");
    b->rom.assign(rom.begin(), rom.end());
    b->ram.resize(0xC00);
    areas_ = kRam123 | 0x08 | 0x20;
    break;
  case CartType::Generic:
    return;
  }
  rom_bytes_ = rom.size();
  banked_ = std::move(b);
  banked_->power_on();
  banked_->reset();
}

std::uint8_t Cartridge::read(std::uint16_t address, std::uint8_t open, std::uint64_t now) {
  banked_->catch_up(now);
  return banked_->read(area_of(address), address, open);
}

std::uint8_t Cartridge::peek(std::uint16_t address, std::uint8_t open) const {
  return banked_->peek(area_of(address), address, open);
}

void Cartridge::write(std::uint16_t address, std::uint8_t value, std::uint64_t now) {
  banked_->catch_up(now);
  banked_->write(area_of(address), address, value);
}

void Cartridge::power_on() {
  if (banked_) {
    banked_->power_on();
    banked_->reset();
  }
}

void Cartridge::reset() {
  if (banked_) {
    banked_->reset();
  }
}

Cartridge::ResetRequest Cartridge::take_reset() {
  if (!banked_) {
    return ResetRequest::None;
  }
  const auto r = banked_->request;
  banked_->request = ResetRequest::None;
  return r;
}

std::vector<std::uint8_t> Cartridge::battery_ram() const {
  return banked_ != nullptr ? banked_->nvram : std::vector<std::uint8_t>{};
}

void Cartridge::load_battery_ram(std::span<const std::uint8_t> data) {
  if (banked_ != nullptr && !banked_->nvram.empty()) {
    if (data.size() == banked_->nvram.size()) {
      std::copy(data.begin(), data.end(), banked_->nvram.begin());
    } else {
      std::fill(banked_->nvram.begin(), banked_->nvram.end(), std::uint8_t{0xFF}); // (a fresh battery)
    }
  }
}

bool Cartridge::flash_written() const { return banked_ != nullptr && banked_->flash && banked_->flash->written(); }

std::vector<std::uint8_t> Cartridge::flash_image() const {
  if (banked_ == nullptr || !banked_->flash) {
    return {};
  }
  const auto& f = *banked_->flash;
  std::vector<std::uint8_t> out(f.data(), f.data() + f.size());
  if (type_ == CartType::VicFlashPlugin) {
    for (std::uint32_t i = 0; i < out.size(); ++i) {
      out[i] = f.data()[swap01(i)];
    }
  }
  return out;
}

void Cartridge::sync_state(emu::StateArchive& ar) {
  if (banked_) {
    banked_->sync_state(ar);
  }
}

std::string Cartridge::type_name() const {
  switch (type_) {
  case CartType::MegaCart:
    return "Mega-Cart";
  case CartType::BehrBonz:
    return "Behr Bonz";
  case CartType::VicFlashPlugin:
    return "Vic Flash Plugin";
  case CartType::UltiMem:
    return "UltiMem";
  case CartType::FinalExpansion:
    return "Final Expansion 3";
  case CartType::Rabbit:
    return "Rabbit Tape";
  case CartType::SuperExpander:
    return "Super Expander";
  case CartType::MikroAssembler:
    return "Mikro Assembler";
  case CartType::WriteNow:
    return "Write Now";
  default:
    return "ROM";
  }
}

std::string Cartridge::ram_text() const {
  if (banked_ == nullptr) {
    return {};
  }
  std::string out = banked_->ram.empty() ? std::string() : std::to_string(banked_->ram.size() / 1024) + "K";
  if (!banked_->nvram.empty()) {
    out += (out.empty() ? "" : ", ") + std::to_string(banked_->nvram.size() / 1024) + "K battery-backed";
  }
  return out;
}

} // namespace vitrine::cores::vic20
