// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/nes/ (what some of the registers do), copyright-holders Fabio Priuli

// The chips of the other makers: Bandai, Irem, Jaleco, Namco, Sunsoft, Taito and NTDEC.

#include "cores/nes/cartridge.h"

#include <algorithm>

namespace vitrine::cores::nes {
namespace {

constexpr unsigned reversed(unsigned value) { // six bits
  unsigned all = 0;
  for (unsigned bit = 0; bit < 6; ++bit) {
    all |= (value >> bit & 1U) << (5U - bit);
  }
  return all;
}

} // namespace

bool Cartridge::write_makers(std::uint16_t address, std::uint8_t value) {
  Counter& c = counter_;
  const unsigned top = address >> 12;
  switch (mapper_) {
  // ---- Bandai: 0 to 7 the picture's banks, 8 the program's, 9 the names' pages ----
  case 16:
  case 153:
  case 157:
  case 159: {
    const bool newer = address >= 0x8000; // the LZ93D50, whose counter has a latch
    if (address < 0x6000 || (mapper_ != 16 && !newer) || (submapper_ == 4 && newer) || (submapper_ == 5 && !newer)) {
      return true;
    }
    const std::size_t reg = address & 15U;
    if (reg < 10) {
      reg_[reg] = value;
      if (second_eeprom_ && reg < 4) { // any of the four sets its clock
        reg_[0] = value;
        small_eeprom_.update((value & 0x08) != 0, (reg_[13] & 0xC0) != 0);
      }
      map();
    } else if (reg == 10) {
      c.on = (value & 1) != 0;
      interrupt_ = false;
      if (newer) {
        c.count = c.latch;
      }
    } else if (reg < 13) {
      std::int32_t& to = newer ? c.latch : c.count;
      to = reg == 11 ? (to & 0xFF00) | value : (to & 0x00FF) | value << 8;
    } else if (reg == 13) {
      reg_[13] = value;
      const bool data = (value & 0xC0) != 0; // the top bit lets go of the line
      if (mapper_ == 159) {
        small_eeprom_.update((value & 0x20) != 0, data);
      } else if (mapper_ != 153) {
        eeprom_.update((value & 0x20) != 0, data);
        if (second_eeprom_) { // the data line is the same, the clock is another
          small_eeprom_.update((reg_[0] & 0x08) != 0, data);
        }
      } else {
        reg_[10] = value;
        map();
      }
    }
    return true;
  }
  // ---- Irem ----
  case 32:
  case 65:
    if (top == 8) {
      reg_[0] = value;
    } else if (top == 9 && mapper_ == 32) {
      reg_[1] = value;
    } else if (top == 9) {
      switch (address & 7) {
      case 1:
        reg_[1] = value;
        break;
      case 3:
        c.on = (value & 0x80) != 0;
        interrupt_ = false;
        break;
      case 4:
        c.count = c.latch;
        interrupt_ = false;
        break;
      case 5:
        c.latch = (c.latch & 0x00FF) | value << 8;
        break;
      case 6:
        c.latch = (c.latch & 0xFF00) | value;
        break;
      default:
        break;
      }
    } else if (top == 10) {
      reg_[2] = value;
    } else if (top == 11) {
      reg_[3U + (address & 7U)] = value;
    } else if (top == 12) {
      reg_[11] = value;
    }
    map();
    return true;
  // ---- Jaleco's SS88006: four bits at a time ----
  case 18: {
    if (address < 0x8000) {
      return true;
    }
    const unsigned reg = (top - 8) * 4 + (address & 3U);
    const unsigned shift = (address & 1U) * 4;
    const auto part = [&](std::size_t which) {
      reg_[which] = static_cast<std::uint8_t>((reg_[which] & (0xF0U >> shift)) | (value & 15U) << shift);
    };
    if (reg < 6) {
      part(reg / 2);
    } else if (reg == 6) {
      reg_[12] = value;
    } else if (reg >= 8 && reg < 24) {
      part(3 + (reg - 8) / 2);
    } else if (reg >= 24 && reg < 28) {
      const unsigned at = (reg - 24) * 4;
      c.latch = (c.latch & ~(0xF << at)) | (value & 15) << at;
    } else if (reg == 28) {
      c.count = c.latch;
      interrupt_ = false;
    } else if (reg == 29) {
      c.on = (value & 1) != 0;
      c.mode = value & 14;
      interrupt_ = false;
    } else if (reg == 30) {
      reg_[11] = value;
    }
    map();
    return true;
  }
  // ---- Namco: 0 to 7 the picture's banks, 8 to 11 the names', 12 to 14 the program's ----
  case 19:
  case 210: {
    const unsigned reg = address >> 11;
    if (reg == 0x4800 >> 11) {
      n163_.write_data(value);
    } else if (reg == 0x5000 >> 11) {
      c.count = (c.count & 0x7F00) | value;
      interrupt_ = false;
    } else if (reg == 0x5800 >> 11) {
      c.count = (c.count & 0xFF) | (value & 0x7F) << 8;
      c.on = (value & 0x80) != 0;
      interrupt_ = false;
    } else if (reg == 0xF800 >> 11) {
      reg_[16] = value;
      n163_.write_address(value);
      map();
    } else if (reg >= 16) {
      if (reg == 0xE000 >> 11) {
        n163_.enable((value & 0x40) == 0);
      }
      reg_[reg - 16] = value;
      map();
    }
    return true;
  }
  // ---- Taito ----
  case 33:
  case 48:
    if (address < 0x8000) {
      return true;
    }
    if (address < 0xC000) {
      reg_[(address >> 11 & 4U) | (address & 3U)] = value;
    } else if (mapper_ == 48 && address < 0xE000) {
      switch (address & 3) {
      case 0:
        c.latch = value ^ 0xFF;
        break;
      case 1:
        c.count = 0;
        c.again = true;
        break;
      case 2:
        c.on = true;
        break;
      default:
        c.on = false;
        interrupt_ = false;
        break;
      }
      return true;
    } else if (mapper_ == 48) {
      reg_[8] = value;
    }
    map();
    return true;
  case 80:
  case 207:
    if (address >= 0x7F00 && address < 0x8000 && reg_[8] == 0xA3) {
      kept_[address & 0x7F] = value;
    } else if ((address & 0xFF70) == 0x7E70) {
      const std::size_t reg = address & 15U;
      reg_[reg < 6 ? reg : reg & 14U] = value; // from there on two addresses are one register
      map();
    }
    return true;
  case 82:
  case 552: {
    if (address < 0x6000 || address >= 0x8000) {
      return true;
    }
    const unsigned place = address - 0x6000U;
    if (place < 0x1400) {
      constexpr std::array<std::uint8_t, 3> kKeys = {0xCA, 0x69, 0x84};
      if (reg_[9 + place / 0x800] == kKeys[place / 0x800]) {
        kept_[place] = value;
      }
      return true;
    }
    if (address < 0x7EF0 || address > 0x7EFF) {
      return true;
    }
    const std::size_t reg = address & 15U;
    if (reg < 7) {
      reg_[reg] = value;
    } else if (reg < 13) { // the RAM's three keys, the program's three banks
      reg_[reg + 2] = value;
    } else if (reg == 13) {
      c.latch = value;
    } else if (reg == 14) {
      c.mode = value;
      if ((value & 1) == 0) {
        c.count = c.latch != 0 ? (c.latch + 2) * 16 : 17;
      }
      interrupt_ = interrupt_ && (value & 2) != 0;
    } else {
      interrupt_ = false;
      c.count = c.latch != 0 ? (c.latch + 1) * 16 : 1;
    }
    map();
    return true;
  }
  // ---- Sunsoft ----
  case 67:
    if (address < 0x8000) {
      return true;
    }
    switch (address >> 11 & 15) {
    case 1:
    case 3:
    case 5:
    case 7:
      reg_[address >> 12 & 3U] = value;
      break;
    case 9:
      c.again = !c.again; // the higher half comes first
      c.count = c.again ? (c.count & 0x00FF) | value << 8 : (c.count & 0xFF00) | value;
      return true;
    case 11:
      c.on = (value & 0x10) != 0;
      c.again = false;
      return true;
    case 13:
      reg_[4] = value;
      break;
    case 15:
      reg_[5] = value;
      break;
    default:
      interrupt_ = false;
      return true;
    }
    map();
    return true;
  case 68:
    if (address >= 0x8000) {
      reg_[top - 8] = value;
      map();
    }
    return true;
  case 69: // 0 to 12 as the chip counts them, 13 which is written next
    switch (address >> 13) {
    case 4:
      reg_[13] = value & 15;
      return true;
    case 5:
      break;
    case 6:
      fme7_.select_register(value & 15);
      return true;
    case 7:
      fme7_.write(value);
      return true;
    default:
      return true;
    }
    if (reg_[13] < 13) {
      reg_[reg_[13]] = value;
      map();
    } else if (reg_[13] == 13) {
      c.on = (value & 0x80) != 0;
      c.again = (value & 1) != 0;
      interrupt_ = false;
    } else {
      c.count = reg_[13] == 14 ? (c.count & 0xFF00) | value : (c.count & 0x00FF) | value << 8;
    }
    return true;
  // ---- NTDEC ----
  case 112:
    if (top == 8) {
      reg_[8] = value & 7;
    } else if (top == 10) {
      reg_[reg_[8] & 7U] = value;
    } else if (top == 12) {
      reg_[9] = value;
    } else if (top == 14) {
      reg_[10] = value;
    }
    map();
    return true;
  default:
    return false;
  }
}

bool Cartridge::map_makers() {
  switch (mapper_) {
  case 16:
  case 157:
  case 159:
    prg16(0, reg_[8] & 15);
    prg16(1, -1);
    if (mapper_ != 157) {
      for (int slot = 0; slot < 8; ++slot) {
        chr1(slot, reg_[static_cast<std::size_t>(slot)]);
      }
    }
    mirror_two(reg_[9]);
    ram8(-1, 0, false, false);
    return true;
  case 153: {
    const int outer = ((reg_[0] | reg_[1] | reg_[2] | reg_[3]) & 1) << 4;
    prg16(0, outer | (reg_[8] & 15));
    prg16(1, outer | 15);
    mirror_two(reg_[9]);
    const bool on = (reg_[10] & 0x20) != 0 || !game_.detailed;
    ram8(-1, 0, on, on);
    return true;
  }
  case 32:
  case 65: {
    const bool swapped = mapper_ == 32 && submapper_ != 1 && (reg_[1] & 2) != 0;
    prg8(swapped ? 2 : 0, reg_[0]);
    prg8(1, reg_[2]);
    prg8(swapped ? 0 : 2, mapper_ == 65 ? reg_[11] : -2);
    prg8(3, -1);
    for (int slot = 0; slot < 8; ++slot) {
      chr1(slot, reg_[3U + static_cast<std::size_t>(slot)]);
    }
    if (mapper_ == 32) {
      if (submapper_ == 1) {
        mirror(Mirror::Low);
      } else {
        mirror_bit((reg_[1] & 1) != 0);
      }
    } else if ((reg_[1] & 0x40) != 0) {
      mirror(Mirror::Low);
    } else {
      mirror_bit((reg_[1] & 0x80) != 0);
    }
    return true;
  }
  case 18: {
    prg8(0, reg_[0]);
    prg8(1, reg_[1]);
    prg8(2, reg_[2]);
    prg8(3, -1);
    for (int slot = 0; slot < 8; ++slot) {
      chr1(slot, reg_[3U + static_cast<std::size_t>(slot)]);
    }
    mirror(std::array{Mirror::Horizontal, Mirror::Vertical, Mirror::Low, Mirror::High}[reg_[11] & 3U]);
    ram8(-1, 0, (reg_[12] & 1) != 0, (reg_[12] & 3) == 3);
    return true;
  }
  case 19:
    for (int slot = 0; slot < 8; ++slot) {
      const int bank = reg_[static_cast<std::size_t>(slot)];
      constexpr int kConsole = 0xE0; // from here on the console's own memory, unless that is switched off
      if (bank >= kConsole && (reg_[13] & (slot < 4 ? 0x40 : 0x80)) == 0) {
        chr_page_[static_cast<std::size_t>(slot)] = names_.data() + (bank & 1) * 0x400;
        chr_writable_[static_cast<std::size_t>(slot)] = true;
      } else {
        chr1(slot, bank);
      }
    }
    for (int page = 0; page < 4; ++page) {
      const int bank = reg_[8U + static_cast<std::size_t>(page)];
      if (bank >= 0xE0) {
        names(page, bank & 1);
      } else {
        names_rom(page, bank);
      }
    }
    prg8(0, reg_[12] & 63);
    prg8(1, reg_[13] & 63);
    prg8(2, reg_[14] & 63);
    prg8(3, -1);
    ram8(-1, 0, true, (reg_[16] & 0xF0) == 0x40 && (reg_[16] & 15) != 15);
    return true;
  case 210:
    for (int slot = 0; slot < 8; ++slot) {
      chr1(slot, reg_[static_cast<std::size_t>(slot)]);
    }
    prg8(0, reg_[12] & 63);
    prg8(1, reg_[13] & 63);
    prg8(2, reg_[14] & 63);
    prg8(3, -1);
    if (submapper_ == 2 || (submapper_ == 0 && !game_.battery)) { // the 340
      mirror(std::array{Mirror::Low, Mirror::Vertical, Mirror::High, Mirror::Horizontal}[reg_[12] >> 6]);
    } else {
      ram8(-1, 0, true, (reg_[8] & 1) != 0);
    }
    return true;
  case 33:
  case 48:
    prg8(0, reg_[0] & 63);
    prg8(1, reg_[1] & 63);
    prg8(2, -2);
    prg8(3, -1);
    chr2(0, reg_[2]);
    chr2(1, reg_[3]);
    for (int slot = 4; slot < 8; ++slot) {
      chr1(slot, reg_[static_cast<std::size_t>(slot)]);
    }
    mirror_bit(((mapper_ == 48 ? reg_[8] : reg_[0]) & 0x40) != 0);
    return true;
  case 80:
  case 207:
    chr2(0, reg_[0] >> 1 & 63);
    chr2(1, reg_[1] >> 1 & 63);
    for (int slot = 4; slot < 8; ++slot) {
      chr1(slot, reg_[static_cast<std::size_t>(slot) - 2]);
    }
    prg8(0, reg_[10]);
    prg8(1, reg_[12]);
    prg8(2, reg_[14]);
    prg8(3, -1);
    if (mapper_ == 207) {
      for (int page = 0; page < 4; ++page) {
        names(page, reg_[static_cast<std::size_t>(page / 2)] >> 7);
      }
    } else {
      mirror_bit((reg_[6] & 1) == 0);
    }
    return true;
  case 82:
  case 552: {
    const int far = (reg_[6] & 2) != 0 ? 1 : 0;
    chr2(far * 2, reg_[0] >> 1);
    chr2(far * 2 + 1, reg_[1] >> 1);
    for (int slot = 0; slot < 4; ++slot) {
      chr1((1 - far) * 4 + slot, reg_[2U + static_cast<std::size_t>(slot)]);
    }
    for (int slot = 0; slot < 3; ++slot) {
      const unsigned bank = reg_[12U + static_cast<std::size_t>(slot)];
      prg8(slot, static_cast<int>(mapper_ == 82 ? bank >> 2 & 63U : reversed(bank)));
    }
    prg8(3, -1);
    mirror_bit((reg_[6] & 1) == 0);
    return true;
  }
  case 67:
    for (int slot = 0; slot < 4; ++slot) {
      chr2(slot, reg_[static_cast<std::size_t>(slot)]);
    }
    prg16(0, reg_[5] & 15);
    prg16(1, -1);
    mirror_two(reg_[4]);
    return true;
  case 68: {
    for (int slot = 0; slot < 4; ++slot) {
      chr2(slot, reg_[static_cast<std::size_t>(slot)]);
    }
    prg16(0, reg_[7] & 15);
    prg16(1, -1);
    mirror_two(reg_[6]);
    if ((reg_[6] & 0x10) != 0) { // the names out of the picture's ROM
      constexpr std::array<std::array<std::uint8_t, 4>, 4> kPages = {
          {{0, 1, 0, 1}, {0, 0, 1, 1}, {0, 0, 0, 0}, {1, 1, 1, 1}}};
      for (std::size_t page = 0; page < 4; ++page) {
        names_rom(static_cast<int>(page), reg_[4U + kPages[reg_[6] & 3U][page]] | 0x80);
      }
    }
    const bool on = (reg_[7] & 0x10) != 0;
    ram8(-1, 0, on, on);
    return true;
  }
  case 69:
    for (int slot = 0; slot < 8; ++slot) {
      chr1(slot, reg_[static_cast<std::size_t>(slot)]);
    }
    if ((reg_[8] & 0x40) == 0) {
      prg_at(6, (reg_[8] & 63) * 2);
      prg_at(7, (reg_[8] & 63) * 2 + 1);
    } else {
      const bool on = (reg_[8] & 0x80) != 0;
      ram8(-1, reg_[8] & 63, on, on);
    }
    for (int slot = 0; slot < 3; ++slot) {
      prg8(slot, reg_[9U + static_cast<std::size_t>(slot)] & 63);
    }
    prg8(3, -1);
    mirror_two(reg_[12]);
    return true;
  case 112:
    prg8(0, reg_[0]);
    prg8(1, reg_[1]);
    prg8(2, -2);
    prg8(3, -1);
    chr2(0, reg_[2] >> 1);
    chr2(1, reg_[3] >> 1);
    for (int slot = 4; slot < 8; ++slot) {
      chr1(slot, reg_[static_cast<std::size_t>(slot)] | (reg_[9] >> slot & 1) << 8);
    }
    mirror_bit((reg_[10] & 1) != 0);
    return true;
  default:
    return false;
  }
}

} // namespace vitrine::cores::nes
